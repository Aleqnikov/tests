// Из модуля Юферев.
#include "Lexer.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{
typedef std::pair<TokenType, std::string> ExpectedToken;

void fail(const std::string& message)
{
    throw std::runtime_error(message);
}

void expectTokens(const std::string& source, const std::vector<ExpectedToken>& expected)
{
    const std::vector<Token> actual = Lexer(source).tokenize();
    if (actual.size() != expected.size() + 1)
    {
        fail("unexpected token count");
    }

    for (std::size_t i = 0; i < expected.size(); ++i)
    {
        if (actual[i].type != expected[i].first || actual[i].lexeme != expected[i].second)
        {
            fail("unexpected token at index " + std::to_string(i));
        }
    }

    const Token& eof = actual.back();
    if (eof.type != TokenType::END_OF_FILE || !eof.lexeme.empty())
    {
        fail("missing END_OF_FILE token");
    }
}

void expectLocation(const Token& token, std::size_t line, std::size_t column)
{
    if (token.location.line != line || token.location.column != column)
    {
        fail("unexpected source location");
    }
}

void testReservedWordsAndNames()
{
    expectTokens(
        "function requires ensures var return if else while invariant assert assume forall "
        "true false result int rat poly abs num den zero_poly size coeff set_coeff div "
        "while1 while_loop divisor result_num While WHILE",
        {
            {TokenType::KW_FUNCTION, "function"},
            {TokenType::KW_REQUIRES, "requires"},
            {TokenType::KW_ENSURES, "ensures"},
            {TokenType::KW_VAR, "var"},
            {TokenType::KW_RETURN, "return"},
            {TokenType::KW_IF, "if"},
            {TokenType::KW_ELSE, "else"},
            {TokenType::KW_WHILE, "while"},
            {TokenType::KW_INVARIANT, "invariant"},
            {TokenType::KW_ASSERT, "assert"},
            {TokenType::KW_ASSUME, "assume"},
            {TokenType::KW_FORALL, "forall"},
            {TokenType::KW_TRUE, "true"},
            {TokenType::KW_FALSE, "false"},
            {TokenType::KW_RESULT, "result"},
            {TokenType::TYPE_INT, "int"},
            {TokenType::TYPE_RAT, "rat"},
            {TokenType::TYPE_POLY, "poly"},
            {TokenType::BUILTIN_ABS, "abs"},
            {TokenType::BUILTIN_NUM, "num"},
            {TokenType::BUILTIN_DEN, "den"},
            {TokenType::BUILTIN_ZERO_POLY, "zero_poly"},
            {TokenType::BUILTIN_SIZE, "size"},
            {TokenType::BUILTIN_COEFF, "coeff"},
            {TokenType::BUILTIN_SET_COEFF, "set_coeff"},
            {TokenType::OP_INT_DIVIDE, "div"},
            {TokenType::IDENTIFIER, "while1"},
            {TokenType::IDENTIFIER, "while_loop"},
            {TokenType::IDENTIFIER, "divisor"},
            {TokenType::IDENTIFIER, "result_num"},
            {TokenType::IDENTIFIER, "While"},
            {TokenType::IDENTIFIER, "WHILE"}
        });

    expectTokens("alpha_2 _x Z9", {
        {TokenType::IDENTIFIER, "alpha_2"},
        {TokenType::IDENTIFIER, "_x"},
        {TokenType::IDENTIFIER, "Z9"}
    });
}

void testIntegerLiteralsAndOperatorLongestMatch()
{
    const std::string largeInteger(1000, '9');
    expectTokens(
        "0 1234567890123456789012345678901234567890 -15 1.25 == >= > <= < != ! := : -> -",
        {
            {TokenType::INTEGER_LITERAL, "0"},
            {TokenType::INTEGER_LITERAL, "1234567890123456789012345678901234567890"},
            {TokenType::OP_MINUS, "-"},
            {TokenType::INTEGER_LITERAL, "15"},
            {TokenType::INTEGER_LITERAL, "1"},
            {TokenType::DOT, "."},
            {TokenType::INTEGER_LITERAL, "25"},
            {TokenType::OP_EQUAL, "="},
            {TokenType::OP_EQUAL, "="},
            {TokenType::OP_GREATER_EQUAL, ">="},
            {TokenType::OP_GREATER, ">"},
            {TokenType::OP_LESS_EQUAL, "<="},
            {TokenType::OP_LESS, "<"},
            {TokenType::OP_NOT_EQUAL, "!="},
            {TokenType::OP_NOT, "!"},
            {TokenType::ASSIGN, ":="},
            {TokenType::COLON, ":"},
            {TokenType::ARROW, "->"},
            {TokenType::OP_MINUS, "-"}
        });
    expectTokens(largeInteger, {{TokenType::INTEGER_LITERAL, largeInteger}});

    expectTokens("+ - * / div %", {
        {TokenType::OP_PLUS, "+"},
        {TokenType::OP_MINUS, "-"},
        {TokenType::OP_MULTIPLY, "*"},
        {TokenType::OP_DIVIDE, "/"},
        {TokenType::OP_INT_DIVIDE, "div"},
        {TokenType::OP_MODULO, "%"}
    });
    expectTokens("&& ||", {
        {TokenType::OP_AND, "&&"},
        {TokenType::OP_OR, "||"}
    });
}

void testSeparatorsAndComments()
{
    expectTokens("(){}[],:;.", {
        {TokenType::LEFT_PAREN, "("},
        {TokenType::RIGHT_PAREN, ")"},
        {TokenType::LEFT_BRACE, "{"},
        {TokenType::RIGHT_BRACE, "}"},
        {TokenType::LEFT_BRACKET, "["},
        {TokenType::RIGHT_BRACKET, "]"},
        {TokenType::COMMA, ","},
        {TokenType::COLON, ":"},
        {TokenType::SEMICOLON, ";"},
        {TokenType::DOT, "."}
    });

    const std::vector<Token> tokens = Lexer(" \t// ignored\r\nvar x: rat := 42;\n// tail").tokenize();
    if (tokens.size() != 8)
    {
        fail("unexpected token count after comments");
    }
    expectLocation(tokens[0], 2, 1);
    expectLocation(tokens[1], 2, 5);
    expectLocation(tokens[6], 2, 17);
    expectLocation(tokens[7], 3, 8);

    const std::vector<Token> lineEndings = Lexer("var\r\nx\n").tokenize();
    if (lineEndings.size() != 3)
    {
        fail("unexpected token count after line endings");
    }
    expectLocation(lineEndings[0], 1, 1);
    expectLocation(lineEndings[1], 2, 1);
    expectLocation(lineEndings[2], 3, 1);
}

void testEmptyInputAndErrors()
{
    const std::vector<Token> empty = Lexer("").tokenize();
    if (empty.size() != 1 || empty[0].type != TokenType::END_OF_FILE ||
        !empty[0].lexeme.empty())
    {
        fail("empty input must produce only END_OF_FILE");
    }
    expectLocation(empty[0], 1, 1);

    const std::string badInputs[] = {"@", "x & y", "x | y", "\"text\"", "\n  @"};
    const std::size_t expectedLines[] = {1, 1, 1, 1, 2};
    const std::size_t expectedColumns[] = {1, 3, 3, 1, 3};
    for (std::size_t i = 0; i < sizeof(badInputs) / sizeof(badInputs[0]); ++i)
    {
        try
        {
            Lexer(badInputs[i]).tokenize();
        }
        catch (const LexicalError& error)
        {
            if (error.location.line != expectedLines[i] ||
                error.location.column != expectedColumns[i] ||
                std::string(error.what()).find("Lexical error at line") == std::string::npos)
            {
                fail("lexical error must include its message and exact location");
            }
            continue;
        }
        fail("invalid input did not produce LexicalError");
    }

    expectTokens("/*", {
        {TokenType::OP_DIVIDE, "/"},
        {TokenType::OP_MULTIPLY, "*"}
    });
}

void testSpecificationExamples()
{
    expectTokens(
        "function quotient(a: int, b: int) -> int requires a >= 0 && b > 0; "
        "ensures b * result <= a;",
        {
            {TokenType::KW_FUNCTION, "function"},
            {TokenType::IDENTIFIER, "quotient"},
            {TokenType::LEFT_PAREN, "("},
            {TokenType::IDENTIFIER, "a"},
            {TokenType::COLON, ":"},
            {TokenType::TYPE_INT, "int"},
            {TokenType::COMMA, ","},
            {TokenType::IDENTIFIER, "b"},
            {TokenType::COLON, ":"},
            {TokenType::TYPE_INT, "int"},
            {TokenType::RIGHT_PAREN, ")"},
            {TokenType::ARROW, "->"},
            {TokenType::TYPE_INT, "int"},
            {TokenType::KW_REQUIRES, "requires"},
            {TokenType::IDENTIFIER, "a"},
            {TokenType::OP_GREATER_EQUAL, ">="},
            {TokenType::INTEGER_LITERAL, "0"},
            {TokenType::OP_AND, "&&"},
            {TokenType::IDENTIFIER, "b"},
            {TokenType::OP_GREATER, ">"},
            {TokenType::INTEGER_LITERAL, "0"},
            {TokenType::SEMICOLON, ";"},
            {TokenType::KW_ENSURES, "ensures"},
            {TokenType::IDENTIFIER, "b"},
            {TokenType::OP_MULTIPLY, "*"},
            {TokenType::KW_RESULT, "result"},
            {TokenType::OP_LESS_EQUAL, "<="},
            {TokenType::IDENTIFIER, "a"},
            {TokenType::SEMICOLON, ";"}
        });

    expectTokens("forall (d: int). d > 0 -> d + 1 > 0", {
        {TokenType::KW_FORALL, "forall"},
        {TokenType::LEFT_PAREN, "("},
        {TokenType::IDENTIFIER, "d"},
        {TokenType::COLON, ":"},
        {TokenType::TYPE_INT, "int"},
        {TokenType::RIGHT_PAREN, ")"},
        {TokenType::DOT, "."},
        {TokenType::IDENTIFIER, "d"},
        {TokenType::OP_GREATER, ">"},
        {TokenType::INTEGER_LITERAL, "0"},
        {TokenType::ARROW, "->"},
        {TokenType::IDENTIFIER, "d"},
        {TokenType::OP_PLUS, "+"},
        {TokenType::INTEGER_LITERAL, "1"},
        {TokenType::OP_GREATER, ">"},
        {TokenType::INTEGER_LITERAL, "0"}
    });

    expectTokens(
        "var p: poly[8] := zero_poly(8); var out: poly[8] := "
        "set_coeff(p, 2, rat(5, 3));",
        {
            {TokenType::KW_VAR, "var"},
            {TokenType::IDENTIFIER, "p"},
            {TokenType::COLON, ":"},
            {TokenType::TYPE_POLY, "poly"},
            {TokenType::LEFT_BRACKET, "["},
            {TokenType::INTEGER_LITERAL, "8"},
            {TokenType::RIGHT_BRACKET, "]"},
            {TokenType::ASSIGN, ":="},
            {TokenType::BUILTIN_ZERO_POLY, "zero_poly"},
            {TokenType::LEFT_PAREN, "("},
            {TokenType::INTEGER_LITERAL, "8"},
            {TokenType::RIGHT_PAREN, ")"},
            {TokenType::SEMICOLON, ";"},
            {TokenType::KW_VAR, "var"},
            {TokenType::IDENTIFIER, "out"},
            {TokenType::COLON, ":"},
            {TokenType::TYPE_POLY, "poly"},
            {TokenType::LEFT_BRACKET, "["},
            {TokenType::INTEGER_LITERAL, "8"},
            {TokenType::RIGHT_BRACKET, "]"},
            {TokenType::ASSIGN, ":="},
            {TokenType::BUILTIN_SET_COEFF, "set_coeff"},
            {TokenType::LEFT_PAREN, "("},
            {TokenType::IDENTIFIER, "p"},
            {TokenType::COMMA, ","},
            {TokenType::INTEGER_LITERAL, "2"},
            {TokenType::COMMA, ","},
            {TokenType::TYPE_RAT, "rat"},
            {TokenType::LEFT_PAREN, "("},
            {TokenType::INTEGER_LITERAL, "5"},
            {TokenType::COMMA, ","},
            {TokenType::INTEGER_LITERAL, "3"},
            {TokenType::RIGHT_PAREN, ")"},
            {TokenType::RIGHT_PAREN, ")"},
            {TokenType::SEMICOLON, ";"}
        });

    expectTokens("// initial comment\nvar x: int := 5;", {
        {TokenType::KW_VAR, "var"},
        {TokenType::IDENTIFIER, "x"},
        {TokenType::COLON, ":"},
        {TokenType::TYPE_INT, "int"},
        {TokenType::ASSIGN, ":="},
        {TokenType::INTEGER_LITERAL, "5"},
        {TokenType::SEMICOLON, ";"}
    });
}

}

int main()
{
    try
    {
        testReservedWordsAndNames();
        testIntegerLiteralsAndOperatorLongestMatch();
        testSeparatorsAndComments();
        testEmptyInputAndErrors();
        testSpecificationExamples();
    }
    catch (const std::exception& error)
    {
        std::cerr << "Lexer tests failed: " << error.what() << '\n';
        return 1;
    }

    std::cout << "All Lexer tests passed.\n";
    return 0;
}
