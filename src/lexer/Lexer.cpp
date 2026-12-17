// Из модуля Юферев.
#include "Lexer.hpp"

#include <sstream>
#include <unordered_map>

namespace
{
const std::unordered_map<std::string, TokenType>& reservedWords()
{
    static const std::unordered_map<std::string, TokenType> words = {
        {"function", TokenType::KW_FUNCTION},
        {"requires", TokenType::KW_REQUIRES},
        {"ensures", TokenType::KW_ENSURES},
        {"var", TokenType::KW_VAR},
        {"return", TokenType::KW_RETURN},
        {"if", TokenType::KW_IF},
        {"else", TokenType::KW_ELSE},
        {"while", TokenType::KW_WHILE},
        {"invariant", TokenType::KW_INVARIANT},
        {"assert", TokenType::KW_ASSERT},
        {"assume", TokenType::KW_ASSUME},
        {"forall", TokenType::KW_FORALL},
        {"true", TokenType::KW_TRUE},
        {"false", TokenType::KW_FALSE},
        {"result", TokenType::KW_RESULT},
        {"int", TokenType::TYPE_INT},
        {"rat", TokenType::TYPE_RAT},
        {"poly", TokenType::TYPE_POLY},
        {"abs", TokenType::BUILTIN_ABS},
        {"num", TokenType::BUILTIN_NUM},
        {"den", TokenType::BUILTIN_DEN},
        {"zero_poly", TokenType::BUILTIN_ZERO_POLY},
        {"size", TokenType::BUILTIN_SIZE},
        {"coeff", TokenType::BUILTIN_COEFF},
        {"set_coeff", TokenType::BUILTIN_SET_COEFF},
        {"div", TokenType::OP_INT_DIVIDE}
    };
    return words;
}

std::string lexicalErrorMessage(const std::string& message, SourceLocation location)
{
    std::ostringstream stream;
    stream << "Lexical error at line " << location.line
           << ", column " << location.column << ": " << message;
    return stream.str();
}
}

LexicalError::LexicalError(const std::string& message, SourceLocation errorLocation)
    : std::runtime_error(lexicalErrorMessage(message, errorLocation)),
      location(errorLocation)
{
}

Lexer::Lexer(const std::string& source)
    : source_(source),
      start_(0),
      current_(0),
      line_(1),
      column_(1),
      startLine_(1),
      startColumn_(1),
      previousWasCarriageReturn_(false)
{
}

std::vector<Token> Lexer::tokenize()
{
    tokens_.clear();
    current_ = 0;
    line_ = 1;
    column_ = 1;
    previousWasCarriageReturn_ = false;

    while (true)
    {
        skipWhitespaceAndComments();
        if (isAtEnd())
        {
            tokens_.push_back(Token{
                TokenType::END_OF_FILE,
                "",
                SourceLocation{line_, column_}
            });
            return tokens_;
        }

        start_ = current_;
        startLine_ = line_;
        startColumn_ = column_;

        const char currentCharacter = peek();
        if (isLetter(currentCharacter))
        {
            scanIdentifierOrKeyword();
        }
        else if (isDigit(currentCharacter))
        {
            scanInteger();
        }
        else
        {
            scanOperatorOrSeparator();
        }
    }
}

bool Lexer::isAtEnd() const
{
    return current_ >= source_.size();
}

char Lexer::peek(std::size_t offset) const
{
    const std::size_t position = current_ + offset;
    return position < source_.size() ? source_[position] : '\0';
}

char Lexer::advance()
{
    const char character = source_[current_++];

    if (character == '\r')
    {
        ++line_;
        column_ = 1;
        previousWasCarriageReturn_ = true;
    }
    else if (character == '\n')
    {
        if (!previousWasCarriageReturn_)
        {
            ++line_;
            column_ = 1;
        }
        previousWasCarriageReturn_ = false;
    }
    else
    {
        ++column_;
        previousWasCarriageReturn_ = false;
    }

    return character;
}

bool Lexer::match(char expected)
{
    if (isAtEnd() || peek() != expected)
    {
        return false;
    }

    advance();
    return true;
}

void Lexer::skipWhitespaceAndComments()
{
    bool skippedSomething;
    do
    {
        skippedSomething = false;

        while (!isAtEnd() &&
               (peek() == ' ' || peek() == '\t' || peek() == '\r' || peek() == '\n'))
        {
            advance();
            skippedSomething = true;
        }

        if (peek() == '/' && peek(1) == '/')
        {
            while (!isAtEnd() && peek() != '\r' && peek() != '\n')
            {
                advance();
            }
            skippedSomething = true;
        }
    } while (skippedSomething);
}

void Lexer::scanIdentifierOrKeyword()
{
    while (isLetter(peek()) || isDigit(peek()))
    {
        advance();
    }

    const std::string lexeme = source_.substr(start_, current_ - start_);
    const std::unordered_map<std::string, TokenType>& words = reservedWords();
    const std::unordered_map<std::string, TokenType>::const_iterator found = words.find(lexeme);
    const TokenType type = found == words.end() ? TokenType::IDENTIFIER : found->second;
    addToken(type);
}

void Lexer::scanInteger()
{
    while (isDigit(peek()))
    {
        advance();
    }

    addToken(TokenType::INTEGER_LITERAL);
}

void Lexer::scanOperatorOrSeparator()
{
    const char character = advance();
    switch (character)
    {
    case '+': addToken(TokenType::OP_PLUS); return;
    case '-':
        addToken(match('>') ? TokenType::ARROW : TokenType::OP_MINUS);
        return;
    case '*': addToken(TokenType::OP_MULTIPLY); return;
    case '/': addToken(TokenType::OP_DIVIDE); return;
    case '%': addToken(TokenType::OP_MODULO); return;
    case '=': addToken(TokenType::OP_EQUAL); return;
    case '!':
        addToken(match('=') ? TokenType::OP_NOT_EQUAL : TokenType::OP_NOT);
        return;
    case '<':
        addToken(match('=') ? TokenType::OP_LESS_EQUAL : TokenType::OP_LESS);
        return;
    case '>':
        addToken(match('=') ? TokenType::OP_GREATER_EQUAL : TokenType::OP_GREATER);
        return;
    case '&':
        if (match('&'))
        {
            addToken(TokenType::OP_AND);
            return;
        }
        throw LexicalError("single '&' is not supported; use '&&'", SourceLocation{startLine_, startColumn_});
    case '|':
        if (match('|'))
        {
            addToken(TokenType::OP_OR);
            return;
        }
        throw LexicalError("single '|' is not supported; use '||'", SourceLocation{startLine_, startColumn_});
    case ':':
        addToken(match('=') ? TokenType::ASSIGN : TokenType::COLON);
        return;
    case '(': addToken(TokenType::LEFT_PAREN); return;
    case ')': addToken(TokenType::RIGHT_PAREN); return;
    case '{': addToken(TokenType::LEFT_BRACE); return;
    case '}': addToken(TokenType::RIGHT_BRACE); return;
    case '[': addToken(TokenType::LEFT_BRACKET); return;
    case ']': addToken(TokenType::RIGHT_BRACKET); return;
    case ',': addToken(TokenType::COMMA); return;
    case ';': addToken(TokenType::SEMICOLON); return;
    case '.': addToken(TokenType::DOT); return;
    default:
        throwUnexpectedCharacter();
    }
}

void Lexer::addToken(TokenType type)
{
    tokens_.push_back(Token{
        type,
        source_.substr(start_, current_ - start_),
        SourceLocation{startLine_, startColumn_}
    });
}

void Lexer::throwUnexpectedCharacter() const
{
    const unsigned char character = static_cast<unsigned char>(source_[start_]);
    std::ostringstream description;
    if (character >= 32 && character <= 126)
    {
        description << "'" << static_cast<char>(character) << "'";
    }
    else
    {
        description << "byte value " << static_cast<unsigned int>(character);
    }
    throw LexicalError(
        "unexpected character " + description.str(),
        SourceLocation{startLine_, startColumn_});
}

bool Lexer::isLetter(char character)
{
    return (character >= 'A' && character <= 'Z') ||
           (character >= 'a' && character <= 'z') ||
           character == '_';
}

bool Lexer::isDigit(char character)
{
    return character >= '0' && character <= '9';
}
