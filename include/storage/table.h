#pragma once

#include "disk_manager.h"
#include "page.h"
#include <vector>
#include <string>

namespace minidb {

class Table {
public:
    Table(PageID first_page_id, DiskManager& disk_manager);

    std::pair<PageID, SlotID> insert_record(const char* data, uint32_t length);
    bool delete_record(PageID page_id, SlotID slot_id);
    
    struct Row {
        PageID page_id;
        SlotID slot_id;
        std::vector<char> data;
    };
    
    std::vector<Row> select_all();
    PageID get_first_page_id() const { return first_page_id_; }

    // Traverse the page chain and return the last page's ID.
    // Used by the executor to snapshot the page before a transactional INSERT.
    PageID get_last_page_id() const;

private:
    PageID first_page_id_;
    DiskManager& disk_manager_;
};

} // namespace minidb
