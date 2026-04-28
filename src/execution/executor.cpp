#include "execution/executor.h"
#include <algorithm>
#include <sstream>

namespace minidb {

Executor::Executor(CatalogManager& catalog, DiskManager& disk_mgr,
                   IndexManager& index_mgr, TransactionManager& txn_mgr)
    : catalog_(catalog), disk_mgr_(disk_mgr),
      index_mgr_(index_mgr), txn_mgr_(txn_mgr) {}

Executor::~Executor() {}

void Executor::execute(Statement* stmt) {
    switch (stmt->type) {
        case StmtType::CREATE_TABLE:
            execute_create_table(static_cast<CreateTableStmt*>(stmt));
            break;
        case StmtType::DROP_TABLE:
            execute_drop_table(static_cast<DropTableStmt*>(stmt));
            break;
        case StmtType::INSERT:
            execute_insert(static_cast<InsertStmt*>(stmt));
            break;
        case StmtType::SELECT:
            execute_select(static_cast<SelectStmt*>(stmt));
            break;
        case StmtType::DELETE_STMT:
            execute_delete(static_cast<DeleteStmt*>(stmt));
            break;
        case StmtType::CREATE_INDEX:
            execute_create_index(static_cast<CreateIndexStmt*>(stmt));
            break;
        case StmtType::BEGIN_TXN:
            execute_begin();
            break;
        case StmtType::COMMIT_TXN:
            execute_commit();
            break;
        case StmtType::ABORT_TXN:
            execute_abort();
            break;
    }
}

// ---------------------------------------------------------------------------
// DDL
// ---------------------------------------------------------------------------

void Executor::execute_create_table(CreateTableStmt* stmt) {
    if (txn_mgr_.is_active()) {
        std::cout << "Error: DDL statements are not allowed inside a transaction. "
                     "COMMIT or ABORT first." << std::endl;
        return;
    }
    bool ok = catalog_.create_table(stmt->table_name, stmt->columns);
    if (ok) {
        std::cout << "Table '" << stmt->table_name << "' created." << std::endl;
    } else {
        std::cout << "Error: table '" << stmt->table_name
                  << "' already exists." << std::endl;
    }
}

void Executor::execute_drop_table(DropTableStmt* stmt) {
    if (txn_mgr_.is_active()) {
        std::cout << "Error: DDL statements are not allowed inside a transaction. "
                     "COMMIT or ABORT first." << std::endl;
        return;
    }
    const TableInfo& info = catalog_.get_table(stmt->table_name);
    for (const auto& col : info.columns) {
        index_mgr_.drop_index(stmt->table_name, col.name);
    }
    bool ok = catalog_.drop_table(stmt->table_name);
    if (ok) {
        std::cout << "Table '" << stmt->table_name << "' dropped." << std::endl;
    } else {
        std::cout << "Error: table '" << stmt->table_name
                  << "' does not exist." << std::endl;
    }
}

void Executor::execute_create_index(CreateIndexStmt* stmt) {
    if (txn_mgr_.is_active()) {
        std::cout << "Error: DDL statements are not allowed inside a transaction. "
                     "COMMIT or ABORT first." << std::endl;
        return;
    }
    bool ok = index_mgr_.create_index(stmt->index_name, stmt->table_name,
                                       stmt->column_name, catalog_, disk_mgr_);
    if (ok) {
        std::cout << "Index '" << stmt->index_name << "' created on "
                  << stmt->table_name << "(" << stmt->column_name << ")." << std::endl;
    } else {
        std::cout << "Error: index already exists on "
                  << stmt->table_name << "(" << stmt->column_name << ")." << std::endl;
    }
}

// ---------------------------------------------------------------------------
// DML — INSERT
// ---------------------------------------------------------------------------

void Executor::execute_insert(InsertStmt* stmt) {
    const TableInfo& info = catalog_.get_table(stmt->table_name);
    Table table(info.first_page_id, disk_mgr_);

    // Transaction: snapshot the last page before the write so we can undo.
    if (txn_mgr_.is_active()) {
        register_txn_indexes(stmt->table_name);
        PageID last_page = table.get_last_page_id();
        if (last_page != INVALID_PAGE_ID) {
            txn_mgr_.log_page_before_write(last_page);
        }
    }

    std::vector<char> record = CatalogManager::serialize_record(info, stmt->values);
    auto [page_id, slot_id] = table.insert_record(record.data(),
                                                   static_cast<uint32_t>(record.size()));

    // If a new page was allocated (overflow), it has no before-image; logging
    // it as all-zeros allows abort to restore its "never existed" state.
    // The orphaned page is unreachable after the last page's before-image is
    // restored, so it is effectively a harmless page leak (same as DROP TABLE).

    // Update indexes
    for (size_t i = 0; i < info.columns.size(); i++) {
        if (index_mgr_.has_index(stmt->table_name, info.columns[i].name)) {
            index_mgr_.insert_entry(stmt->table_name, info.columns[i].name,
                                     stmt->values[i], info.columns[i].type,
                                     page_id, slot_id);
        }
    }

    std::cout << "Inserted 1 row into '" << stmt->table_name << "'." << std::endl;
}

// ---------------------------------------------------------------------------
// DML — SELECT  (uses rule-based Optimizer)
// ---------------------------------------------------------------------------

void Executor::execute_select(SelectStmt* stmt) {
    // Dispatch to join executor when JOIN clauses are present
    if (!stmt->joins.empty()) {
        execute_select_join(stmt);
        return;
    }

    const TableInfo& info = catalog_.get_table(stmt->table_name);
    Table table(info.first_page_id, disk_mgr_);

    // Determine which columns to display
    std::vector<size_t> col_indices;
    std::vector<std::string> col_names;

    if (stmt->select_all) {
        for (size_t i = 0; i < info.columns.size(); ++i) {
            col_indices.push_back(i);
            col_names.push_back(info.columns[i].name);
        }
    } else {
        for (const auto& name : stmt->columns) {
            for (size_t i = 0; i < info.columns.size(); ++i) {
                if (info.columns[i].name == name) {
                    col_indices.push_back(i);
                    col_names.push_back(name);
                    break;
                }
            }
        }
    }

    // Ask the optimizer for an access plan
    Optimizer optimizer(index_mgr_);
    QueryPlan qplan = optimizer.plan(stmt->where_clause.get(), info);

    std::vector<std::vector<std::string>> result_rows;

    if (qplan.method == AccessMethod::INDEX_SCAN) {
        // Index-accelerated path
        const auto& idx = qplan.index_info;
        auto record_ids = index_mgr_.search_op(stmt->table_name, idx.column_name,
                                                idx.value, idx.col_type, idx.op);

        for (const auto& rid : record_ids) {
            Page page;
            disk_mgr_.read_page(rid.page_id, page.get_data());
            char buf[PAGE_SIZE];
            uint32_t len = 0;
            if (!page.get_record(rid.slot_id, buf, len)) continue;

            std::vector<std::string> deserialized =
                CatalogManager::deserialize_record(info, buf, len);

            // Still apply the full WHERE filter (handles compound predicates
            // like col1 = 1 AND col2 > 5 where the index only covered col1)
            if (stmt->where_clause &&
                !evaluate_where(stmt->where_clause.get(), info, deserialized)) {
                continue;
            }

            std::vector<std::string> projected;
            for (size_t idx2 : col_indices) projected.push_back(deserialized[idx2]);
            result_rows.push_back(projected);
        }
    } else {
        // Full table scan
        auto rows = table.select_all();
        for (const auto& raw_row : rows) {
            std::vector<std::string> deserialized =
                CatalogManager::deserialize_record(info, raw_row.data.data(),
                                                   static_cast<uint32_t>(raw_row.data.size()));

            if (stmt->where_clause &&
                !evaluate_where(stmt->where_clause.get(), info, deserialized)) {
                continue;
            }

            std::vector<std::string> projected;
            for (size_t idx2 : col_indices) projected.push_back(deserialized[idx2]);
            result_rows.push_back(projected);
        }
    }

    // Pretty-print results
    std::vector<size_t> widths(col_names.size());
    for (size_t i = 0; i < col_names.size(); ++i) widths[i] = col_names[i].size();
    for (const auto& row : result_rows)
        for (size_t i = 0; i < row.size(); ++i)
            widths[i] = std::max(widths[i], row[i].size());

    auto print_separator = [&]() {
        std::cout << "+";
        for (size_t w : widths) std::cout << std::string(w + 2, '-') << "+";
        std::cout << std::endl;
    };

    print_separator();
    std::cout << "|";
    for (size_t i = 0; i < col_names.size(); ++i)
        std::cout << " " << std::left << std::setw(widths[i]) << col_names[i] << " |";
    std::cout << std::endl;
    print_separator();
    for (const auto& row : result_rows) {
        std::cout << "|";
        for (size_t i = 0; i < row.size(); ++i)
            std::cout << " " << std::left << std::setw(widths[i]) << row[i] << " |";
        std::cout << std::endl;
    }
    print_separator();

    std::cout << result_rows.size() << " row(s) returned.";
    if (qplan.method == AccessMethod::INDEX_SCAN) {
        std::cout << " [index scan on " << qplan.index_info.column_name << "]";
    } else {
        std::cout << " [full scan]";
    }
    std::cout << std::endl;
}

// ---------------------------------------------------------------------------
// DML — DELETE  (also uses Optimizer to narrow candidates)
// ---------------------------------------------------------------------------

void Executor::execute_delete(DeleteStmt* stmt) {
    const TableInfo& info = catalog_.get_table(stmt->table_name);
    Table table(info.first_page_id, disk_mgr_);

    // Collect candidate rows — use index if optimizer says so
    struct Candidate {
        PageID page_id;
        SlotID slot_id;
        std::vector<std::string> values;
    };
    std::vector<Candidate> candidates;

    Optimizer optimizer(index_mgr_);
    QueryPlan qplan = optimizer.plan(stmt->where_clause.get(), info);

    if (qplan.method == AccessMethod::INDEX_SCAN) {
        const auto& idx = qplan.index_info;
        auto record_ids = index_mgr_.search_op(stmt->table_name, idx.column_name,
                                                idx.value, idx.col_type, idx.op);
        for (const auto& rid : record_ids) {
            Page page;
            disk_mgr_.read_page(rid.page_id, page.get_data());
            char buf[PAGE_SIZE];
            uint32_t len = 0;
            if (!page.get_record(rid.slot_id, buf, len)) continue;
            auto deserialized = CatalogManager::deserialize_record(info, buf, len);
            candidates.push_back({rid.page_id, rid.slot_id, std::move(deserialized)});
        }
    } else {
        auto rows = table.select_all();
        for (const auto& raw_row : rows) {
            auto deserialized = CatalogManager::deserialize_record(
                info, raw_row.data.data(),
                static_cast<uint32_t>(raw_row.data.size()));
            candidates.push_back({raw_row.page_id, raw_row.slot_id, std::move(deserialized)});
        }
    }

    int deleted_count = 0;
    for (const auto& cand : candidates) {
        // Apply full WHERE filter (needed for compound predicates)
        if (stmt->where_clause &&
            !evaluate_where(stmt->where_clause.get(), info, cand.values)) {
            continue;
        }

        // Transaction: snapshot page before delete
        if (txn_mgr_.is_active()) {
            register_txn_indexes(stmt->table_name);
            txn_mgr_.log_page_before_write(cand.page_id);
        }

        table.delete_record(cand.page_id, cand.slot_id);

        for (size_t i = 0; i < info.columns.size(); i++) {
            if (index_mgr_.has_index(stmt->table_name, info.columns[i].name)) {
                index_mgr_.remove_entry(stmt->table_name, info.columns[i].name,
                                         cand.values[i], info.columns[i].type,
                                         cand.page_id, cand.slot_id);
            }
        }
        deleted_count++;
    }

    std::cout << "Deleted " << deleted_count << " row(s) from '"
              << stmt->table_name << "'." << std::endl;
}

// ---------------------------------------------------------------------------
// Transactions
// ---------------------------------------------------------------------------

void Executor::execute_begin() {
    try {
        txn_mgr_.begin();
        txn_modified_tables_.clear();
        txn_indexes_to_rebuild_.clear();
        std::cout << "BEGIN" << std::endl;
    } catch (const std::exception& e) {
        std::cout << "Error: " << e.what() << std::endl;
    }
}

void Executor::execute_commit() {
    try {
        txn_mgr_.commit();
        txn_modified_tables_.clear();
        txn_indexes_to_rebuild_.clear();
        std::cout << "COMMIT" << std::endl;
    } catch (const std::exception& e) {
        std::cout << "Error: " << e.what() << std::endl;
    }
}

void Executor::execute_abort() {
    try {
        txn_mgr_.abort();  // restores all logged pages on disk

        // Rebuild in-memory indexes for every table that was modified so
        // they reflect the restored on-disk state.
        for (const auto& ri : txn_indexes_to_rebuild_) {
            index_mgr_.drop_index(ri.table_name, ri.column_name);
            index_mgr_.create_index(ri.index_name, ri.table_name, ri.column_name,
                                     catalog_, disk_mgr_);
        }

        txn_modified_tables_.clear();
        txn_indexes_to_rebuild_.clear();
        std::cout << "ROLLBACK" << std::endl;
    } catch (const std::exception& e) {
        std::cout << "Error: " << e.what() << std::endl;
    }
}

// ---------------------------------------------------------------------------
// JOIN helpers
// ---------------------------------------------------------------------------

// One column in a combined (possibly multi-table) row
struct JoinCol {
    std::string table;   // table name this column belongs to
    std::string name;    // column name
    DataType    type;
    std::string val;     // empty string represents NULL (unmatched outer join)
    bool        is_null = false;
};

// Resolve a ColumnRefExpr against a combined row.
// Qualified refs (table.col) match by both table and col.
// Unqualified refs match the first column whose name matches.
static std::pair<bool, std::string> resolve_col(const ColumnRefExpr* ref,
                                                 const std::vector<JoinCol>& row) {
    for (const auto& jc : row) {
        if (!ref->table_qualifier.empty()) {
            if (jc.table == ref->table_qualifier && jc.name == ref->column_name)
                return {jc.type == DataType::INT, jc.val};
        } else {
            if (jc.name == ref->column_name)
                return {jc.type == DataType::INT, jc.val};
        }
    }
    return {false, ""};  // not found → treat as empty string
}

// Evaluate a WHERE / ON expression against a combined multi-table row
static bool eval_join_expr(Expr* expr, const std::vector<JoinCol>& row) {
    if (!expr) return true;

    switch (expr->type) {
        case ExprType::BINARY_OP: {
            auto* bin = static_cast<BinaryExpr*>(expr);

            if (bin->op == BinOp::AND)
                return eval_join_expr(bin->left.get(), row) &&
                       eval_join_expr(bin->right.get(), row);
            if (bin->op == BinOp::OR)
                return eval_join_expr(bin->left.get(), row) ||
                       eval_join_expr(bin->right.get(), row);

            // Resolve both sides
            std::string lv, rv;
            bool l_int = false, r_int = false;

            if (bin->left->type == ExprType::COLUMN_REF) {
                auto [is_int, val] = resolve_col(
                    static_cast<ColumnRefExpr*>(bin->left.get()), row);
                lv = val; l_int = is_int;
            } else if (bin->left->type == ExprType::INT_LITERAL) {
                lv = std::to_string(static_cast<IntLiteralExpr*>(bin->left.get())->value);
                l_int = true;
            } else if (bin->left->type == ExprType::STRING_LITERAL) {
                lv = static_cast<StringLiteralExpr*>(bin->left.get())->value;
            }

            if (bin->right->type == ExprType::COLUMN_REF) {
                auto [is_int, val] = resolve_col(
                    static_cast<ColumnRefExpr*>(bin->right.get()), row);
                rv = val; r_int = is_int;
            } else if (bin->right->type == ExprType::INT_LITERAL) {
                rv = std::to_string(static_cast<IntLiteralExpr*>(bin->right.get())->value);
                r_int = true;
            } else if (bin->right->type == ExprType::STRING_LITERAL) {
                rv = static_cast<StringLiteralExpr*>(bin->right.get())->value;
            }

            if (l_int && r_int) {
                int li = std::stoi(lv), ri = std::stoi(rv);
                switch (bin->op) {
                    case BinOp::EQ:  return li == ri;
                    case BinOp::NEQ: return li != ri;
                    case BinOp::LT:  return li <  ri;
                    case BinOp::GT:  return li >  ri;
                    case BinOp::LTE: return li <= ri;
                    case BinOp::GTE: return li >= ri;
                    default: return false;
                }
            } else {
                switch (bin->op) {
                    case BinOp::EQ:  return lv == rv;
                    case BinOp::NEQ: return lv != rv;
                    case BinOp::LT:  return lv <  rv;
                    case BinOp::GT:  return lv >  rv;
                    case BinOp::LTE: return lv <= rv;
                    case BinOp::GTE: return lv >= rv;
                    default: return false;
                }
            }
        }
        default:
            return true;
    }
}

// Scan a table and return its rows as a vector of JoinCol rows
static std::vector<std::vector<JoinCol>> scan_as_join_rows(
    const std::string& table_name,
    const TableInfo& info,
    DiskManager& disk_mgr)
{
    Table table(info.first_page_id, disk_mgr);
    auto raw_rows = table.select_all();
    std::vector<std::vector<JoinCol>> result;
    result.reserve(raw_rows.size());

    for (const auto& raw : raw_rows) {
        auto vals = CatalogManager::deserialize_record(
            info, raw.data.data(), static_cast<uint32_t>(raw.data.size()));
        std::vector<JoinCol> row;
        row.reserve(info.columns.size());
        for (size_t i = 0; i < info.columns.size(); ++i) {
            row.push_back({table_name, info.columns[i].name,
                           info.columns[i].type, vals[i], false});
        }
        result.push_back(std::move(row));
    }
    return result;
}

// Build a null row for a table (used in outer join unmatched padding)
static std::vector<JoinCol> null_row_for(const std::string& table_name,
                                          const TableInfo& info) {
    std::vector<JoinCol> row;
    for (const auto& col : info.columns) {
        row.push_back({table_name, col.name, col.type, "NULL", true});
    }
    return row;
}

// Concatenate two JoinCol rows into one flat row
static std::vector<JoinCol> concat_rows(const std::vector<JoinCol>& a,
                                         const std::vector<JoinCol>& b) {
    std::vector<JoinCol> result;
    result.reserve(a.size() + b.size());
    result.insert(result.end(), a.begin(), a.end());
    result.insert(result.end(), b.begin(), b.end());
    return result;
}

void Executor::execute_select_join(SelectStmt* stmt) {
    // Build the left table's initial row set
    const TableInfo& left_info = catalog_.get_table(stmt->table_name);
    auto current = scan_as_join_rows(stmt->table_name, left_info, disk_mgr_);

    // Process each JOIN clause in order (chained nested-loop joins)
    for (const auto& jc : stmt->joins) {
        const TableInfo& right_info = catalog_.get_table(jc.table_name);
        auto right_rows = scan_as_join_rows(jc.table_name, right_info, disk_mgr_);

        std::vector<std::vector<JoinCol>> next;

        if (jc.join_type == JoinType::RIGHT) {
            // RIGHT JOIN: outer loop on right rows, inner on left (current)
            for (const auto& r : right_rows) {
                bool matched = false;
                for (const auto& l : current) {
                    auto combined = concat_rows(l, r);
                    if (eval_join_expr(jc.condition.get(), combined)) {
                        next.push_back(std::move(combined));
                        matched = true;
                    }
                }
                if (!matched) {
                    auto null_left = null_row_for(stmt->table_name, left_info);
                    // For chained joins, null_left has left_info columns — pad correctly
                    // The current set has combined columns, so we use current[0] size as padding
                    std::vector<JoinCol> padded;
                    if (!current.empty()) {
                        for (size_t i = 0; i < current[0].size(); ++i) {
                            padded.push_back({current[0][i].table, current[0][i].name,
                                              current[0][i].type, "NULL", true});
                        }
                    }
                    padded.insert(padded.end(), r.begin(), r.end());
                    next.push_back(std::move(padded));
                }
            }
        } else {
            // INNER, LEFT, CROSS — outer loop on left (current)
            for (const auto& l : current) {
                bool matched = false;
                for (const auto& r : right_rows) {
                    auto combined = concat_rows(l, r);
                    bool cond_ok = (jc.join_type == JoinType::CROSS) ||
                                   eval_join_expr(jc.condition.get(), combined);
                    if (cond_ok) {
                        next.push_back(std::move(combined));
                        matched = true;
                    }
                }
                if (!matched && jc.join_type == JoinType::LEFT) {
                    auto null_right = null_row_for(jc.table_name, right_info);
                    next.push_back(concat_rows(l, null_right));
                }
            }
        }

        current = std::move(next);
    }

    // Apply WHERE filter on combined rows
    std::vector<std::vector<JoinCol>> filtered;
    for (auto& row : current) {
        if (!stmt->where_clause ||
            eval_join_expr(stmt->where_clause.get(), row)) {
            filtered.push_back(std::move(row));
        }
    }

    // Determine output columns and headers
    // When SELECT *, include all columns prefixed with table.col
    std::vector<std::string> headers;
    std::vector<std::vector<std::string>> result_rows;

    // Collect all table names involved (for ambiguity detection)
    std::set<std::string> tables_in_query;
    tables_in_query.insert(stmt->table_name);
    for (const auto& jc : stmt->joins) tables_in_query.insert(jc.table_name);

    if (stmt->select_all) {
        if (!filtered.empty()) {
            for (const auto& jc : filtered[0]) {
                headers.push_back(jc.table + "." + jc.name);
            }
        }
        for (const auto& row : filtered) {
            std::vector<std::string> out;
            for (const auto& jc : row) out.push_back(jc.is_null ? "NULL" : jc.val);
            result_rows.push_back(std::move(out));
        }
    } else {
        // Build headers from the requested column list
        for (size_t ci = 0; ci < stmt->columns.size(); ++ci) {
            const std::string& qual = stmt->column_qualifiers[ci];
            const std::string& col  = stmt->columns[ci];
            headers.push_back(qual.empty() ? col : qual + "." + col);
        }

        for (const auto& row : filtered) {
            std::vector<std::string> out;
            for (size_t ci = 0; ci < stmt->columns.size(); ++ci) {
                const std::string& qual = stmt->column_qualifiers[ci];
                const std::string& col  = stmt->columns[ci];
                std::string found;
                for (const auto& jc : row) {
                    if (!qual.empty()) {
                        if (jc.table == qual && jc.name == col) {
                            found = jc.is_null ? "NULL" : jc.val;
                            break;
                        }
                    } else {
                        if (jc.name == col) {
                            found = jc.is_null ? "NULL" : jc.val;
                            break;
                        }
                    }
                }
                out.push_back(found);
            }
            result_rows.push_back(std::move(out));
        }
    }

    // Pretty-print results
    if (headers.empty()) {
        std::cout << "0 row(s) returned. [nested loop join]" << std::endl;
        return;
    }
    std::vector<size_t> widths(headers.size());
    for (size_t i = 0; i < headers.size(); ++i) widths[i] = headers[i].size();
    for (const auto& row : result_rows)
        for (size_t i = 0; i < row.size(); ++i)
            widths[i] = std::max(widths[i], row[i].size());

    auto print_sep = [&]() {
        std::cout << "+";
        for (size_t w : widths) std::cout << std::string(w + 2, '-') << "+";
        std::cout << "\n";
    };

    print_sep();
    std::cout << "|";
    for (size_t i = 0; i < headers.size(); ++i)
        std::cout << " " << std::left << std::setw(widths[i]) << headers[i] << " |";
    std::cout << "\n";
    print_sep();
    for (const auto& row : result_rows) {
        std::cout << "|";
        for (size_t i = 0; i < row.size(); ++i)
            std::cout << " " << std::left << std::setw(widths[i]) << row[i] << " |";
        std::cout << "\n";
    }
    print_sep();

    std::cout << result_rows.size() << " row(s) returned. [nested loop join]\n";
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

void Executor::register_txn_indexes(const std::string& table_name) {
    if (txn_modified_tables_.count(table_name)) return;  // already registered
    txn_modified_tables_.insert(table_name);

    if (!catalog_.table_exists(table_name)) return;
    const TableInfo& info = catalog_.get_table(table_name);
    for (const auto& col : info.columns) {
        if (index_mgr_.has_index(table_name, col.name)) {
            std::string iname = index_mgr_.get_index_name(table_name, col.name);
            txn_indexes_to_rebuild_.push_back({iname, table_name, col.name});
        }
    }
}

bool Executor::evaluate_where(Expr* expr, const TableInfo& info,
                               const std::vector<std::string>& row) {
    if (!expr) return true;

    switch (expr->type) {
        case ExprType::BINARY_OP: {
            auto* bin = static_cast<BinaryExpr*>(expr);

            if (bin->op == BinOp::AND) {
                return evaluate_where(bin->left.get(), info, row) &&
                       evaluate_where(bin->right.get(), info, row);
            }
            if (bin->op == BinOp::OR) {
                return evaluate_where(bin->left.get(), info, row) ||
                       evaluate_where(bin->right.get(), info, row);
            }

            std::string left_val, right_val;
            bool left_is_int = false, right_is_int = false;

            if (bin->left->type == ExprType::COLUMN_REF) {
                auto* col_ref = static_cast<ColumnRefExpr*>(bin->left.get());
                for (size_t i = 0; i < info.columns.size(); ++i) {
                    if (info.columns[i].name == col_ref->column_name) {
                        left_val = row[i];
                        left_is_int = (info.columns[i].type == DataType::INT);
                        break;
                    }
                }
            } else if (bin->left->type == ExprType::INT_LITERAL) {
                left_val = std::to_string(static_cast<IntLiteralExpr*>(bin->left.get())->value);
                left_is_int = true;
            } else if (bin->left->type == ExprType::STRING_LITERAL) {
                left_val = static_cast<StringLiteralExpr*>(bin->left.get())->value;
            }

            if (bin->right->type == ExprType::COLUMN_REF) {
                auto* col_ref = static_cast<ColumnRefExpr*>(bin->right.get());
                for (size_t i = 0; i < info.columns.size(); ++i) {
                    if (info.columns[i].name == col_ref->column_name) {
                        right_val = row[i];
                        right_is_int = (info.columns[i].type == DataType::INT);
                        break;
                    }
                }
            } else if (bin->right->type == ExprType::INT_LITERAL) {
                right_val = std::to_string(static_cast<IntLiteralExpr*>(bin->right.get())->value);
                right_is_int = true;
            } else if (bin->right->type == ExprType::STRING_LITERAL) {
                right_val = static_cast<StringLiteralExpr*>(bin->right.get())->value;
            }

            if (left_is_int && right_is_int) {
                int lv = std::stoi(left_val);
                int rv = std::stoi(right_val);
                switch (bin->op) {
                    case BinOp::EQ:  return lv == rv;
                    case BinOp::NEQ: return lv != rv;
                    case BinOp::LT:  return lv <  rv;
                    case BinOp::GT:  return lv >  rv;
                    case BinOp::LTE: return lv <= rv;
                    case BinOp::GTE: return lv >= rv;
                    default: return false;
                }
            } else {
                switch (bin->op) {
                    case BinOp::EQ:  return left_val == right_val;
                    case BinOp::NEQ: return left_val != right_val;
                    case BinOp::LT:  return left_val <  right_val;
                    case BinOp::GT:  return left_val >  right_val;
                    case BinOp::LTE: return left_val <= right_val;
                    case BinOp::GTE: return left_val >= right_val;
                    default: return false;
                }
            }
        }
        default:
            return true;
    }
}

} // namespace minidb
