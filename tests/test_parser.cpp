// Из модуля Маришкин.
#include "vfy/parser/parser.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

using vfy::Token;
using vfy::TokenType;
using vfy::parser::Parser;

namespace {

Token t(TokenType type, const std::string& lexeme, std::size_t line = 1,
        std::size_t column = 1) {
    return Token{type, lexeme, vfy::SourceLocation{line, column}};
}

std::vector<Token> incrementTokens() {
    return {
        t(TokenType::KW_FUNCTION, "function"), t(TokenType::IDENTIFIER, "increment"),
        t(TokenType::LEFT_PAREN, "("), t(TokenType::IDENTIFIER, "x"),
        t(TokenType::COLON, ":"), t(TokenType::TYPE_INT, "int"),
        t(TokenType::RIGHT_PAREN, ")"), t(TokenType::ARROW, "->"),
        t(TokenType::TYPE_INT, "int"), t(TokenType::KW_REQUIRES, "requires"),
        t(TokenType::IDENTIFIER, "x"), t(TokenType::OP_GREATER_EQUAL, ">="),
        t(TokenType::INTEGER_LITERAL, "0"), t(TokenType::SEMICOLON, ";"),
        t(TokenType::KW_ENSURES, "ensures"), t(TokenType::KW_RESULT, "result"),
        t(TokenType::OP_GREATER, ">"), t(TokenType::IDENTIFIER, "x"),
        t(TokenType::SEMICOLON, ";"), t(TokenType::LEFT_BRACE, "{"),
        t(TokenType::KW_VAR, "var"), t(TokenType::IDENTIFIER, "y"),
        t(TokenType::COLON, ":"), t(TokenType::TYPE_INT, "int"),
        t(TokenType::ASSIGN, ":="), t(TokenType::IDENTIFIER, "x"),
        t(TokenType::OP_PLUS, "+"), t(TokenType::INTEGER_LITERAL, "1"),
        t(TokenType::SEMICOLON, ";"), t(TokenType::KW_RETURN, "return"),
        t(TokenType::IDENTIFIER, "y"), t(TokenType::SEMICOLON, ";"),
        t(TokenType::RIGHT_BRACE, "}"), t(TokenType::END_OF_FILE, "")
    };
}

void testMinimalFunction() {
    const auto tokens = incrementTokens();
    Parser parser(tokens);
    auto result = parser.parse();
    assert(result.ok());
    assert(result.program->name == "increment");
    assert(result.program->parameters.size() == 1);
    assert(result.program->local_variables.size() == 1);
    assert(result.program->return_statement.value != nullptr);

    const auto& initializer = result.program->local_variables.front().initializer;
    assert(std::holds_alternative<vfy::ast::BinaryExpression>(initializer->node));
    const auto& binary = std::get<vfy::ast::BinaryExpression>(initializer->node);
    assert(binary.op == vfy::ast::BinaryOperator::Add);
}

void testFormulaAndArithmeticPrecedence() {
    std::vector<Token> tokens = {
        t(TokenType::KW_FUNCTION, "function"), t(TokenType::IDENTIFIER, "calc"),
        t(TokenType::LEFT_PAREN, "("), t(TokenType::IDENTIFIER, "a"),
        t(TokenType::COLON, ":"), t(TokenType::TYPE_INT, "int"),
        t(TokenType::COMMA, ","), t(TokenType::IDENTIFIER, "b"),
        t(TokenType::COLON, ":"), t(TokenType::TYPE_INT, "int"),
        t(TokenType::COMMA, ","), t(TokenType::IDENTIFIER, "c"),
        t(TokenType::COLON, ":"), t(TokenType::TYPE_INT, "int"),
        t(TokenType::RIGHT_PAREN, ")"), t(TokenType::ARROW, "->"),
        t(TokenType::TYPE_INT, "int"), t(TokenType::KW_REQUIRES, "requires"),
        t(TokenType::IDENTIFIER, "a"), t(TokenType::OP_GREATER, ">"),
        t(TokenType::INTEGER_LITERAL, "0"), t(TokenType::OP_AND, "&&"),
        t(TokenType::IDENTIFIER, "b"), t(TokenType::OP_GREATER, ">"),
        t(TokenType::INTEGER_LITERAL, "0"), t(TokenType::OP_OR, "||"),
        t(TokenType::IDENTIFIER, "c"), t(TokenType::OP_GREATER, ">"),
        t(TokenType::INTEGER_LITERAL, "0"), t(TokenType::ARROW, "->"),
        t(TokenType::KW_TRUE, "true"), t(TokenType::SEMICOLON, ";"),
        t(TokenType::KW_ENSURES, "ensures"), t(TokenType::KW_FORALL, "forall"),
        t(TokenType::LEFT_PAREN, "("), t(TokenType::IDENTIFIER, "d"),
        t(TokenType::COLON, ":"), t(TokenType::TYPE_INT, "int"),
        t(TokenType::RIGHT_PAREN, ")"), t(TokenType::DOT, "."),
        t(TokenType::LEFT_PAREN, "("), t(TokenType::IDENTIFIER, "d"),
        t(TokenType::OP_GREATER, ">"), t(TokenType::INTEGER_LITERAL, "0"),
        t(TokenType::ARROW, "->"), t(TokenType::IDENTIFIER, "d"),
        t(TokenType::OP_PLUS, "+"), t(TokenType::INTEGER_LITERAL, "1"),
        t(TokenType::OP_GREATER, ">"), t(TokenType::INTEGER_LITERAL, "0"),
        t(TokenType::RIGHT_PAREN, ")"), t(TokenType::SEMICOLON, ";"),
        t(TokenType::LEFT_BRACE, "{"),
        t(TokenType::IDENTIFIER, "a"), t(TokenType::ASSIGN, ":="),
        t(TokenType::OP_MINUS, "-"), t(TokenType::IDENTIFIER, "a"),
        t(TokenType::OP_PLUS, "+"), t(TokenType::IDENTIFIER, "b"),
        t(TokenType::OP_MULTIPLY, "*"), t(TokenType::IDENTIFIER, "c"),
        t(TokenType::SEMICOLON, ";"), t(TokenType::KW_RETURN, "return"),
        t(TokenType::IDENTIFIER, "a"), t(TokenType::SEMICOLON, ";"),
        t(TokenType::RIGHT_BRACE, "}"), t(TokenType::END_OF_FILE, "")
    };

    Parser parser(tokens);
    auto result = parser.parse();
    assert(result.ok());

    const auto& requiresNode = result.program->requires_formula.node;
    assert(std::holds_alternative<vfy::ast::ImpliesFormula>(requiresNode));
    const auto& implication = std::get<vfy::ast::ImpliesFormula>(requiresNode);
    assert(std::holds_alternative<vfy::ast::OrFormula>(implication.left->node));
    assert(std::holds_alternative<vfy::ast::ForAllFormula>(result.program->ensures.node));

    const auto& assignment = std::get<vfy::ast::Assignment>(result.program->statements[0]->node);
    const auto& addition = std::get<vfy::ast::BinaryExpression>(assignment.value->node);
    assert(addition.op == vfy::ast::BinaryOperator::Add);
    assert(std::holds_alternative<vfy::ast::UnaryExpression>(addition.left->node));
    const auto& multiplication = std::get<vfy::ast::BinaryExpression>(addition.right->node);
    assert(multiplication.op == vfy::ast::BinaryOperator::Multiply);
}

void testWhileAndNestedBlocks() {
    std::vector<Token> tokens = {
        t(TokenType::KW_FUNCTION, "function"), t(TokenType::IDENTIFIER, "count_down"),
        t(TokenType::LEFT_PAREN, "("), t(TokenType::IDENTIFIER, "x"),
        t(TokenType::COLON, ":"), t(TokenType::TYPE_INT, "int"),
        t(TokenType::RIGHT_PAREN, ")"), t(TokenType::ARROW, "->"),
        t(TokenType::TYPE_INT, "int"), t(TokenType::KW_REQUIRES, "requires"),
        t(TokenType::IDENTIFIER, "x"), t(TokenType::OP_GREATER_EQUAL, ">="),
        t(TokenType::INTEGER_LITERAL, "0"), t(TokenType::SEMICOLON, ";"),
        t(TokenType::KW_ENSURES, "ensures"), t(TokenType::KW_RESULT, "result"),
        t(TokenType::OP_EQUAL, "="), t(TokenType::INTEGER_LITERAL, "0"),
        t(TokenType::SEMICOLON, ";"), t(TokenType::LEFT_BRACE, "{"),
        t(TokenType::KW_VAR, "var"), t(TokenType::IDENTIFIER, "y"),
        t(TokenType::COLON, ":"), t(TokenType::TYPE_INT, "int"),
        t(TokenType::ASSIGN, ":="), t(TokenType::IDENTIFIER, "x"),
        t(TokenType::SEMICOLON, ";"), t(TokenType::KW_WHILE, "while"),
        t(TokenType::LEFT_PAREN, "("), t(TokenType::IDENTIFIER, "y"),
        t(TokenType::OP_GREATER, ">"), t(TokenType::INTEGER_LITERAL, "0"),
        t(TokenType::RIGHT_PAREN, ")"), t(TokenType::KW_INVARIANT, "invariant"),
        t(TokenType::IDENTIFIER, "y"), t(TokenType::OP_GREATER_EQUAL, ">="),
        t(TokenType::INTEGER_LITERAL, "0"), t(TokenType::SEMICOLON, ";"),
        t(TokenType::LEFT_BRACE, "{"), t(TokenType::IDENTIFIER, "y"),
        t(TokenType::ASSIGN, ":="), t(TokenType::IDENTIFIER, "y"),
        t(TokenType::OP_MINUS, "-"), t(TokenType::INTEGER_LITERAL, "1"),
        t(TokenType::SEMICOLON, ";"), t(TokenType::RIGHT_BRACE, "}"),
        t(TokenType::KW_RETURN, "return"), t(TokenType::IDENTIFIER, "y"),
        t(TokenType::SEMICOLON, ";"), t(TokenType::RIGHT_BRACE, "}"),
        t(TokenType::END_OF_FILE, "")
    };
    Parser parser(tokens);
    auto result = parser.parse();
    assert(result.ok());
    assert(result.program->statements.size() == 1);
    const auto& loop = std::get<vfy::ast::WhileStatement>(result.program->statements[0]->node);
    assert(loop.body.statements.size() == 1);
    assert(std::holds_alternative<vfy::ast::Assignment>(loop.body.statements[0]->node));
}

void testBuiltinCallsAndTypes() {
    std::vector<Token> tokens = {
        t(TokenType::KW_FUNCTION, "function"), t(TokenType::IDENTIFIER, "poly_rat"),
        t(TokenType::LEFT_PAREN, "("), t(TokenType::RIGHT_PAREN, ")"),
        t(TokenType::ARROW, "->"), t(TokenType::TYPE_RAT, "rat"),
        t(TokenType::KW_REQUIRES, "requires"), t(TokenType::KW_TRUE, "true"),
        t(TokenType::SEMICOLON, ";"), t(TokenType::KW_ENSURES, "ensures"),
        t(TokenType::KW_TRUE, "true"), t(TokenType::SEMICOLON, ";"),
        t(TokenType::LEFT_BRACE, "{"), t(TokenType::KW_VAR, "var"),
        t(TokenType::IDENTIFIER, "p"), t(TokenType::COLON, ":"),
        t(TokenType::TYPE_POLY, "poly"), t(TokenType::LEFT_BRACKET, "["),
        t(TokenType::INTEGER_LITERAL, "8"), t(TokenType::RIGHT_BRACKET, "]"),
        t(TokenType::ASSIGN, ":="), t(TokenType::BUILTIN_ZERO_POLY, "zero_poly"),
        t(TokenType::LEFT_PAREN, "("), t(TokenType::INTEGER_LITERAL, "8"),
        t(TokenType::RIGHT_PAREN, ")"), t(TokenType::SEMICOLON, ";"),
        t(TokenType::KW_VAR, "var"), t(TokenType::IDENTIFIER, "r"),
        t(TokenType::COLON, ":"), t(TokenType::TYPE_RAT, "rat"),
        t(TokenType::ASSIGN, ":="), t(TokenType::TYPE_RAT, "rat"),
        t(TokenType::LEFT_PAREN, "("), t(TokenType::OP_MINUS, "-"),
        t(TokenType::INTEGER_LITERAL, "3"), t(TokenType::COMMA, ","),
        t(TokenType::INTEGER_LITERAL, "4"), t(TokenType::RIGHT_PAREN, ")"),
        t(TokenType::SEMICOLON, ";"), t(TokenType::KW_RETURN, "return"),
        t(TokenType::BUILTIN_COEFF, "coeff"), t(TokenType::LEFT_PAREN, "("),
        t(TokenType::BUILTIN_SET_COEFF, "set_coeff"), t(TokenType::LEFT_PAREN, "("),
        t(TokenType::IDENTIFIER, "p"), t(TokenType::COMMA, ","),
        t(TokenType::INTEGER_LITERAL, "2"), t(TokenType::COMMA, ","),
        t(TokenType::TYPE_RAT, "rat"), t(TokenType::LEFT_PAREN, "("),
        t(TokenType::INTEGER_LITERAL, "5"), t(TokenType::COMMA, ","),
        t(TokenType::INTEGER_LITERAL, "3"), t(TokenType::RIGHT_PAREN, ")"),
        t(TokenType::RIGHT_PAREN, ")"), t(TokenType::COMMA, ","),
        t(TokenType::INTEGER_LITERAL, "2"), t(TokenType::RIGHT_PAREN, ")"),
        t(TokenType::SEMICOLON, ";"), t(TokenType::RIGHT_BRACE, "}"),
        t(TokenType::END_OF_FILE, "")
    };
    Parser parser(tokens);
    auto result = parser.parse();
    assert(result.ok());
    assert(std::holds_alternative<vfy::ast::BuiltinCall>(result.program->return_statement.value->node));
    assert(result.program->local_variables[0].type.kind == vfy::ast::TypeKind::Poly);
    assert(result.program->local_variables[0].type.degree == "8");
    assert(std::holds_alternative<vfy::ast::BuiltinCall>(
        result.program->local_variables[0].initializer->node));
    assert(std::holds_alternative<vfy::ast::RatConstructor>(
        result.program->local_variables[1].initializer->node));
}

void testIfElseAssertAssume() {
    std::vector<Token> tokens = {
        t(TokenType::KW_FUNCTION, "function"), t(TokenType::IDENTIFIER, "choose"),
        t(TokenType::LEFT_PAREN, "("), t(TokenType::IDENTIFIER, "x"),
        t(TokenType::COLON, ":"), t(TokenType::TYPE_INT, "int"),
        t(TokenType::RIGHT_PAREN, ")"), t(TokenType::ARROW, "->"),
        t(TokenType::TYPE_INT, "int"), t(TokenType::KW_REQUIRES, "requires"),
        t(TokenType::KW_TRUE, "true"), t(TokenType::SEMICOLON, ";"),
        t(TokenType::KW_ENSURES, "ensures"), t(TokenType::KW_TRUE, "true"),
        t(TokenType::SEMICOLON, ";"), t(TokenType::LEFT_BRACE, "{"),
        t(TokenType::KW_IF, "if"), t(TokenType::LEFT_PAREN, "("),
        t(TokenType::IDENTIFIER, "x"), t(TokenType::OP_GREATER, ">"),
        t(TokenType::INTEGER_LITERAL, "0"), t(TokenType::RIGHT_PAREN, ")"),
        t(TokenType::LEFT_BRACE, "{"), t(TokenType::KW_ASSERT, "assert"),
        t(TokenType::IDENTIFIER, "x"), t(TokenType::OP_GREATER, ">"),
        t(TokenType::INTEGER_LITERAL, "0"), t(TokenType::SEMICOLON, ";"),
        t(TokenType::RIGHT_BRACE, "}"), t(TokenType::KW_ELSE, "else"),
        t(TokenType::LEFT_BRACE, "{"), t(TokenType::KW_ASSUME, "assume"),
        t(TokenType::IDENTIFIER, "x"), t(TokenType::OP_LESS_EQUAL, "<="),
        t(TokenType::INTEGER_LITERAL, "0"), t(TokenType::SEMICOLON, ";"),
        t(TokenType::RIGHT_BRACE, "}"), t(TokenType::KW_RETURN, "return"),
        t(TokenType::IDENTIFIER, "x"), t(TokenType::SEMICOLON, ";"),
        t(TokenType::RIGHT_BRACE, "}"), t(TokenType::END_OF_FILE, "")
    };
    Parser parser(tokens);
    auto result = parser.parse();
    assert(result.ok());
    const auto& branch = std::get<vfy::ast::IfStatement>(result.program->statements[0]->node);
    assert(branch.then_block.statements.size() == 1);
    assert(branch.else_block.statements.size() == 1);
    assert(std::holds_alternative<vfy::ast::AssertStatement>(branch.then_block.statements[0]->node));
    assert(std::holds_alternative<vfy::ast::AssumeStatement>(branch.else_block.statements[0]->node));
}

void expectFailure(std::vector<Token> tokens) {
    Parser parser(tokens);
    auto result = parser.parse();
    assert(!result.program.has_value());
    assert(result.errors.size() == 1);
    assert(!result.errors.front().message.empty());
}

void testRejectedSyntax() {
    auto missingElse = incrementTokens();
    // Replace the body with an if lacking else, keeping a valid final return.
    auto start = missingElse.begin() + 20;
    auto ret = std::find_if(start, missingElse.end(), [](const Token& token) {
        return token.type == TokenType::KW_RETURN;
    });
    missingElse.erase(start, ret);
    std::vector<Token> ifBody = {
        t(TokenType::KW_IF, "if"), t(TokenType::LEFT_PAREN, "("),
        t(TokenType::IDENTIFIER, "x"), t(TokenType::OP_GREATER, ">"),
        t(TokenType::INTEGER_LITERAL, "0"), t(TokenType::RIGHT_PAREN, ")"),
        t(TokenType::LEFT_BRACE, "{"), t(TokenType::RIGHT_BRACE, "}")
    };
    missingElse.insert(missingElse.begin() + 20, ifBody.begin(), ifBody.end());
    expectFailure(std::move(missingElse));

    auto missingInvariant = incrementTokens();
    // A standalone while body without the mandatory invariant.
    std::vector<Token> loop = {
        t(TokenType::KW_WHILE, "while"), t(TokenType::LEFT_PAREN, "("),
        t(TokenType::IDENTIFIER, "x"), t(TokenType::OP_GREATER, ">"),
        t(TokenType::INTEGER_LITERAL, "0"), t(TokenType::RIGHT_PAREN, ")"),
        t(TokenType::LEFT_BRACE, "{"), t(TokenType::RIGHT_BRACE, "}")
    };
    auto insertAt = std::find_if(missingInvariant.begin(), missingInvariant.end(), [](const Token& token) {
        return token.type == TokenType::KW_RETURN;
    });
    missingInvariant.insert(insertAt, loop.begin(), loop.end());
    expectFailure(std::move(missingInvariant));

    auto chainedComparison = incrementTokens();
    // Turn the requires formula x >= 0 into x >= 0 >= 1.
    auto semi = std::find_if(chainedComparison.begin(), chainedComparison.end(), [](const Token& token) {
        return token.type == TokenType::SEMICOLON;
    });
    chainedComparison.insert(semi, {t(TokenType::OP_GREATER_EQUAL, ">="),
                                    t(TokenType::INTEGER_LITERAL, "1")});
    expectFailure(std::move(chainedComparison));

    auto missingEof = incrementTokens();
    missingEof.pop_back();
    expectFailure(std::move(missingEof));
}

} // namespace

int main() {
    testMinimalFunction();
    testFormulaAndArithmeticPrecedence();
    testWhileAndNestedBlocks();
    testBuiltinCallsAndTypes();
    testIfElseAssertAssume();
    testRejectedSyntax();
    std::cout << "All parser tests passed.\n";
    return 0;
}
