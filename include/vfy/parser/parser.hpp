// Из модуля Маришкин.
#pragma once

#include "vfy/ast/ast.hpp"
#include "vfy/lexer/token.hpp"

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace vfy::parser {

struct ParseError {
    SourceLocation location{};
    TokenType actual{TokenType::END_OF_FILE};
    std::string message;
    std::vector<TokenType> expected;
};

struct ParseResult {
    std::optional<ast::Program> program;
    std::vector<ParseError> errors;

    bool ok() const noexcept { return program.has_value() && errors.empty(); }
};

class Parser {
public:
    explicit Parser(const std::vector<Token>& tokens);
    ParseResult parse();

private:
    struct ParseFailure : std::runtime_error {
        explicit ParseFailure(ParseError error);
        ParseError error;
    };

    const std::vector<Token>& tokens_;
    std::size_t position_{0};

    const Token& current() const;
    const Token& previous() const;
    bool at(TokenType type) const;
    bool match(TokenType type);
    const Token& expect(TokenType type, const std::string& description = {});
    [[noreturn]] void fail(const std::string& message,
                           std::vector<TokenType> expected = {});

    SourceSpan spanFrom(const SourceLocation& begin, const Token& last) const;
    SourceSpan spanFrom(const SourceLocation& begin, const SourceSpan& last) const;

    ast::Program parseProgram();
    ast::Type parseType();
    ast::Parameter parseParameter();
    ast::VariableDeclaration parseVariableDeclaration();
    ast::ReturnStatement parseReturnStatement();

    ast::Block parseBlock();
    ast::StatementPtr parseStatement();
    ast::StatementPtr parseAssignment();
    ast::StatementPtr parseIfStatement();
    ast::StatementPtr parseWhileStatement();
    ast::StatementPtr parseAssertStatement();
    ast::StatementPtr parseAssumeStatement();

    ast::Formula parseFormula();
    ast::Formula parseImplication();
    ast::Formula parseDisjunction();
    ast::Formula parseConjunction();
    ast::Formula parseFormulaUnary();
    ast::Formula parseFormulaAtom();
    ast::Formula parseComparison();

    ast::ExpressionPtr parseExpression();
    ast::ExpressionPtr parseAdditiveExpression();
    ast::ExpressionPtr parseMultiplicativeExpression();
    ast::ExpressionPtr parseUnaryExpression();
    ast::ExpressionPtr parsePrimaryExpression();
    ast::ExpressionPtr parseBuiltinCall();

    bool isComparisonOperator(TokenType type) const;
    ast::ComparisonOperator parseComparisonOperator();
};

} // namespace vfy::parser
