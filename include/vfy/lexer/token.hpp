// Из модуля Маришкин.
#pragma once

#include <cstddef>
#include <string>

namespace vfy {

struct SourceLocation {
    std::size_t line{1};
    std::size_t column{1};
};

// SourceSpan uses a half-open range: [begin, end).
// The end position is immediately after the final token of the node.
struct SourceSpan {
    SourceLocation begin{};
    SourceLocation end{};
};

enum class TokenType {
    // Keywords
    KW_FUNCTION,
    KW_REQUIRES,
    KW_ENSURES,
    KW_VAR,
    KW_RETURN,
    KW_IF,
    KW_ELSE,
    KW_WHILE,
    KW_INVARIANT,
    KW_ASSERT,
    KW_ASSUME,
    KW_FORALL,
    KW_TRUE,
    KW_FALSE,
    KW_RESULT,

    // Types
    TYPE_INT,
    TYPE_RAT,
    TYPE_POLY,

    // Identifiers and literals
    IDENTIFIER,
    INTEGER_LITERAL,

    // Built-in functions
    BUILTIN_ABS,
    BUILTIN_NUM,
    BUILTIN_DEN,
    BUILTIN_ZERO_POLY,
    BUILTIN_SIZE,
    BUILTIN_COEFF,
    BUILTIN_SET_COEFF,

    // Arithmetic operators
    OP_PLUS,
    OP_MINUS,
    OP_MULTIPLY,
    OP_DIVIDE,
    OP_INT_DIVIDE,
    OP_MODULO,

    // Comparison operators
    OP_EQUAL,
    OP_NOT_EQUAL,
    OP_LESS,
    OP_LESS_EQUAL,
    OP_GREATER,
    OP_GREATER_EQUAL,

    // Logical operators
    OP_AND,
    OP_OR,
    OP_NOT,

    // Assignment and shared arrow
    ASSIGN,
    ARROW,

    // Separators
    LEFT_PAREN,
    RIGHT_PAREN,
    LEFT_BRACE,
    RIGHT_BRACE,
    LEFT_BRACKET,
    RIGHT_BRACKET,
    COMMA,
    COLON,
    SEMICOLON,
    DOT,

    // End of input
    END_OF_FILE
};

struct Token {
    TokenType type{TokenType::END_OF_FILE};
    std::string lexeme;
    SourceLocation location{};
};

const char* tokenTypeName(TokenType type) noexcept;

} // namespace vfy
