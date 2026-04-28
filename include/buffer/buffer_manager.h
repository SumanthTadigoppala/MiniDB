#pragma once

#include "../common.h"
#include "storage/disk_manager.h"
#include "storage/page.h"
#include <unordered_map>
#include <list>
#include <vector>
#include <stdexcept>
#include <mutex>

namespace minidb {

// Number of frames in the buffer pool
constexpr uint32_t DEFAULT_POOL_SIZE = 64;

// Descriptor for each frame in the buffer pool
struct FrameDescriptor {
    PageID page_id = -1;
    bool dirty = false;
    int pin_count = 0;
    bool valid = false;
};

class BufferManager {
public:
    BufferManager(DiskManager& disk_manager, uint32_t pool_size = DEFAULT_POOL_SIZE);
    ~BufferManager();

    // Fetch a page from the buffer pool.
    // If not present, load it from disk (evicting an unpinned page if needed).
    // Pins the page (increments pin_count).
    // Returns a pointer to the Page data in the pool.
    Page* fetch_page(PageID page_id);

    // Allocate a new page on disk and fetch it into the pool.
    // Returns the new page_id and a pointer to the Page.
    std::pair<PageID, Page*> new_page();

    // Unpin a page. If dirty is true, mark the frame as dirty.
    // The page remains in the pool but becomes a candidate for eviction.
    void unpin_page(PageID page_id, bool dirty);

    // Write a specific dirty page back to disk.
    void flush_page(PageID page_id);

    // Flush all dirty pages to disk.
    void flush_all();

    // Get pool statistics for debugging
    uint32_t get_pool_size() const { return pool_size_; }
    uint32_t get_occupied_frames() const { return page_table_.size(); }

private:
    // Find a free frame or evict one using LRU policy.
    // Returns the frame index to use.
    int find_victim_frame();

    DiskManager& disk_manager_;
    uint32_t pool_size_;

    // The actual buffer pool: pool_size_ pages of memory
    std::vector<Page> pool_;

    // Frame descriptors, one per pool slot
    std::vector<FrameDescriptor> descriptors_;

    // Maps PageID -> frame index in pool_
    std::unordered_map<PageID, int> page_table_;

    // LRU list: front = least recently used, back = most recently used.
    // Contains frame indices of UNPINNED pages.
    std::list<int> lru_list_;

    // Maps frame index -> iterator in lru_list_ for O(1) removal
    std::unordered_map<int, std::list<int>::iterator> lru_map_;

    // List of free (never used or fully evicted) frame indices
    std::list<int> free_list_;
};

} // namespace minidb
