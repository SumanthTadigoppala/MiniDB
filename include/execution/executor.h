#pragma once

#include "parser/ast.h"
#include "catalog/catalog_manager.h"
#include "buffer/buffer_manager.h"
#include "storage/table.h"
#include "storage/disk_manager.h"
#include "index/index_manager.h"
#include "execution/optimizer.h"
#include "transaction/transaction_manager.h"
#include <vector>
#include <string>
#include <set>
#include <unordered_map>
#include <iostream>
#include <iomanip>

namespace minidb {

class Executor {
public:
    Executor(CatalogManager& catalog, DiskManager& disk_mgr,
             IndexManager& index_mgr, TransactionManager& txn_mgr);
    ~Executor();

    // Execute one parsed statement. Prints results to stdout.
    void execute(Statement* stmt);

private:
    void execute_create_table(CreateTableStmt* stmt);
    void execute_drop_table(DropTableStmt* stmt);
    void execute_insert(InsertStmt* stmt);
    void execute_select(SelectStmt* stmt);
    void execute_select_join(SelectStmt* stmt);  // dispatched when JOIN clauses present
    void execute_delete(DeleteStmt* stmt);
    void execute_create_index(CreateIndexStmt* stmt);
    void execute_begin();
    void execute_commit();
    void execute_abort();

    // Evaluate a WHERE expression against a deserialized row
    bool evaluate_where(Expr* expr, const TableInfo& info,
                        const std::vector<std::string>& row);

    // Track indexes that need to be rebuilt if the current transaction aborts.
    // Call before modifying a table within an active transaction.
    void register_txn_indexes(const std::string& table_name);

    CatalogManager&      catalog_;
    DiskManager&         disk_mgr_;
    IndexManager&        index_mgr_;
    TransactionManager&  txn_mgr_;

    // Tables modified in the current transaction (cleared on BEGIN/COMMIT/ABORT)
    std::set<std::string> txn_modified_tables_;

    // Index rebuild info for abort recovery: {index_name, table_name, column_name}
    struct IndexRebuildInfo {
        std::string index_name;
        std::string table_name;
        std::string column_name;
    };
    std::vector<IndexRebuildInfo> txn_indexes_to_rebuild_;
};

} // namespace minidb
