#include "parser/parser.h"
#include <iostream>
#include <algorithm>

namespace minidb {

Parser::Parser(Lexer& lexer, CatalogManager* catalog)
    : lexer_(lexer), catalog_(catalog) {}

// Error helpers

void Parser::error(const std::string& message) {
    Token tok = lexer_.peek_token();
    throw std::runtime_error("Parse error at position " +
                             std::to_string(tok.position) + ": " + message);
}

void Parser::error_at(int position, const std::string& message) {
    throw std::runtime_error("Parse error at position " +
                             std::to_string(position) + ": " + message);
}

// Token helpers
Token Parser::expect(TokenType type) {
    Token tok = lexer_.next_token();
    if (tok.type != type) {
        throw std::runtime_error("Parse error at position " +
                                 std::to_string(tok.position) +
                                 ": expected " + token_type_to_string(type) +
                                 " but got '" + tok.value + "'");
    }
    return tok;
}

Token Parser::expect_identifier() {
    return expect(TokenType::IDENTIFIER);
}

bool Parser::match(TokenType type) {
    Token tok = lexer_.peek_token();
    if (tok.type == type) {
        lexer_.next_token(); // consume
        return true;
    }
    return false;
}

// Main parse entry point
std::unique_ptr<Statement> Parser::parse() {
    Token tok = lexer_.peek_token();

    switch (tok.type) {
        case TokenType::KW_CREATE: {
            // Peek further to distinguish CREATE TABLE vs CREATE INDEX
            lexer_.next_token(); // consume CREATE
            Token next = lexer_.peek_token();
            if (next.type == TokenType::KW_INDEX) {
                return parse_create_index();
            } else if (next.type == TokenType::KW_TABLE) {
                return parse_create_table();
            } else {
                error("expected TABLE or INDEX after CREATE");
            }
        }
        case TokenType::KW_DROP:
            return parse_drop_table();
        case TokenType::KW_INSERT:
            return parse_insert();
        case TokenType::KW_SELECT:
            return parse_select();
        case TokenType::KW_DELETE:
            return parse_delete();
        case TokenType::KW_BEGIN:
            lexer_.next_token();
            match(TokenType::SEMICOLON);
            return std::make_unique<BeginStmt>();
        case TokenType::KW_COMMIT:
            lexer_.next_token();
            match(TokenType::SEMICOLON);
            return std::make_unique<CommitStmt>();
        case TokenType::KW_ABORT:
        case TokenType::KW_ROLLBACK:
            lexer_.next_token();
            match(TokenType::SEMICOLON);
            return std::make_unique<AbortStmt>();
        default:
            error("expected SQL statement (SELECT, INSERT, DELETE, CREATE TABLE, CREATE INDEX, DROP TABLE, BEGIN, COMMIT, ABORT/ROLLBACK)");
    }
}

// CREATE TABLE name (col1 type1, col2 type2(len), ...)
// Note: CREATE keyword already consumed by parse()
std::unique_ptr<Statement> Parser::parse_create_table() {
    expect(TokenType::KW_TABLE);

    auto stmt = std::make_unique<CreateTableStmt>();
    Token name_tok = expect_identifier();
    stmt->table_name = name_tok.value;

    // Semantic check: table should not already exist
    if (catalog_ && catalog_->table_exists(stmt->table_name)) {
        error_at(name_tok.position,
                 "table '" + stmt->table_name + "' already exists");
    }

    expect(TokenType::LPAREN);

    // Parse column definitions
    do {
        Token col_name = expect_identifier();

        Token type_tok = lexer_.next_token();
        DataType dt;
        uint32_t max_len = 4;

        if (type_tok.type == TokenType::KW_INT) {
            dt = DataType::INT;
            max_len = 4;
        } else if (type_tok.type == TokenType::KW_VARCHAR) {
            dt = DataType::VARCHAR;
            expect(TokenType::LPAREN);
            Token len_tok = expect(TokenType::INT_LITERAL);
            max_len = std::stoul(len_tok.value);
            expect(TokenType::RPAREN);
        } else {
            error_at(type_tok.position,
                     "expected data type (INT or VARCHAR), got '" + type_tok.value + "'");
        }

        stmt->columns.emplace_back(col_name.value, dt, max_len);

    } while (match(TokenType::COMMA));

    expect(TokenType::RPAREN);
    match(TokenType::SEMICOLON); // optional

    return stmt;
}

// CREATE INDEX index_name ON table_name (column_name)
// Note: CREATE keyword already consumed by parse()
std::unique_ptr<Statement> Parser::parse_create_index() {
    expect(TokenType::KW_INDEX);

    auto stmt = std::make_unique<CreateIndexStmt>();
    Token idx_name = expect_identifier();
    stmt->index_name = idx_name.value;

    expect(TokenType::KW_ON);

    Token tbl_name = expect_identifier();
    stmt->table_name = tbl_name.value;

    // Semantic check: table must exist
    if (catalog_ && !catalog_->table_exists(stmt->table_name)) {
        error_at(tbl_name.position,
                 "table '" + stmt->table_name + "' does not exist");
    }

    expect(TokenType::LPAREN);
    Token col_name = expect_identifier();
    stmt->column_name = col_name.value;

    // Semantic check: column must exist in table
    if (catalog_ && catalog_->table_exists(stmt->table_name)) {
        const TableInfo& info = catalog_->get_table(stmt->table_name);
        bool found = false;
        for (const auto& col : info.columns) {
            if (col.name == stmt->column_name) {
                found = true;
                break;
            }
        }
        if (!found) {
            error("unknown column '" + stmt->column_name +
                  "' in table '" + stmt->table_name + "'");
        }
    }

    expect(TokenType::RPAREN);
    match(TokenType::SEMICOLON);

    return stmt;
}

// DROP TABLE name
std::unique_ptr<Statement> Parser::parse_drop_table() {
    expect(TokenType::KW_DROP);
    expect(TokenType::KW_TABLE);

    auto stmt = std::make_unique<DropTableStmt>();
    Token name_tok = expect_identifier();
    stmt->table_name = name_tok.value;

    // Semantic check
    if (catalog_ && !catalog_->table_exists(stmt->table_name)) {
        error_at(name_tok.position,
                 "table '" + stmt->table_name + "' does not exist");
    }

    match(TokenType::SEMICOLON);
    return stmt;
}

// INSERT INTO name VALUES (v1, v2, ...)
std::unique_ptr<Statement> Parser::parse_insert() {
    expect(TokenType::KW_INSERT);
    expect(TokenType::KW_INTO);

    auto stmt = std::make_unique<InsertStmt>();
    Token name_tok = expect_identifier();
    stmt->table_name = name_tok.value;

    // Semantic check
    if (catalog_ && !catalog_->table_exists(stmt->table_name)) {
        error_at(name_tok.position,
                 "table '" + stmt->table_name + "' does not exist");
    }

    expect(TokenType::KW_VALUES);
    expect(TokenType::LPAREN);

    // Parse values
    do {
        Token val = lexer_.next_token();
        if (val.type == TokenType::INT_LITERAL) {
            stmt->values.push_back(val.value);
        } else if (val.type == TokenType::STRING_LITERAL) {
            stmt->values.push_back(val.value);
        } else {
            error_at(val.position,
                     "expected a value (integer or string), got '" + val.value + "'");
        }
    } while (match(TokenType::COMMA));

    expect(TokenType::RPAREN);

    // Semantic check: value count matches column count
    if (catalog_ && catalog_->table_exists(stmt->table_name)) {
        const TableInfo& info = catalog_->get_table(stmt->table_name);
        if (stmt->values.size() != info.columns.size()) {
            error("expected " + std::to_string(info.columns.size()) +
                  " values but got " + std::to_string(stmt->values.size()));
        }
    }

    match(TokenType::SEMICOLON);
    return stmt;
}

// SELECT col1, col2, ... | * FROM name [JOIN ...] [WHERE expr]
std::unique_ptr<Statement> Parser::parse_select() {
    expect(TokenType::KW_SELECT);

    auto stmt = std::make_unique<SelectStmt>();

    // Column list: *, col, or table.col
    Token tok = lexer_.peek_token();
    if (tok.type == TokenType::STAR) {
        lexer_.next_token();
        stmt->select_all = true;
    } else {
        do {
            Token col_or_tbl = expect_identifier();
            if (lexer_.peek_token().type == TokenType::DOT) {
                lexer_.next_token();  // consume '.'
                Token col = expect_identifier();
                stmt->column_qualifiers.push_back(col_or_tbl.value);
                stmt->columns.push_back(col.value);
            } else {
                stmt->column_qualifiers.push_back("");
                stmt->columns.push_back(col_or_tbl.value);
            }
        } while (match(TokenType::COMMA));
    }

    expect(TokenType::KW_FROM);
    Token name_tok = expect_identifier();
    stmt->table_name = name_tok.value;

    // Semantic check: left table exists
    if (catalog_ && !catalog_->table_exists(stmt->table_name)) {
        error_at(name_tok.position,
                 "table '" + stmt->table_name + "' does not exist");
    }

    // Parse zero or more JOIN clauses
    while (true) {
        tok = lexer_.peek_token();
        JoinType jtype = JoinType::INNER;
        bool is_join = false;

        if (tok.type == TokenType::KW_JOIN) {
            lexer_.next_token();
            jtype = JoinType::INNER;
            is_join = true;
        } else if (tok.type == TokenType::KW_INNER) {
            lexer_.next_token();
            expect(TokenType::KW_JOIN);
            jtype = JoinType::INNER;
            is_join = true;
        } else if (tok.type == TokenType::KW_LEFT) {
            lexer_.next_token();
            match(TokenType::KW_OUTER);  // OUTER is optional
            expect(TokenType::KW_JOIN);
            jtype = JoinType::LEFT;
            is_join = true;
        } else if (tok.type == TokenType::KW_RIGHT) {
            lexer_.next_token();
            match(TokenType::KW_OUTER);
            expect(TokenType::KW_JOIN);
            jtype = JoinType::RIGHT;
            is_join = true;
        } else if (tok.type == TokenType::KW_CROSS) {
            lexer_.next_token();
            expect(TokenType::KW_JOIN);
            jtype = JoinType::CROSS;
            is_join = true;
        }

        if (!is_join) break;

        JoinClause jc;
        jc.join_type = jtype;
        Token join_tbl = expect_identifier();
        jc.table_name = join_tbl.value;

        if (catalog_ && !catalog_->table_exists(jc.table_name)) {
            error_at(join_tbl.position,
                     "table '" + jc.table_name + "' does not exist");
        }

        if (jtype != JoinType::CROSS) {
            expect(TokenType::KW_ON);
            jc.condition = parse_expression();
        }

        stmt->joins.push_back(std::move(jc));
    }

    // For single-table queries, validate column names against the catalog
    if (stmt->joins.empty() && catalog_ && !stmt->select_all &&
        catalog_->table_exists(stmt->table_name)) {
        const TableInfo& info = catalog_->get_table(stmt->table_name);
        for (const auto& col_name : stmt->columns) {
            bool found = false;
            for (const auto& col_def : info.columns) {
                if (col_def.name == col_name) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                error("unknown column '" + col_name + "' in table '" +
                      stmt->table_name + "'");
            }
        }
    }

    // Optional WHERE clause
    tok = lexer_.peek_token();
    if (tok.type == TokenType::KW_WHERE) {
        lexer_.next_token();
        stmt->where_clause = parse_expression();
    }

    match(TokenType::SEMICOLON);
    return stmt;
}

// DELETE FROM name [WHERE expr]
std::unique_ptr<Statement> Parser::parse_delete() {
    expect(TokenType::KW_DELETE);
    expect(TokenType::KW_FROM);

    auto stmt = std::make_unique<DeleteStmt>();
    Token name_tok = expect_identifier();
    stmt->table_name = name_tok.value;

    // Semantic check
    if (catalog_ && !catalog_->table_exists(stmt->table_name)) {
        error_at(name_tok.position,
                 "table '" + stmt->table_name + "' does not exist");
    }

    // Optional WHERE clause
    Token tok = lexer_.peek_token();
    if (tok.type == TokenType::KW_WHERE) {
        lexer_.next_token();
        stmt->where_clause = parse_expression();
    }

    match(TokenType::SEMICOLON);
    return stmt;
}

// Expression parsing (WHERE clause)
// Precedence (low to high): OR, AND, comparison, primary
std::unique_ptr<Expr> Parser::parse_expression() {
    auto left = parse_and_expression();

    while (lexer_.peek_token().type == TokenType::KW_OR) {
        lexer_.next_token();
        auto right = parse_and_expression();
        left = std::make_unique<BinaryExpr>(BinOp::OR, std::move(left), std::move(right));
    }

    return left;
}

std::unique_ptr<Expr> Parser::parse_and_expression() {
    auto left = parse_comparison();

    while (lexer_.peek_token().type == TokenType::KW_AND) {
        lexer_.next_token();
        auto right = parse_comparison();
        left = std::make_unique<BinaryExpr>(BinOp::AND, std::move(left), std::move(right));
    }

    return left;
}

std::unique_ptr<Expr> Parser::parse_comparison() {
    auto left = parse_primary();

    Token tok = lexer_.peek_token();
    BinOp op;
    bool is_comparison = true;

    switch (tok.type) {
        case TokenType::OP_EQ:  op = BinOp::EQ;  break;
        case TokenType::OP_NEQ: op = BinOp::NEQ; break;
        case TokenType::OP_LT:  op = BinOp::LT;  break;
        case TokenType::OP_GT:  op = BinOp::GT;  break;
        case TokenType::OP_LTE: op = BinOp::LTE; break;
        case TokenType::OP_GTE: op = BinOp::GTE; break;
        default:
            is_comparison = false;
            break;
    }

    if (is_comparison) {
        lexer_.next_token();
        auto right = parse_primary();
        return std::make_unique<BinaryExpr>(op, std::move(left), std::move(right));
    }

    return left;
}

std::unique_ptr<Expr> Parser::parse_primary() {
    Token tok = lexer_.peek_token();

    if (tok.type == TokenType::INT_LITERAL) {
        lexer_.next_token();
        return std::make_unique<IntLiteralExpr>(std::stoi(tok.value));
    }

    if (tok.type == TokenType::STRING_LITERAL) {
        lexer_.next_token();
        return std::make_unique<StringLiteralExpr>(tok.value);
    }

    if (tok.type == TokenType::IDENTIFIER) {
        lexer_.next_token();
        // Check for table.column qualified reference
        if (lexer_.peek_token().type == TokenType::DOT) {
            lexer_.next_token();  // consume '.'
            Token col_tok = expect_identifier();
            return std::make_unique<ColumnRefExpr>(tok.value, col_tok.value);
        }
        return std::make_unique<ColumnRefExpr>(tok.value);
    }

    if (tok.type == TokenType::LPAREN) {
        lexer_.next_token();
        auto expr = parse_expression();
        expect(TokenType::RPAREN);
        return expr;
    }

    error("expected expression (column name, number, or string)");
}

} // namespace minidb
