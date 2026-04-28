#include "execution/optimizer.h"

namespace minidb {

Optimizer::Optimizer(const IndexManager& index_mgr)
    : index_mgr_(index_mgr) {}

QueryPlan Optimizer::plan(Expr* where_clause, const TableInfo& info) const {
    QueryPlan qp;

    if (!where_clause) {
        qp.method = AccessMethod::FULL_SCAN;
        return qp;
    }

    IndexScanInfo scan_info;

    // Rule 1: prefer equality predicates first (most selective)
    if (find_best_predicate(where_clause, info, /*eq_only=*/true, scan_info)) {
        qp.method = AccessMethod::INDEX_SCAN;
        qp.index_info = scan_info;
        return qp;
    }

    // Rule 2: accept any range predicate on an indexed column
    if (find_best_predicate(where_clause, info, /*eq_only=*/false, scan_info)) {
        qp.method = AccessMethod::INDEX_SCAN;
        qp.index_info = scan_info;
        return qp;
    }

    // Rule 3: fall back to full scan (OR conditions, no index, etc.)
    qp.method = AccessMethod::FULL_SCAN;
    return qp;
}

bool Optimizer::find_best_predicate(Expr* expr, const TableInfo& info,
                                     bool eq_only, IndexScanInfo& out) const {
    if (!expr || expr->type != ExprType::BINARY_OP) return false;

    auto* bin = static_cast<BinaryExpr*>(expr);

    // OR: cannot use a single index safely without a bitmap union
    if (bin->op == BinOp::OR) return false;

    // AND: check both branches and return the best result
    if (bin->op == BinOp::AND) {
        IndexScanInfo left_info, right_info;
        bool left_ok  = find_best_predicate(bin->left.get(),  info, eq_only, left_info);
        bool right_ok = find_best_predicate(bin->right.get(), info, eq_only, right_info);

        if (left_ok && right_ok) {
            // Both have an indexable predicate: prefer equality over range
            bool left_eq  = (left_info.op  == "=");
            bool right_eq = (right_info.op == "=");
            if (left_eq && !right_eq) { out = left_info;  return true; }
            if (right_eq && !left_eq) { out = right_info; return true; }
            out = left_info;  // same priority: pick left
            return true;
        }
        if (left_ok)  { out = left_info;  return true; }
        if (right_ok) { out = right_info; return true; }
        return false;
    }

    // It's a comparison operator — check if left=column, right=literal
    if (bin->left->type != ExprType::COLUMN_REF) return false;

    auto* col_ref = static_cast<ColumnRefExpr*>(bin->left.get());
    const std::string& col_name = col_ref->column_name;

    // Map BinOp → operator string (skip NEQ: index can't help with !=)
    std::string op_str;
    switch (bin->op) {
        case BinOp::EQ:  op_str = "=";  break;
        case BinOp::LT:  op_str = "<";  break;
        case BinOp::GT:  op_str = ">";  break;
        case BinOp::LTE: op_str = "<="; break;
        case BinOp::GTE: op_str = ">="; break;
        default: return false;
    }

    // If caller only wants equalities, reject ranges
    if (eq_only && op_str != "=") return false;

    // Find the column type in the table schema
    DataType col_type = DataType::INT;
    bool found_col = false;
    for (const auto& col : info.columns) {
        if (col.name == col_name) {
            col_type = col.type;
            found_col = true;
            break;
        }
    }
    if (!found_col) return false;

    // Only use an index if one actually exists for this column
    if (!index_mgr_.has_index(info.name, col_name)) return false;

    // Right side must be a literal value
    std::string value;
    if (bin->right->type == ExprType::INT_LITERAL) {
        value = std::to_string(static_cast<IntLiteralExpr*>(bin->right.get())->value);
    } else if (bin->right->type == ExprType::STRING_LITERAL) {
        value = static_cast<StringLiteralExpr*>(bin->right.get())->value;
    } else {
        return false;
    }

    out.column_name = col_name;
    out.value       = value;
    out.op          = op_str;
    out.col_type    = col_type;
    return true;
}

} // namespace minidb
