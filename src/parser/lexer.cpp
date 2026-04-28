#include "parser/lexer.h"
#include <algorithm>
#include <unordered_map>

namespace minidb {

// Map of SQL keywords (case-insensitive)
static const std::unordered_map<std::string, TokenType> keywords = {
    {"SELECT", TokenType::KW_SELECT},
    {"INSERT", TokenType::KW_INSERT},
    {"INTO",   TokenType::KW_INTO},
    {"VALUES", TokenType::KW_VALUES},
    {"DELETE", TokenType::KW_DELETE},
    {"FROM",   TokenType::KW_FROM},
    {"WHERE",  TokenType::KW_WHERE},
    {"CREATE", TokenType::KW_CREATE},
    {"DROP",   TokenType::KW_DROP},
    {"TABLE",  TokenType::KW_TABLE},
    {"AND",    TokenType::KW_AND},
    {"OR",     TokenType::KW_OR},
    {"INT",    TokenType::KW_INT},
    {"VARCHAR", TokenType::KW_VARCHAR},
    {"NOT",    TokenType::KW_NOT},
    {"NULL",   TokenType::KW_NULL},
    {"INDEX",    TokenType::KW_INDEX},
    {"ON",       TokenType::KW_ON},
    {"BEGIN",    TokenType::KW_BEGIN},
    {"COMMIT",   TokenType::KW_COMMIT},
    {"ABORT",    TokenType::KW_ABORT},
    {"ROLLBACK", TokenType::KW_ROLLBACK},
    {"JOIN",     TokenType::KW_JOIN},
    {"INNER",    TokenType::KW_INNER},
    {"LEFT",     TokenType::KW_LEFT},
    {"RIGHT",    TokenType::KW_RIGHT},
    {"CROSS",    TokenType::KW_CROSS},
    {"OUTER",    TokenType::KW_OUTER},
};

Lexer::Lexer(const std::string& input)
    : input_(input), pos_(0), has_peeked_(false) {}

void Lexer::skip_whitespace() {
    while (pos_ < static_cast<int>(input_.size()) && std::isspace(input_[pos_])) {
        pos_++;
    }
}

Token Lexer::read_identifier_or_keyword() {
    int start = pos_;
    while (pos_ < static_cast<int>(input_.size()) &&
           (std::isalnum(input_[pos_]) || input_[pos_] == '_')) {
        pos_++;
    }
    std::string word = input_.substr(start, pos_ - start);

    // Check if it is a keyword (case-insensitive)
    std::string upper = word;
    std::transform(upper.begin(), upper.end(), upper.begin(), ::toupper);

    auto it = keywords.find(upper);
    if (it != keywords.end()) {
        return Token(it->second, upper, start);
    }

    return Token(TokenType::IDENTIFIER, word, start);
}

Token Lexer::read_number() {
    int start = pos_;
    // Handle negative numbers
    if (pos_ < static_cast<int>(input_.size()) && input_[pos_] == '-') {
        pos_++;
    }
    while (pos_ < static_cast<int>(input_.size()) && std::isdigit(input_[pos_])) {
        pos_++;
    }
    return Token(TokenType::INT_LITERAL, input_.substr(start, pos_ - start), start);
}

Token Lexer::read_string() {
    int start = pos_;
    char quote = input_[pos_];
    pos_++; // Skip opening quote

    std::string value;
    while (pos_ < static_cast<int>(input_.size()) && input_[pos_] != quote) {
        if (input_[pos_] == '\\' && pos_ + 1 < static_cast<int>(input_.size())) {
            pos_++; // Skip escape character
        }
        value += input_[pos_];
        pos_++;
    }

    if (pos_ >= static_cast<int>(input_.size())) {
        throw std::runtime_error("Unterminated string literal at position " +
                                 std::to_string(start));
    }

    pos_++; // Skip closing quote
    return Token(TokenType::STRING_LITERAL, value, start);
}

Token Lexer::next_token() {
    if (has_peeked_) {
        has_peeked_ = false;
        return peeked_token_;
    }

    skip_whitespace();

    if (pos_ >= static_cast<int>(input_.size())) {
        return Token(TokenType::END_OF_INPUT, "", pos_);
    }

    char c = input_[pos_];

    // Identifiers and keywords
    if (std::isalpha(c) || c == '_') {
        return read_identifier_or_keyword();
    }

    // Numbers (including negative)
    if (std::isdigit(c)) {
        return read_number();
    }

    // String literals
    if (c == '\'' || c == '"') {
        return read_string();
    }

    // Operators and punctuation
    int start = pos_;
    switch (c) {
        case '(':
            pos_++;
            return Token(TokenType::LPAREN, "(", start);
        case ')':
            pos_++;
            return Token(TokenType::RPAREN, ")", start);
        case ',':
            pos_++;
            return Token(TokenType::COMMA, ",", start);
        case ';':
            pos_++;
            return Token(TokenType::SEMICOLON, ";", start);
        case '*':
            pos_++;
            return Token(TokenType::STAR, "*", start);
        case '.':
            pos_++;
            return Token(TokenType::DOT, ".", start);
        case '=':
            pos_++;
            return Token(TokenType::OP_EQ, "=", start);
        case '<':
            pos_++;
            if (pos_ < static_cast<int>(input_.size())) {
                if (input_[pos_] == '=') {
                    pos_++;
                    return Token(TokenType::OP_LTE, "<=", start);
                }
                if (input_[pos_] == '>') {
                    pos_++;
                    return Token(TokenType::OP_NEQ, "<>", start);
                }
            }
            return Token(TokenType::OP_LT, "<", start);
        case '>':
            pos_++;
            if (pos_ < static_cast<int>(input_.size()) && input_[pos_] == '=') {
                pos_++;
                return Token(TokenType::OP_GTE, ">=", start);
            }
            return Token(TokenType::OP_GT, ">", start);
        case '!':
            pos_++;
            if (pos_ < static_cast<int>(input_.size()) && input_[pos_] == '=') {
                pos_++;
                return Token(TokenType::OP_NEQ, "!=", start);
            }
            return Token(TokenType::UNKNOWN, "!", start);
        default:
            pos_++;
            return Token(TokenType::UNKNOWN, std::string(1, c), start);
    }
}

Token Lexer::peek_token() {
    if (!has_peeked_) {
        peeked_token_ = next_token();
        has_peeked_ = true;
    }
    return peeked_token_;
}

std::string token_type_to_string(TokenType type) {
    switch (type) {
        case TokenType::KW_SELECT:     return "SELECT";
        case TokenType::KW_INSERT:     return "INSERT";
        case TokenType::KW_INTO:       return "INTO";
        case TokenType::KW_VALUES:     return "VALUES";
        case TokenType::KW_DELETE:     return "DELETE";
        case TokenType::KW_FROM:       return "FROM";
        case TokenType::KW_WHERE:      return "WHERE";
        case TokenType::KW_CREATE:     return "CREATE";
        case TokenType::KW_DROP:       return "DROP";
        case TokenType::KW_TABLE:      return "TABLE";
        case TokenType::KW_AND:        return "AND";
        case TokenType::KW_OR:         return "OR";
        case TokenType::KW_INT:        return "INT";
        case TokenType::KW_VARCHAR:    return "VARCHAR";
        case TokenType::KW_NOT:        return "NOT";
        case TokenType::KW_NULL:       return "NULL";
        case TokenType::KW_INDEX:      return "INDEX";
        case TokenType::KW_ON:         return "ON";
        case TokenType::KW_BEGIN:      return "BEGIN";
        case TokenType::KW_COMMIT:     return "COMMIT";
        case TokenType::KW_ABORT:      return "ABORT";
        case TokenType::KW_ROLLBACK:   return "ROLLBACK";
        case TokenType::KW_JOIN:       return "JOIN";
        case TokenType::KW_INNER:      return "INNER";
        case TokenType::KW_LEFT:       return "LEFT";
        case TokenType::KW_RIGHT:      return "RIGHT";
        case TokenType::KW_CROSS:      return "CROSS";
        case TokenType::KW_OUTER:      return "OUTER";
        case TokenType::DOT:           return ".";
        case TokenType::IDENTIFIER:    return "IDENTIFIER";
        case TokenType::INT_LITERAL:   return "INT_LITERAL";
        case TokenType::STRING_LITERAL: return "STRING_LITERAL";
        case TokenType::OP_EQ:         return "=";
        case TokenType::OP_NEQ:        return "!=";
        case TokenType::OP_LT:         return "<";
        case TokenType::OP_GT:         return ">";
        case TokenType::OP_LTE:        return "<=";
        case TokenType::OP_GTE:        return ">=";
        case TokenType::LPAREN:        return "(";
        case TokenType::RPAREN:        return ")";
        case TokenType::COMMA:         return ",";
        case TokenType::SEMICOLON:     return ";";
        case TokenType::STAR:          return "*";
        case TokenType::END_OF_INPUT:  return "END_OF_INPUT";
        case TokenType::UNKNOWN:       return "UNKNOWN";
    }
    return "UNKNOWN";
}

} // namespace minidb
