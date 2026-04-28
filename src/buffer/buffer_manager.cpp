#include "buffer/buffer_manager.h"
#include <iostream>

namespace minidb {

BufferManager::BufferManager(DiskManager& disk_manager, uint32_t pool_size)
    : disk_manager_(disk_manager),
      pool_size_(pool_size),
      pool_(pool_size),
      descriptors_(pool_size) {
    // All frames start as free
    for (uint32_t i = 0; i < pool_size; ++i) {
        free_list_.push_back(i);
    }
}

BufferManager::~BufferManager() {
    flush_all();
}

int BufferManager::find_victim_frame() {
    // First check the free list
    if (!free_list_.empty()) {
        int frame = free_list_.front();
        free_list_.pop_front();
        return frame;
    }

    // No free frames; evict from LRU list (unpinned pages)
    if (lru_list_.empty()) {
        throw std::runtime_error("Buffer pool is full: all pages are pinned");
    }

    // Front of LRU list is the least recently used
    int victim_frame = lru_list_.front();
    lru_list_.pop_front();
    lru_map_.erase(victim_frame);

    // If the victim is dirty, flush it to disk
    FrameDescriptor& desc = descriptors_[victim_frame];
    if (desc.dirty) {
        disk_manager_.write_page(desc.page_id, pool_[victim_frame].get_data());
        desc.dirty = false;
    }

    // Remove from page table
    page_table_.erase(desc.page_id);
    desc.valid = false;
    desc.page_id = -1;
    desc.pin_count = 0;

    return victim_frame;
}

Page* BufferManager::fetch_page(PageID page_id) {
    // Check if page is already in the buffer pool
    auto it = page_table_.find(page_id);
    if (it != page_table_.end()) {
        int frame = it->second;
        FrameDescriptor& desc = descriptors_[frame];
        desc.pin_count++;

        // Remove from LRU list if it was unpinned (pin_count was 0 before increment)
        if (desc.pin_count == 1) {
            auto lru_it = lru_map_.find(frame);
            if (lru_it != lru_map_.end()) {
                lru_list_.erase(lru_it->second);
                lru_map_.erase(lru_it);
            }
        }

        return &pool_[frame];
    }

    // Page not in pool - find a frame
    int frame = find_victim_frame();

    // Read the page from disk into this frame
    disk_manager_.read_page(page_id, pool_[frame].get_data());

    // Set up the descriptor
    FrameDescriptor& desc = descriptors_[frame];
    desc.page_id = page_id;
    desc.dirty = false;
    desc.pin_count = 1;
    desc.valid = true;

    // Add to page table
    page_table_[page_id] = frame;

    return &pool_[frame];
}

std::pair<PageID, Page*> BufferManager::new_page() {
    // Allocate a new page on disk
    PageID page_id = disk_manager_.allocate_page();

    // Find a frame for it
    int frame = find_victim_frame();

    // Initialize the page (reset to empty)
    pool_[frame].reset();

    // Set up the descriptor
    FrameDescriptor& desc = descriptors_[frame];
    desc.page_id = page_id;
    desc.dirty = true;  // New page needs to be written
    desc.pin_count = 1;
    desc.valid = true;

    // Add to page table
    page_table_[page_id] = frame;

    return {page_id, &pool_[frame]};
}

void BufferManager::unpin_page(PageID page_id, bool dirty) {
    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) {
        throw std::runtime_error("Cannot unpin page not in buffer pool");
    }

    int frame = it->second;
    FrameDescriptor& desc = descriptors_[frame];

    if (desc.pin_count <= 0) {
        throw std::runtime_error("Cannot unpin page with pin_count <= 0");
    }

    if (dirty) {
        desc.dirty = true;
    }

    desc.pin_count--;

    // If pin_count drops to 0, add to LRU list (back = most recently used)
    if (desc.pin_count == 0) {
        lru_list_.push_back(frame);
        lru_map_[frame] = std::prev(lru_list_.end());
    }
}

void BufferManager::flush_page(PageID page_id) {
    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) {
        return;  // Page not in pool, nothing to flush
    }

    int frame = it->second;
    FrameDescriptor& desc = descriptors_[frame];

    if (desc.dirty) {
        disk_manager_.write_page(desc.page_id, pool_[frame].get_data());
        desc.dirty = false;
    }
}

void BufferManager::flush_all() {
    for (uint32_t i = 0; i < pool_size_; ++i) {
        if (descriptors_[i].valid && descriptors_[i].dirty) {
            disk_manager_.write_page(descriptors_[i].page_id, pool_[i].get_data());
            descriptors_[i].dirty = false;
        }
    }
}

} // namespace minidb
