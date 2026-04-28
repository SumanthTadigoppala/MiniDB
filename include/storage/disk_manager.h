#pragma once

#include "../common.h"
#include <fstream>
#include <string>

namespace minidb {

class DiskManager {
public:
    explicit DiskManager(const std::string& filename);
    ~DiskManager();

    PageID allocate_page();
    void read_page(PageID page_id, char* buffer);
    void write_page(PageID page_id, const char* buffer);
    void close();

    uint32_t get_num_pages() const { return next_page_id_; }

private:
    std::fstream db_file_;
    std::string filename_;
    PageID next_page_id_;
};

} // namespace minidb
