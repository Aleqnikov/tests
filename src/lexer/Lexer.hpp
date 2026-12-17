// Из модуля Юферев.
#ifndef VFY_LEXER_HPP
#define VFY_LEXER_HPP

#include "Token.hpp"

#include <stdexcept>
#include <string>
#include <vector>

class LexicalError : public std::runtime_error
{
public:
    LexicalError(const std::string& message, SourceLocation location);

    SourceLocation location;
};

using LexError = LexicalError;

class Lexer
{
public:
    explicit Lexer(const std::string& source);

    std::vector<Token> tokenize();

private:
    bool isAtEnd() const;
    char peek(std::size_t offset = 0) const;
    char advance();
    bool match(char expected);

    void skipWhitespaceAndComments();
    void scanIdentifierOrKeyword();
    void scanInteger();
    void scanOperatorOrSeparator();
    void addToken(TokenType type);
    void throwUnexpectedCharacter() const;

    static bool isLetter(char c);
    static bool isDigit(char c);

    std::string source_;
    std::vector<Token> tokens_;
    std::size_t start_;
    std::size_t current_;
    std::size_t line_;
    std::size_t column_;
    std::size_t startLine_;
    std::size_t startColumn_;
    bool previousWasCarriageReturn_;
};

#endif
