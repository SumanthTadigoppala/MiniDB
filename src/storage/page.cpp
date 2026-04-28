#include "storage/page.h"
#include <algorithm>
#include <iostream>

namespace minidb {

Page::Page() {
    reset();
}

void Page::reset() {
    std::memset(data_, 0, PAGE_SIZE);
    set_num_slots(0);
    set_free_space_offset(PAGE_SIZE);
    set_next_page_id(INVALID_PAGE_ID);
}

uint32_t Page::get_num_slots() const {
    return *reinterpret_cast<const uint32_t*>(data_);
}

void Page::set_num_slots(uint32_t num) {
    *reinterpret_cast<uint32_t*>(data_) = num;
}

uint32_t Page::get_free_space_offset() const {
    return *reinterpret_cast<const uint32_t*>(data_ + 4);
}

void Page::set_free_space_offset(uint32_t offset) {
    *reinterpret_cast<uint32_t*>(data_ + 4) = offset;
}

PageID Page::get_next_page_id() const {
    return *reinterpret_cast<const PageID*>(data_ + 8);
}

void Page::set_next_page_id(PageID next_page_id) {
    *reinterpret_cast<PageID*>(data_ + 8) = next_page_id;
}

uint32_t Page::get_free_space() const {
    uint32_t header_end = PAGE_HEADER_SIZE + get_num_slots() * SLOT_SIZE;
    return get_free_space_offset() - header_end;
}

void Page::get_slot(SlotID slot_id, int32_t& offset, uint32_t& length) const {
    uint32_t slot_offset = PAGE_HEADER_SIZE + slot_id * SLOT_SIZE;
    offset = *reinterpret_cast<const int32_t*>(data_ + slot_offset);
    length = *reinterpret_cast<const uint32_t*>(data_ + slot_offset + 4);
}

void Page::set_slot(SlotID slot_id, int32_t offset, uint32_t length) {
    uint32_t slot_offset = PAGE_HEADER_SIZE + slot_id * SLOT_SIZE;
    *reinterpret_cast<int32_t*>(data_ + slot_offset) = offset;
    *reinterpret_cast<uint32_t*>(data_ + slot_offset + 4) = length;
}

SlotID Page::insert_record(const char* record_data, uint32_t length) {
    uint32_t needed = length + SLOT_SIZE;
    
    if (get_free_space() < needed) {
        // Try compacting
        compact();
        
        if (get_free_space() < needed) {
            return -1;
        }
    }

    SlotID slot_id = get_num_slots();
    uint32_t free_offset = get_free_space_offset();
    uint32_t new_offset = free_offset - length;

    std::memcpy(data_ + new_offset, record_data, length);
    set_free_space_offset(new_offset);
    set_slot(slot_id, new_offset, length);
    set_num_slots(slot_id + 1);

    return slot_id;
}

bool Page::delete_record(SlotID slot_id) {
    if (slot_id >= static_cast<SlotID>(get_num_slots())) return false;
    
    int32_t offset;
    uint32_t length;
    get_slot(slot_id, offset, length);
    
    if (offset == -1) return false; // Already deleted

    set_slot(slot_id, -1, length);
    return true;
}

void Page::compact() {
    uint32_t num_slots = get_num_slots();
    std::vector<std::tuple<SlotID, int32_t, uint32_t>> valid_slots;
    
    // 1. Identify valid slots
    for (SlotID i = 0; i < static_cast<SlotID>(num_slots); ++i) {
        int32_t offset;
        uint32_t length;
        get_slot(i, offset, length);
        if (offset != -1) {
            valid_slots.emplace_back(i, offset, length);
        }
    }

    // 2. Rewrite data tightly packed
    // Use a temp buffer to avoid overlapping issues safely (though memmove handles overlaps, logic is simpler with temp buffer or careful shifting)
    // Actually, since we compact to the end, and data is at the end, we can sort by offset (descending) and move?
    // Easiest is to just copy valid data to a temp buffer and copy back.
    
    char temp_page[PAGE_SIZE]; // Only need data part technically, but page size is small
    uint32_t current_free = PAGE_SIZE;

    for (const auto& slot : valid_slots) {
        SlotID id = std::get<0>(slot);
        int32_t offset = std::get<1>(slot);
        uint32_t length = std::get<2>(slot);

        // Copy directly from this->data to temp_page at new location
        uint32_t new_offset = current_free - length;
        std::memcpy(temp_page + new_offset, data_ + offset, length);
        
        // Update slot in THIS page (slots are at beginning, data at end)
        // Wait, we can't update slots yet if we are working on temp_page? 
        // No, we are copying DATA to temp_page. Slots are in data_ [0...header].
        // So we can update slots in data_ directly as long as we don't touch the slots area with data?
        // Data area grows down, Slots grow up. They don't overlap unless full.
        
        current_free = new_offset;
    }

    // Copy data back
    // The data area start is now current_free
    uint32_t data_size = PAGE_SIZE - current_free;
    if (data_size > 0) {
        std::memcpy(data_ + current_free, temp_page + current_free, data_size);
    }
    
    // Update slot offsets
    current_free = PAGE_SIZE;
    for (const auto& slot : valid_slots) {
         SlotID id = std::get<0>(slot);
         int32_t offset = std::get<1>(slot); // Old offset unused
         uint32_t length = std::get<2>(slot);
         
         uint32_t new_offset = current_free - length;
         set_slot(id, new_offset, length);
         current_free = new_offset;
    }

    set_free_space_offset(current_free);
}

bool Page::get_record(SlotID slot_id, char* buffer, uint32_t& length) {
    if (slot_id >= static_cast<SlotID>(get_num_slots())) return false;
    
    int32_t offset;
    uint32_t len;
    get_slot(slot_id, offset, len);
    
    if (offset == -1) return false;
    
    length = len;
    std::memcpy(buffer, data_ + offset, len);
    return true;
}

} // namespace minidb
