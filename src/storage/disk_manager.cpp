#include "storage/disk_manager.h"
#include <stdexcept>
#include <filesystem>
#include <cstring>

namespace minidb {

DiskManager::DiskManager(const std::string& filename) : filename_(filename) {
    // Check if file exists, if not create it
    if (!std::filesystem::exists(filename)) {
        std::ofstream outfile(filename, std::ios::binary);
        outfile.close();
    }

    db_file_.open(filename, std::ios::binary | std::ios::in | std::ios::out);
    if (!db_file_.is_open()) {
        throw std::runtime_error("Failed to open database file");
    }

    db_file_.seekp(0, std::ios::end);
    auto size = db_file_.tellp();
    next_page_id_ = size / PAGE_SIZE;
}

DiskManager::~DiskManager() {
    close();
}

void DiskManager::close() {
    if (db_file_.is_open()) {
        db_file_.close();
    }
}

PageID DiskManager::allocate_page() {
    PageID page_id = next_page_id_++;
    char buffer[PAGE_SIZE] = {0};
    write_page(page_id, buffer);
    return page_id;
}

void DiskManager::read_page(PageID page_id, char* buffer) {
    if (page_id >= next_page_id_) {
        throw std::runtime_error("Page ID out of bounds");
    }
    
    uint64_t offset = static_cast<uint64_t>(page_id) * PAGE_SIZE;
    db_file_.seekg(offset);
    db_file_.read(buffer, PAGE_SIZE);
    
    if (db_file_.gcount() < PAGE_SIZE) {
        // Zero pad if read less than PAGE_SIZE (shouldn't happen with correct allocation)
        std::memset(buffer + db_file_.gcount(), 0, PAGE_SIZE - db_file_.gcount());
        db_file_.clear(); // Clear eof bit if set
    }
}

void DiskManager::write_page(PageID page_id, const char* buffer) {
    uint64_t offset = static_cast<uint64_t>(page_id) * PAGE_SIZE;
    db_file_.seekp(offset);
    db_file_.write(buffer, PAGE_SIZE);
    db_file_.flush();
}

} // namespace minidb
