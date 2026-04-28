#pragma once

#include "index/bplus_tree.h"
#include "catalog/catalog_manager.h"
#include "storage/table.h"
#include "storage/disk_manager.h"
#include <string>
#include <unordered_map>
#include <memory>

namespace minidb {

class IndexManager {
public:
    IndexManager() = default;
    ~IndexManager() = default;

    // Create an index on (table_name, column_name).
    // Scans existing table data to populate the tree.
    bool create_index(const std::string& index_name,
                      const std::string& table_name,
                      const std::string& column_name,
                      CatalogManager& catalog,
                      DiskManager& disk_mgr);

    // Drop an index
    bool drop_index(const std::string& table_name,
                    const std::string& column_name);

    // Check if an index exists on (table, column)
    bool has_index(const std::string& table_name,
                   const std::string& column_name) const;

    // Point search via index
    std::vector<RecordID> search(const std::string& table_name,
                                 const std::string& column_name,
                                 const std::string& key_str,
                                 DataType key_type) const;

    // Operator search via index (=, <, >, <=, >=)
    std::vector<RecordID> search_op(const std::string& table_name,
                                    const std::string& column_name,
                                    const std::string& key_str,
                                    DataType key_type,
                                    const std::string& op) const;

    // Insert a key entry when a record is inserted
    void insert_entry(const std::string& table_name,
                      const std::string& column_name,
                      const std::string& key_str,
                      DataType key_type,
                      PageID page_id, SlotID slot_id);

    // Remove a key entry when a record is deleted
    void remove_entry(const std::string& table_name,
                      const std::string& column_name,
                      const std::string& key_str,
                      DataType key_type,
                      PageID page_id, SlotID slot_id);

    // Get all index names
    std::vector<std::string> get_all_indexes() const;

    // Get the column type for a given table/column index
    DataType get_index_type(const std::string& table_name,
                            const std::string& column_name) const;

    // Get the index name for a given table/column (returns "" if not found)
    std::string get_index_name(const std::string& table_name,
                               const std::string& column_name) const;

private:
    // Key = "table_name.column_name"
    static std::string make_key(const std::string& table, const std::string& col) {
        return table + "." + col;
    }

    struct IndexEntry {
        std::string index_name;
        std::string table_name;
        std::string column_name;
        DataType key_type;
        // We store one tree per type; only one will be active
        std::unique_ptr<BPlusTree<int>> int_tree;
        std::unique_ptr<BPlusTree<std::string>> str_tree;
    };

    std::unordered_map<std::string, std::unique_ptr<IndexEntry>> indexes_;
};

} // namespace minidb
