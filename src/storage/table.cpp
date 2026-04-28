#include "storage/table.h"
#include <iostream>

namespace minidb {

Table::Table(PageID first_page_id, DiskManager& disk_manager) 
    : first_page_id_(first_page_id), disk_manager_(disk_manager) {}

std::pair<PageID, SlotID> Table::insert_record(const char* data, uint32_t length) {
    if (first_page_id_ == INVALID_PAGE_ID) {
        throw std::runtime_error("Table has no pages allocated.");
    }

    PageID curr_page_id = first_page_id_;
    PageID last_page_id = first_page_id_;
    char buffer[PAGE_SIZE];
    Page page;

    // Traverse to the last page of this table
    while (true) {
        disk_manager_.read_page(curr_page_id, buffer);
        std::memcpy(page.get_data(), buffer, PAGE_SIZE);
        
        PageID next = page.get_next_page_id();
        if (next == INVALID_PAGE_ID) {
            last_page_id = curr_page_id;
            break;
        }
        curr_page_id = next;
    }

    // Try insertion on the last page. Page will compact if needed.
    SlotID slot_id = page.insert_record(data, length);
    if (slot_id != -1) {
        disk_manager_.write_page(last_page_id, page.get_data());
        return {last_page_id, slot_id};
    }
    
    // If it didn't fit, allocate a new page
    PageID new_page_id = disk_manager_.allocate_page();
    
    Page new_page;
    new_page.reset();
    
    slot_id = new_page.insert_record(data, length);
    if (slot_id == -1) {
        throw std::runtime_error("Record too large for empty page");
    }
    
    // Link the old last page to the new page
    page.set_next_page_id(new_page_id);
    disk_manager_.write_page(last_page_id, page.get_data());

    // Write the new page
    disk_manager_.write_page(new_page_id, new_page.get_data());
    return {new_page_id, slot_id};
}

PageID Table::get_last_page_id() const {
    if (first_page_id_ == INVALID_PAGE_ID) return INVALID_PAGE_ID;

    PageID curr = first_page_id_;
    char buffer[PAGE_SIZE];
    Page page;

    while (true) {
        disk_manager_.read_page(curr, buffer);
        std::memcpy(page.get_data(), buffer, PAGE_SIZE);
        PageID next = page.get_next_page_id();
        if (next == INVALID_PAGE_ID) return curr;
        curr = next;
    }
}

bool Table::delete_record(PageID page_id, SlotID slot_id) {
    char buffer[PAGE_SIZE];
    try {
        disk_manager_.read_page(page_id, buffer);
    } catch (...) {
        return false;
    }
    
        Page page;
    std::memcpy(page.get_data(), buffer, PAGE_SIZE);
    
    if (page.delete_record(slot_id)) {
        disk_manager_.write_page(page_id, page.get_data());
        return true;
    }
    
    return false;
}

std::vector<Table::Row> Table::select_all() {
    std::vector<Row> rows;
    if (first_page_id_ == INVALID_PAGE_ID) return rows;

    PageID curr_page_id = first_page_id_;
    char buffer[PAGE_SIZE];
    Page page;
    
    while (curr_page_id != INVALID_PAGE_ID) {
        disk_manager_.read_page(curr_page_id, buffer);
        std::memcpy(page.get_data(), buffer, PAGE_SIZE);
        
        uint32_t num_slots = page.get_num_slots();
        for (uint32_t j = 0; j < num_slots; ++j) {
            char record_buf[PAGE_SIZE]; // Max size
            uint32_t len = 0;
            if (page.get_record(j, record_buf, len)) {
                std::vector<char> data(record_buf, record_buf + len);
                rows.push_back({curr_page_id, static_cast<SlotID>(j), data});
            }
        }
        curr_page_id = page.get_next_page_id();
    }
    return rows;
}

} // namespace minidb
