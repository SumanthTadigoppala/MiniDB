#pragma once

#include <string>
#include <vector>
#include <stdexcept>
#include <cctype>

namespace minidb {

// Token types for the SQL lexer
enum class TokenType {
    // Keywords
    KW_SELECT,
    KW_INSERT,
    KW_INTO,
    KW_VALUES,
    KW_DELETE,
    KW_FROM,
    KW_WHERE,
    KW_CREATE,
    KW_DROP,
    KW_TABLE,
    KW_AND,
    KW_OR,
    KW_INT,
    KW_VARCHAR,
    KW_NOT,
    KW_NULL,
    KW_INDEX,
    KW_ON,
    KW_BEGIN,
    KW_COMMIT,
    KW_ABORT,
    KW_ROLLBACK,
    KW_JOIN,
    KW_INNER,
    KW_LEFT,
    KW_RIGHT,
    KW_CROSS,
    KW_OUTER,

    // Literals
    IDENTIFIER,
    INT_LITERAL,
    STRING_LITERAL,

    // Operators
    OP_EQ,       // =
    OP_NEQ,      // != or <>
    OP_LT,       // <
    OP_GT,       // >
    OP_LTE,      // <=
    OP_GTE,      // >=

    // Punctuation
    LPAREN,      // (
    RPAREN,      // )
    COMMA,       // ,
    SEMICOLON,   // ;
    STAR,        // *
    DOT,         // .

    // End of input
    END_OF_INPUT,

    // Error
    UNKNOWN
};

struct Token {
    TokenType type;
    std::string value;
    int position;  // Position in the input string for error reporting

    Token() : type(TokenType::UNKNOWN), position(0) {}
    Token(TokenType t, const std::string& v, int pos)
        : type(t), value(v), position(pos) {}
};

class Lexer {
public:
    explicit Lexer(const std::string& input);

    // Get the next token from the input
    Token next_token();

    // Peek at the next token without consuming it
    Token peek_token();

    // Get current position for error reporting
    int get_position() const { return pos_; }

    // Get the original input
    const std::string& get_input() const { return input_; }

private:
    void skip_whitespace();
    Token read_identifier_or_keyword();
    Token read_number();
    Token read_string();

    std::string input_;
    int pos_;
    bool has_peeked_;
    Token peeked_token_;
};

// Helper: convert TokenType to string for error messages
std::string token_type_to_string(TokenType type);

} // namespace minidb
