#include "catalog/catalog_manager.h"
#include <filesystem>
#include <iostream>
#include <algorithm>
#include <cstring>

namespace minidb {

// ---------------------------------------------------------------------------
// System table record format (hardcoded, no catalog lookup needed):
//
// sys_tables row:  [4B name_len][name chars][4B first_page_id]
// sys_columns row: [4B tname_len][tname chars][4B cname_len][cname chars]
//                  [4B col_type][4B max_length]
//
// This is the same length-prefixed format used for user tables.
// ---------------------------------------------------------------------------

std::vector<char> CatalogManager::serialize_sys_table_row(
        const std::string& table_name, PageID first_page_id) {
    std::vector<char> buf;
    // table_name (VARCHAR)
    uint32_t len1 = static_cast<uint32_t>(table_name.size());
    buf.insert(buf.end(), reinterpret_cast<const char*>(&len1),
               reinterpret_cast<const char*>(&len1) + 4);
    buf.insert(buf.end(), table_name.begin(), table_name.end());
    // first_page_id (INT)
    buf.insert(buf.end(), reinterpret_cast<const char*>(&first_page_id),
               reinterpret_cast<const char*>(&first_page_id) + 4);
    return buf;
}

void CatalogManager::deserialize_sys_table_row(
        const char* data, uint32_t len,
        std::string& table_name, PageID& first_page_id) {
    uint32_t offset = 0;
    // table_name
    uint32_t slen;
    std::memcpy(&slen, data + offset, 4); offset += 4;
    table_name.assign(data + offset, slen); offset += slen;
    // first_page_id
    std::memcpy(&first_page_id, data + offset, 4);
}

std::vector<char> CatalogManager::serialize_sys_column_row(
        const std::string& table_name, const std::string& col_name,
        DataType col_type, uint32_t max_length) {
    std::vector<char> buf;
    // table_name (VARCHAR)
    uint32_t len1 = static_cast<uint32_t>(table_name.size());
    buf.insert(buf.end(), reinterpret_cast<const char*>(&len1),
               reinterpret_cast<const char*>(&len1) + 4);
    buf.insert(buf.end(), table_name.begin(), table_name.end());
    // col_name (VARCHAR)
    uint32_t len2 = static_cast<uint32_t>(col_name.size());
    buf.insert(buf.end(), reinterpret_cast<const char*>(&len2),
               reinterpret_cast<const char*>(&len2) + 4);
    buf.insert(buf.end(), col_name.begin(), col_name.end());
    // col_type (INT)
    int32_t ct = static_cast<int32_t>(col_type);
    buf.insert(buf.end(), reinterpret_cast<const char*>(&ct),
               reinterpret_cast<const char*>(&ct) + 4);
    // max_length (INT)
    buf.insert(buf.end(), reinterpret_cast<const char*>(&max_length),
               reinterpret_cast<const char*>(&max_length) + 4);
    return buf;
}

void CatalogManager::deserialize_sys_column_row(
        const char* data, uint32_t len,
        std::string& table_name, std::string& col_name,
        DataType& col_type, uint32_t& max_length) {
    uint32_t offset = 0;
    uint32_t slen;
    // table_name
    std::memcpy(&slen, data + offset, 4); offset += 4;
    table_name.assign(data + offset, slen); offset += slen;
    // col_name
    std::memcpy(&slen, data + offset, 4); offset += 4;
    col_name.assign(data + offset, slen); offset += slen;
    // col_type
    int32_t ct;
    std::memcpy(&ct, data + offset, 4); offset += 4;
    col_type = static_cast<DataType>(ct);
    // max_length
    std::memcpy(&max_length, data + offset, 4);
}

// Constructor / Destructor
CatalogManager::CatalogManager(DiskManager& disk_mgr)
    : disk_mgr_(disk_mgr) {
    
    // Ensure Page 0 and Page 1 exist for the system tables
    if (disk_mgr_.get_num_pages() == 0) {
        PageID p0 = disk_mgr_.allocate_page(); // Page 0
        PageID p1 = disk_mgr_.allocate_page(); // Page 1
        
        Page page;
        page.reset();
        disk_mgr_.write_page(p0, page.get_data());
        disk_mgr_.write_page(p1, page.get_data());
    } else {
        while (disk_mgr_.get_num_pages() < 2) {
            disk_mgr_.allocate_page();
        }
    }

    sys_tables_  = std::make_unique<Table>(0, disk_mgr_);
    sys_columns_ = std::make_unique<Table>(1, disk_mgr_);

    load_from_disk();
}

CatalogManager::~CatalogManager() {
}

// Load all metadata from the catalog.db into the in-memory map
void CatalogManager::load_from_disk() {
    tables_.clear();

    // 1) Scan sys_tables to get all table names + first_page_ids
    auto table_rows = sys_tables_->select_all();
    for (const auto& row : table_rows) {
        std::string tname;
        PageID first_page_id;
        deserialize_sys_table_row(row.data.data(),
                                  static_cast<uint32_t>(row.data.size()),
                                  tname, first_page_id);
        TableInfo info;
        info.name = tname;
        info.first_page_id = first_page_id;
        tables_[tname] = info;
    }

    // 2) Scan sys_columns to populate column definitions
    auto col_rows = sys_columns_->select_all();
    for (const auto& row : col_rows) {
        std::string tname, cname;
        DataType ctype;
        uint32_t max_len;
        deserialize_sys_column_row(row.data.data(),
                                   static_cast<uint32_t>(row.data.size()),
                                   tname, cname, ctype, max_len);
        auto it = tables_.find(tname);
        if (it != tables_.end()) {
            it->second.columns.emplace_back(cname, ctype, max_len);
        }
    }
}

// CREATE TABLE
bool CatalogManager::create_table(const std::string& name,
                                  const std::vector<ColumnDef>& columns) {
    if (table_exists(name)) {
        return false;
    }

    // Allocate first page for the new user table
    PageID new_first_page_id = disk_mgr_.allocate_page();
    Page page;
    page.reset();
    disk_mgr_.write_page(new_first_page_id, page.get_data());

    // Write to sys_tables
    auto trow = serialize_sys_table_row(name, new_first_page_id);
    sys_tables_->insert_record(trow.data(), static_cast<uint32_t>(trow.size()));

    // Write each column to sys_columns
    for (const auto& col : columns) {
        auto crow = serialize_sys_column_row(name, col.name, col.type, col.max_length);
        sys_columns_->insert_record(crow.data(), static_cast<uint32_t>(crow.size()));
    }

    // Update in-memory cache
    TableInfo info;
    info.name = name;
    info.first_page_id = new_first_page_id;
    info.columns = columns;
    tables_[name] = info;

    return true;
}

// DROP TABLE
bool CatalogManager::drop_table(const std::string& name) {
    auto it = tables_.find(name);
    if (it == tables_.end()) {
        return false;
    }

    // Delete matching rows from sys_tables
    auto table_rows = sys_tables_->select_all();
    for (const auto& row : table_rows) {
        std::string tname;
        PageID first_page_id;
        deserialize_sys_table_row(row.data.data(),
                                  static_cast<uint32_t>(row.data.size()),
                                  tname, first_page_id);
        if (tname == name) {
            sys_tables_->delete_record(row.page_id, row.slot_id);
        }
    }

    // Delete matching rows from sys_columns
    auto col_rows = sys_columns_->select_all();
    for (const auto& row : col_rows) {
        std::string tname, cname;
        DataType ctype;
        uint32_t max_len;
        deserialize_sys_column_row(row.data.data(),
                                   static_cast<uint32_t>(row.data.size()),
                                   tname, cname, ctype, max_len);
        if (tname == name) {
            sys_columns_->delete_record(row.page_id, row.slot_id);
        }
    }

    // Remove from in-memory cache
    tables_.erase(it);

    // Note: Since we don't have a Free Space Map (FSM) or free-list,
    // dropping a table currently "leaks" its pages within the single .db file.
    // In a full DBMS, these pages would be added to a free-list for reuse.

    return true;
}

// Lookups

bool CatalogManager::table_exists(const std::string& name) const {
    return tables_.find(name) != tables_.end();
}

const TableInfo& CatalogManager::get_table(const std::string& name) const {
    auto it = tables_.find(name);
    if (it == tables_.end()) {
        throw std::runtime_error("Table '" + name + "' does not exist");
    }
    return it->second;
}

std::vector<std::string> CatalogManager::get_all_tables() const {
    std::vector<std::string> names;
    for (const auto& pair : tables_) {
        names.push_back(pair.first);
    }
    return names;
}

// ---------------------------------------------------------------------------
// Record serialization / deserialization (for user tables, used by Executor)
//
// Format per row:
//   INT:     4 bytes (int32_t)
//   VARCHAR: 4 bytes length prefix (uint32_t) + N bytes character data
// ---------------------------------------------------------------------------

std::vector<char> CatalogManager::serialize_record(const TableInfo& info,
                                                   const std::vector<std::string>& values) {
    if (values.size() != info.columns.size()) {
        throw std::runtime_error("Value count (" + std::to_string(values.size()) +
                                 ") does not match column count (" +
                                 std::to_string(info.columns.size()) + ")");
    }

    std::vector<char> buffer;
    for (size_t i = 0; i < info.columns.size(); ++i) {
        const ColumnDef& col = info.columns[i];
        const std::string& val = values[i];

        if (col.type == DataType::INT) {
            int32_t int_val = std::stoi(val);
            const char* bytes = reinterpret_cast<const char*>(&int_val);
            buffer.insert(buffer.end(), bytes, bytes + sizeof(int32_t));
        } else {
            uint32_t len = static_cast<uint32_t>(val.size());
            if (len > col.max_length) {
                throw std::runtime_error("Value '" + val + "' exceeds max length " +
                                         std::to_string(col.max_length) +
                                         " for column '" + col.name + "'");
            }
            const char* len_bytes = reinterpret_cast<const char*>(&len);
            buffer.insert(buffer.end(), len_bytes, len_bytes + sizeof(uint32_t));
            buffer.insert(buffer.end(), val.begin(), val.end());
        }
    }
    return buffer;
}

std::vector<std::string> CatalogManager::deserialize_record(const TableInfo& info,
                                                            const char* data,
                                                            uint32_t length) {
    std::vector<std::string> values;
    uint32_t offset = 0;

    for (const auto& col : info.columns) {
        if (col.type == DataType::INT) {
            if (offset + sizeof(int32_t) > length) {
                throw std::runtime_error("Record too short for INT column '" + col.name + "'");
            }
            int32_t val;
            std::memcpy(&val, data + offset, sizeof(int32_t));
            values.push_back(std::to_string(val));
            offset += sizeof(int32_t);
        } else {
            if (offset + sizeof(uint32_t) > length) {
                throw std::runtime_error("Record too short for VARCHAR prefix in column '" +
                                         col.name + "'");
            }
            uint32_t str_len;
            std::memcpy(&str_len, data + offset, sizeof(uint32_t));
            offset += sizeof(uint32_t);

            if (offset + str_len > length) {
                throw std::runtime_error("Record too short for VARCHAR data in column '" +
                                         col.name + "'");
            }
            values.emplace_back(data + offset, str_len);
            offset += str_len;
        }
    }
    return values;
}

} // namespace minidb
