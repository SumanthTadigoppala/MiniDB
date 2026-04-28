#include "index/index_manager.h"
#include <iostream>

namespace minidb {

bool IndexManager::create_index(const std::string& index_name,
                                 const std::string& table_name,
                                 const std::string& column_name,
                                 CatalogManager& catalog,
                                 DiskManager& disk_mgr) {
    std::string key = make_key(table_name, column_name);
    if (indexes_.count(key)) {
        return false;  // Index already exists
    }

    // Look up the table schema
    const TableInfo& info = catalog.get_table(table_name);

    // Find the column index and type
    int col_idx = -1;
    DataType col_type = DataType::INT;
    for (size_t i = 0; i < info.columns.size(); i++) {
        if (info.columns[i].name == column_name) {
            col_idx = static_cast<int>(i);
            col_type = info.columns[i].type;
            break;
        }
    }

    if (col_idx < 0) {
        std::cerr << "Error: column '" << column_name
                  << "' not found in table '" << table_name << "'." << std::endl;
        return false;
    }

    // Create the index entry
    auto entry = std::make_unique<IndexEntry>();
    entry->index_name = index_name;
    entry->table_name = table_name;
    entry->column_name = column_name;
    entry->key_type = col_type;

    if (col_type == DataType::INT) {
        entry->int_tree = std::make_unique<BPlusTree<int>>(128);
    } else {
        entry->str_tree = std::make_unique<BPlusTree<std::string>>(128);
    }

    // Scan existing table data and populate the index
    Table table(info.first_page_id, disk_mgr);
    auto rows = table.select_all();

    for (const auto& row : rows) {
        auto deserialized = CatalogManager::deserialize_record(
            info, row.data.data(), static_cast<uint32_t>(row.data.size()));

        const std::string& val = deserialized[col_idx];

        if (col_type == DataType::INT) {
            int int_val = std::stoi(val);
            entry->int_tree->insert(int_val, row.page_id, row.slot_id);
        } else {
            entry->str_tree->insert(val, row.page_id, row.slot_id);
        }
    }

    indexes_[key] = std::move(entry);
    return true;
}

bool IndexManager::drop_index(const std::string& table_name,
                               const std::string& column_name) {
    std::string key = make_key(table_name, column_name);
    return indexes_.erase(key) > 0;
}

bool IndexManager::has_index(const std::string& table_name,
                              const std::string& column_name) const {
    return indexes_.count(make_key(table_name, column_name)) > 0;
}

std::vector<RecordID> IndexManager::search(const std::string& table_name,
                                            const std::string& column_name,
                                            const std::string& key_str,
                                            DataType key_type) const {
    return search_op(table_name, column_name, key_str, key_type, "=");
}

std::vector<RecordID> IndexManager::search_op(const std::string& table_name,
                                               const std::string& column_name,
                                               const std::string& key_str,
                                               DataType key_type,
                                               const std::string& op) const {
    std::string key = make_key(table_name, column_name);
    auto it = indexes_.find(key);
    if (it == indexes_.end()) return {};

    const auto& entry = it->second;

    if (key_type == DataType::INT && entry->int_tree) {
        int int_key = std::stoi(key_str);
        return entry->int_tree->search_op(int_key, op);
    } else if (entry->str_tree) {
        return entry->str_tree->search_op(key_str, op);
    }

    return {};
}

void IndexManager::insert_entry(const std::string& table_name,
                                 const std::string& column_name,
                                 const std::string& key_str,
                                 DataType key_type,
                                 PageID page_id, SlotID slot_id) {
    std::string key = make_key(table_name, column_name);
    auto it = indexes_.find(key);
    if (it == indexes_.end()) return;

    auto& entry = it->second;

    if (key_type == DataType::INT && entry->int_tree) {
        entry->int_tree->insert(std::stoi(key_str), page_id, slot_id);
    } else if (entry->str_tree) {
        entry->str_tree->insert(key_str, page_id, slot_id);
    }
}

void IndexManager::remove_entry(const std::string& table_name,
                                 const std::string& column_name,
                                 const std::string& key_str,
                                 DataType key_type,
                                 PageID page_id, SlotID slot_id) {
    std::string key = make_key(table_name, column_name);
    auto it = indexes_.find(key);
    if (it == indexes_.end()) return;

    auto& entry = it->second;

    if (key_type == DataType::INT && entry->int_tree) {
        entry->int_tree->remove(std::stoi(key_str), page_id, slot_id);
    } else if (entry->str_tree) {
        entry->str_tree->remove(key_str, page_id, slot_id);
    }
}

std::vector<std::string> IndexManager::get_all_indexes() const {
    std::vector<std::string> result;
    for (const auto& [key, entry] : indexes_) {
        result.push_back(entry->index_name + " ON " + entry->table_name +
                          "(" + entry->column_name + ")");
    }
    return result;
}

DataType IndexManager::get_index_type(const std::string& table_name,
                                       const std::string& column_name) const {
    std::string key = make_key(table_name, column_name);
    auto it = indexes_.find(key);
    if (it == indexes_.end()) return DataType::INT;
    return it->second->key_type;
}

std::string IndexManager::get_index_name(const std::string& table_name,
                                          const std::string& column_name) const {
    std::string key = make_key(table_name, column_name);
    auto it = indexes_.find(key);
    if (it == indexes_.end()) return "";
    return it->second->index_name;
}

} // namespace minidb
