#pragma once

#include <string>
#include <vector>
#include <memory>
#include "catalog/catalog_manager.h"

namespace minidb {

// ---- Expression nodes (used in WHERE clauses) ----

enum class ExprType {
    COLUMN_REF,
    INT_LITERAL,
    STRING_LITERAL,
    BINARY_OP
};

enum class BinOp {
    EQ,    // =
    NEQ,   // != or <>
    LT,    // <
    GT,    // >
    LTE,   // <=
    GTE,   // >=
    AND,
    OR
};

struct Expr {
    ExprType type;
    virtual ~Expr() = default;
};

struct ColumnRefExpr : public Expr {
    std::string table_qualifier;  // empty if unqualified (e.g. "employees" in employees.id)
    std::string column_name;
    ColumnRefExpr(const std::string& name) : column_name(name) {
        type = ExprType::COLUMN_REF;
    }
    ColumnRefExpr(const std::string& tbl, const std::string& col)
        : table_qualifier(tbl), column_name(col) {
        type = ExprType::COLUMN_REF;
    }
};

struct IntLiteralExpr : public Expr {
    int32_t value;
    IntLiteralExpr(int32_t v) : value(v) {
        type = ExprType::INT_LITERAL;
    }
};

struct StringLiteralExpr : public Expr {
    std::string value;
    StringLiteralExpr(const std::string& v) : value(v) {
        type = ExprType::STRING_LITERAL;
    }
};

struct BinaryExpr : public Expr {
    BinOp op;
    std::unique_ptr<Expr> left;
    std::unique_ptr<Expr> right;
    BinaryExpr(BinOp o, std::unique_ptr<Expr> l, std::unique_ptr<Expr> r)
        : op(o), left(std::move(l)), right(std::move(r)) {
        type = ExprType::BINARY_OP;
    }
};

// ---- Statement nodes ----

enum class StmtType {
    CREATE_TABLE,
    DROP_TABLE,
    INSERT,
    SELECT,
    DELETE_STMT,
    CREATE_INDEX,
    BEGIN_TXN,
    COMMIT_TXN,
    ABORT_TXN
};

struct Statement {
    StmtType type;
    virtual ~Statement() = default;
};

struct CreateTableStmt : public Statement {
    std::string table_name;
    std::vector<ColumnDef> columns;

    CreateTableStmt() { type = StmtType::CREATE_TABLE; }
};

struct DropTableStmt : public Statement {
    std::string table_name;

    DropTableStmt() { type = StmtType::DROP_TABLE; }
};

struct InsertStmt : public Statement {
    std::string table_name;
    std::vector<std::string> values;  // String representations of values

    InsertStmt() { type = StmtType::INSERT; }
};

enum class JoinType { INNER, LEFT, RIGHT, CROSS };

struct JoinClause {
    JoinType join_type = JoinType::INNER;
    std::string table_name;
    std::unique_ptr<Expr> condition;  // ON condition; nullptr for CROSS JOIN
};

struct SelectStmt : public Statement {
    std::string table_name;
    std::vector<std::string> columns;           // column names (unqualified)
    std::vector<std::string> column_qualifiers; // parallel table qualifier (empty = none)
    bool select_all = false;
    std::unique_ptr<Expr> where_clause;
    std::vector<JoinClause> joins;

    SelectStmt() { type = StmtType::SELECT; }
};

struct DeleteStmt : public Statement {
    std::string table_name;
    std::unique_ptr<Expr> where_clause;  // nullptr means delete all

    DeleteStmt() { type = StmtType::DELETE_STMT; }
};

struct CreateIndexStmt : public Statement {
    std::string index_name;
    std::string table_name;
    std::string column_name;

    CreateIndexStmt() { type = StmtType::CREATE_INDEX; }
};

struct BeginStmt : public Statement {
    BeginStmt() { type = StmtType::BEGIN_TXN; }
};

struct CommitStmt : public Statement {
    CommitStmt() { type = StmtType::COMMIT_TXN; }
};

struct AbortStmt : public Statement {
    AbortStmt() { type = StmtType::ABORT_TXN; }
};

} // namespace minidb
