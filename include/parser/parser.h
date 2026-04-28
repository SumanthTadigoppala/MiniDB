#pragma once

#include "parser/lexer.h"
#include "parser/ast.h"
#include "catalog/catalog_manager.h"
#include <memory>
#include <string>

namespace minidb {

class Parser {
public:
    // Parser takes a Lexer and an optional CatalogManager for semantic checks
    Parser(Lexer& lexer, CatalogManager* catalog = nullptr);

    // Parse one SQL statement
    std::unique_ptr<Statement> parse();

private:
    // Statement parsers
    std::unique_ptr<Statement> parse_create_table();
    std::unique_ptr<Statement> parse_create_index();
    std::unique_ptr<Statement> parse_drop_table();
    std::unique_ptr<Statement> parse_insert();
    std::unique_ptr<Statement> parse_select();
    std::unique_ptr<Statement> parse_delete();

    // Expression parsers (for WHERE clauses)
    std::unique_ptr<Expr> parse_expression();      // OR level
    std::unique_ptr<Expr> parse_and_expression();   // AND level
    std::unique_ptr<Expr> parse_comparison();       // comparison operators
    std::unique_ptr<Expr> parse_primary();          // atoms: column, literal, (expr)

    // Token helpers
    Token expect(TokenType type);
    Token expect_identifier();
    bool match(TokenType type);

    // Error helper
    [[noreturn]] void error(const std::string& message);
    [[noreturn]] void error_at(int position, const std::string& message);

    Lexer& lexer_;
    CatalogManager* catalog_;
};

} // namespace minidb
