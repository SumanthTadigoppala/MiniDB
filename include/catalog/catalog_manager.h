#pragma once

#include "../common.h"
#include "storage/disk_manager.h"
#include "storage/table.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <stdexcept>
#include <cstring>
#include <memory>

namespace minidb {

// Supported column data types
enum class DataType {
    INT,
    VARCHAR
};

// Descriptor for a single column in a table schema
struct ColumnDef {
    std::string name;
    DataType type;
    uint32_t max_length;  // For VARCHAR, max character length. For INT, sizeof(int32_t).

    ColumnDef() : type(DataType::INT), max_length(4) {}
    ColumnDef(const std::string& n, DataType t, uint32_t len)
        : name(n), type(t), max_length(len) {}
};

struct TableInfo {
    std::string name;
    PageID first_page_id;        // The first page of this table in the single .db file
    std::vector<ColumnDef> columns;
};

class CatalogManager {
public:
    // The catalog is self-hosted: metadata is stored in the shared database file
    // Page 0 is sys_tables, Page 1 is sys_columns.
    explicit CatalogManager(DiskManager& disk_mgr);
    ~CatalogManager();

    // Create a new table with the given schema
    bool create_table(const std::string& name, const std::vector<ColumnDef>& columns);

    // Drop an existing table
    bool drop_table(const std::string& name);

    // Check if a table exists
    bool table_exists(const std::string& name) const;

    // Get schema info for a table (throws if not found)
    const TableInfo& get_table(const std::string& name) const;

    // Get all table names
    std::vector<std::string> get_all_tables() const;

    // --- Record serialization helpers (used by Executor) ---

    static std::vector<char> serialize_record(const TableInfo& info,
                                              const std::vector<std::string>& values);

    static std::vector<std::string> deserialize_record(const TableInfo& info,
                                                       const char* data, uint32_t length);

private:
    // In-memory cache of table schemas (loaded from catalog.db on startup)
    std::unordered_map<std::string, TableInfo> tables_;

    // Reference to the shared disk manager
    DiskManager& disk_mgr_;
    std::unique_ptr<Table> sys_tables_;   // stores table-level info (starts at Page 0)
    std::unique_ptr<Table> sys_columns_;  // stores column-level info (starts at Page 1)

    // The single database file stores two "system tables" with hardcoded schemas:
    //   sys_tables:  [table_name VARCHAR(64)] [first_page_id INT]
    //   sys_columns: [table_name VARCHAR(64)] [col_name VARCHAR(64)]
    //                [col_type INT] [max_length INT]

    // Load all metadata into memory
    void load_from_disk();

    // Serialization helpers for system table records
    static std::vector<char> serialize_sys_table_row(const std::string& table_name,
                                                     PageID first_page_id);
    static void deserialize_sys_table_row(const char* data, uint32_t len,
                                          std::string& table_name,
                                          PageID& first_page_id);

    static std::vector<char> serialize_sys_column_row(const std::string& table_name,
                                                      const std::string& col_name,
                                                      DataType col_type,
                                                      uint32_t max_length);
    static void deserialize_sys_column_row(const char* data, uint32_t len,
                                           std::string& table_name,
                                           std::string& col_name,
                                           DataType& col_type,
                                           uint32_t& max_length);
};

} // namespace minidb
