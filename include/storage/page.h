#pragma once

#include "../common.h"
#include <cstring>

namespace minidb {

class Page {
public:
    Page();
    void reset();
    
    // Getters
    char* get_data() { return data_; }
    uint32_t get_num_slots() const;
    uint32_t get_free_space_offset() const;
    uint32_t get_free_space() const;
    PageID get_next_page_id() const;

    // Modifiers
    void set_next_page_id(PageID next_page_id);
    SlotID insert_record(const char* record_data, uint32_t length);
    bool delete_record(SlotID slot_id);
    void compact();

    // Access
    bool get_record(SlotID slot_id, char* buffer, uint32_t& length);

private:
    void set_num_slots(uint32_t num);
    void set_free_space_offset(uint32_t offset);
    void get_slot(SlotID slot_id, int32_t& offset, uint32_t& length) const;
    void set_slot(SlotID slot_id, int32_t offset, uint32_t length);

    char data_[PAGE_SIZE];
};

} // namespace minidb
