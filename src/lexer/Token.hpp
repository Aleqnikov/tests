// Из модуля Юферев.
#ifndef VFY_TOKEN_HPP
#define VFY_TOKEN_HPP

#include <cstddef>
#include <string>

enum class TokenType
{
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

    TYPE_INT,
    TYPE_RAT,
    TYPE_POLY,

    IDENTIFIER,
    INTEGER_LITERAL,

    BUILTIN_ABS,
    BUILTIN_NUM,
    BUILTIN_DEN,
    BUILTIN_ZERO_POLY,
    BUILTIN_SIZE,
    BUILTIN_COEFF,
    BUILTIN_SET_COEFF,

    OP_PLUS,
    OP_MINUS,
    OP_MULTIPLY,
    OP_DIVIDE,
    OP_INT_DIVIDE,
    OP_MODULO,

    OP_EQUAL,
    OP_NOT_EQUAL,
    OP_LESS,
    OP_LESS_EQUAL,
    OP_GREATER,
    OP_GREATER_EQUAL,

    OP_AND,
    OP_OR,
    OP_NOT,

    ASSIGN,
    ARROW,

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

    END_OF_FILE
};

struct SourceLocation
{
    std::size_t line;
    std::size_t column;
};

struct Token
{
    TokenType type;
    std::string lexeme;
    SourceLocation location;
};

#endif
