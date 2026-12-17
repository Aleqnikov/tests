// Из модуля Никитин.
#include "vfy/semantic/semantic_analyzer.hpp"
#include "vfy/parser/parser.hpp"

#include <cassert>
#include <iostream>
#include <string>
#include <vector>

using vfy::Token;
using vfy::TokenType;
using vfy::parser::Parser;
using namespace vfy::semantic;

namespace
{

    vfy::SourceSpan sp(std::size_t line, std::size_t col = 1)
    {
        return vfy::SourceSpan{{line, col}, {line, col + 1}};
    }

    Token tok(TokenType type, const std::string& lexeme, std::size_t line = 1, std::size_t col = 1)
    {
        return Token{type, lexeme, vfy::SourceLocation{line, col}};
    }

    vfy::ast::ExpressionPtr int_lit(const std::string& val, std::size_t line = 1)
    {
        return std::make_shared<vfy::ast::Expression>(
                vfy::ast::Expression{vfy::ast::IntegerLiteral{val}, sp(line)});
    }

    vfy::ast::ExpressionPtr var_expr(const std::string& name, std::size_t line = 1)
    {
        return std::make_shared<vfy::ast::Expression>(
                vfy::ast::Expression{vfy::ast::VariableReference{name, sp(line)}, sp(line)});
    }

    vfy::ast::ExpressionPtr result_expr(std::size_t line = 1)
    {
        return std::make_shared<vfy::ast::Expression>(
                vfy::ast::Expression{vfy::ast::ResultReference{}, sp(line)});
    }

    vfy::ast::ExpressionPtr bin_expr(vfy::ast::BinaryOperator op,
                                     vfy::ast::ExpressionPtr lhs,
                                     vfy::ast::ExpressionPtr rhs,
                                     std::size_t line = 1)
    {
        return std::make_shared<vfy::ast::Expression>(
                vfy::ast::Expression{vfy::ast::BinaryExpression{op, std::move(lhs), std::move(rhs)}, sp(line)});
    }

    vfy::ast::ExpressionPtr call_expr(vfy::ast::BuiltinFunction fn,
                                      std::vector<vfy::ast::ExpressionPtr> args,
                                      std::size_t line = 1)
    {
        return std::make_shared<vfy::ast::Expression>(
                vfy::ast::Expression{vfy::ast::BuiltinCall{fn, std::move(args)}, sp(line)});
    }

    vfy::ast::Formula cmp_formula(vfy::ast::ComparisonOperator op,
                                  vfy::ast::ExpressionPtr lhs,
                                  vfy::ast::ExpressionPtr rhs,
                                  std::size_t line = 1)
    {
        return vfy::ast::Formula{
                vfy::ast::Comparison{std::move(lhs), op, std::move(rhs)}, sp(line)};
    }

    vfy::ast::Formula bool_formula(bool val, std::size_t line = 1)
    {
        return vfy::ast::Formula{vfy::ast::BooleanLiteral{val}, sp(line)};
    }

    bool has_error(const SemanticResult& res, SemanticErrorCode code)
    {
        for (const auto& d : res.diagnostics)
        {
            if (d.code == code) return true;
        }
        return false;
    }

    void testParserToSemanticIncrement()
    {
        std::vector<Token> tokens = {
                tok(TokenType::KW_FUNCTION, "function", 1), tok(TokenType::IDENTIFIER, "increment", 1),
                tok(TokenType::LEFT_PAREN, "(", 1), tok(TokenType::IDENTIFIER, "x", 1),
                tok(TokenType::COLON, ":", 1), tok(TokenType::TYPE_INT, "int", 1),
                tok(TokenType::RIGHT_PAREN, ")", 1), tok(TokenType::ARROW, "->", 1),
                tok(TokenType::TYPE_INT, "int", 1),
                tok(TokenType::KW_REQUIRES, "requires", 2), tok(TokenType::IDENTIFIER, "x", 2),
                tok(TokenType::OP_GREATER_EQUAL, ">=", 2), tok(TokenType::INTEGER_LITERAL, "0", 2),
                tok(TokenType::SEMICOLON, ";", 2),
                tok(TokenType::KW_ENSURES, "ensures", 3), tok(TokenType::KW_RESULT, "result", 3),
                tok(TokenType::OP_GREATER, ">", 3), tok(TokenType::IDENTIFIER, "x", 3),
                tok(TokenType::SEMICOLON, ";", 3),
                tok(TokenType::LEFT_BRACE, "{", 4),
                tok(TokenType::KW_VAR, "var", 5), tok(TokenType::IDENTIFIER, "y", 5),
                tok(TokenType::COLON, ":", 5), tok(TokenType::TYPE_INT, "int", 5),
                tok(TokenType::ASSIGN, ":=", 5), tok(TokenType::IDENTIFIER, "x", 5),
                tok(TokenType::OP_PLUS, "+", 5), tok(TokenType::INTEGER_LITERAL, "1", 5),
                tok(TokenType::SEMICOLON, ";", 5),
                tok(TokenType::IDENTIFIER, "y", 6), tok(TokenType::ASSIGN, ":=", 6),
                tok(TokenType::IDENTIFIER, "y", 6), tok(TokenType::OP_PLUS, "+", 6),
                tok(TokenType::INTEGER_LITERAL, "1", 6), tok(TokenType::SEMICOLON, ";", 6),
                tok(TokenType::KW_RETURN, "return", 7), tok(TokenType::IDENTIFIER, "y", 7),
                tok(TokenType::SEMICOLON, ";", 7),
                tok(TokenType::RIGHT_BRACE, "}", 8), tok(TokenType::END_OF_FILE, "", 8)
        };

        Parser parser(tokens);
        auto parse_res = parser.parse();
        assert(parse_res.ok());

        SemanticAnalyzer analyzer;
        auto sem_res = analyzer.analyze(*parse_res.program);
        assert(sem_res.ok());
        assert(sem_res.analyzed_program->symbols.size() == 3);
        assert(sem_res.analyzed_program->parameter_symbols.size() == 1);
        assert(sem_res.analyzed_program->local_symbols.size() == 1);
        assert(sem_res.analyzed_program->parameter_symbols[0] != sem_res.analyzed_program->local_symbols[0]);
    }

    void testBrokenTwoIndependentErrors()
    {
        vfy::ast::Program prog;
        prog.name = "broken";
        prog.parameters.push_back({"x", {vfy::ast::TypeKind::Int, {}, sp(1)}, sp(1)});
        prog.return_type = {vfy::ast::TypeKind::Int, {}, sp(1)};
        prog.requires_formula = cmp_formula(vfy::ast::ComparisonOperator::GreaterEqual, var_expr("x", 2), int_lit("0", 2), 2);
        prog.ensures = cmp_formula(vfy::ast::ComparisonOperator::GreaterEqual, result_expr(3), int_lit("0", 3), 3);
        prog.local_variables.push_back({"y", {vfy::ast::TypeKind::Rat, {}, sp(5)}, var_expr("x", 5), sp(5)});
        prog.return_statement = {var_expr("y", 6), sp(6)};

        SemanticAnalyzer analyzer;
        auto res = analyzer.analyze(prog);
        assert(!res.ok());
        assert(res.diagnostics.size() == 2);
        assert(res.diagnostics[0].code == SemanticErrorCode::TypeMismatch);
        assert(res.diagnostics[1].code == SemanticErrorCode::TypeMismatch);
    }

    void testForallShadowing()
    {
        vfy::ast::Program prog;
        prog.name = "quant";
        prog.parameters.push_back({"x", {vfy::ast::TypeKind::Rat, {}, sp(1)}, sp(1)});
        prog.return_type = {vfy::ast::TypeKind::Rat, {}, sp(1)};
        prog.requires_formula = bool_formula(true, 2);

        auto inner_cmp = std::make_shared<vfy::ast::Formula>(
                cmp_formula(vfy::ast::ComparisonOperator::GreaterEqual, var_expr("x", 3), int_lit("0", 3), 3));
        auto forall_f = std::make_shared<vfy::ast::Formula>(vfy::ast::Formula{
                vfy::ast::ForAllFormula{"x", inner_cmp}, sp(3)});
        auto outer_cmp = std::make_shared<vfy::ast::Formula>(
                cmp_formula(vfy::ast::ComparisonOperator::Equal, result_expr(3), var_expr("x", 3), 3));

        prog.ensures = vfy::ast::Formula{vfy::ast::AndFormula{forall_f, outer_cmp}, sp(3)};
        prog.return_statement = {var_expr("x", 4), sp(4)};

        SemanticAnalyzer analyzer;
        auto res = analyzer.analyze(prog);
        assert(res.ok());
        const auto& ap = *res.analyzed_program;
        SymbolId outer_x = ap.parameter_symbols[0];
        const auto& analyzed_and = std::get<vfy::ast::AndFormula>(ap.program.ensures.node);
        const auto& binder = std::get<vfy::ast::ForAllFormula>(analyzed_and.left->node);
        SymbolId q_x = binder.symbol;
        assert(q_x != 0);
        assert(std::get<vfy::ast::ForAllFormula>(forall_f->node).symbol == 0);
        assert(q_x != outer_x);

        const auto& inner_lhs = std::get<vfy::ast::Comparison>(binder.body->node).left;
        assert(ap.expression_symbols.at(inner_lhs.get()) == q_x);
        assert(ap.expression_types.at(inner_lhs.get()).is_int());

        const auto& outer_rhs = std::get<vfy::ast::Comparison>(analyzed_and.right->node).right;
        assert(ap.expression_symbols.at(outer_rhs.get()) == outer_x);
        assert(ap.expression_types.at(outer_rhs.get()).is_rat());
    }

    void testNameAndContextErrors()
    {
        vfy::ast::Program prog;
        prog.name = "errors";
        prog.parameters.push_back({"a", {vfy::ast::TypeKind::Int, {}, sp(1)}, sp(1)});
        prog.parameters.push_back({"a", {vfy::ast::TypeKind::Int, {}, sp(1)}, sp(1)});
        prog.return_type = {vfy::ast::TypeKind::Int, {}, sp(1)};

        prog.requires_formula = vfy::ast::Formula{
                vfy::ast::AndFormula{
                        std::make_shared<vfy::ast::Formula>(cmp_formula(vfy::ast::ComparisonOperator::Greater, result_expr(2), int_lit("0", 2), 2)),
                        std::make_shared<vfy::ast::Formula>(cmp_formula(vfy::ast::ComparisonOperator::Greater, var_expr("loc", 2), int_lit("0", 2), 2))
                },
                sp(2)
        };
        prog.ensures = bool_formula(true, 3);
        prog.local_variables.push_back({"loc", {vfy::ast::TypeKind::Int, {}, sp(4)}, var_expr("loc", 4), sp(4)});
        prog.statements.push_back(std::make_shared<vfy::ast::Statement>(vfy::ast::Statement{
                vfy::ast::Assignment{{"a", sp(5)}, int_lit("5", 5)}, sp(5)}));
        prog.statements.push_back(std::make_shared<vfy::ast::Statement>(vfy::ast::Statement{
                vfy::ast::Assignment{{"result", sp(6)}, int_lit("5", 6)}, sp(6)}));
        prog.return_statement = {var_expr("unknown", 7), sp(7)};

        SemanticAnalyzer analyzer;
        auto res = analyzer.analyze(prog);
        assert(!res.ok());
        assert(has_error(res, SemanticErrorCode::DuplicateName));
        assert(has_error(res, SemanticErrorCode::ResultOutsideEnsures));
        assert(has_error(res, SemanticErrorCode::LocalInRequiresOrEnsures));
        assert(has_error(res, SemanticErrorCode::UndefinedName));
        assert(has_error(res, SemanticErrorCode::ForbiddenAssignmentTarget));
    }

    void testPolyBuiltinsAndOperatorErrors()
    {
        vfy::ast::Program prog;
        prog.name = "poly_err";
        prog.parameters.push_back({"a", {vfy::ast::TypeKind::Int, {}, sp(1)}, sp(1)});
        prog.parameters.push_back({"r", {vfy::ast::TypeKind::Rat, {}, sp(1)}, sp(1)});
        prog.return_type = {vfy::ast::TypeKind::Rat, {}, sp(1)};
        prog.requires_formula = bool_formula(true, 2);
        prog.ensures = bool_formula(true, 3);

        std::vector<vfy::ast::ExpressionPtr> zp_args;
        zp_args.push_back(int_lit("8", 4));
        prog.local_variables.push_back({
                                               "p", {vfy::ast::TypeKind::Poly, "8", sp(4)},
                                               call_expr(vfy::ast::BuiltinFunction::ZeroPoly, std::move(zp_args), 4), sp(4)});

        std::vector<vfy::ast::ExpressionPtr> c_args;
        c_args.push_back(var_expr("p", 5));
        c_args.push_back(int_lit("20", 5));
        prog.local_variables.push_back({
                                               "c", {vfy::ast::TypeKind::Rat, {}, sp(5)},
                                               call_expr(vfy::ast::BuiltinFunction::Coeff, std::move(c_args), 5), sp(5)});

        prog.local_variables.push_back({
                                               "bad", {vfy::ast::TypeKind::Rat, {}, sp(6)},
                                               bin_expr(vfy::ast::BinaryOperator::Add, var_expr("a", 6), var_expr("r", 6), 6), sp(6)});

        std::vector<vfy::ast::ExpressionPtr> n_args;
        n_args.push_back(int_lit("5", 7));
        prog.local_variables.push_back({
                                               "n", {vfy::ast::TypeKind::Int, {}, sp(7)},
                                               call_expr(vfy::ast::BuiltinFunction::Num, std::move(n_args), 7), sp(7)});

        prog.return_statement = {var_expr("r", 8), sp(8)};

        SemanticAnalyzer analyzer;
        auto res = analyzer.analyze(prog);
        assert(!res.ok());
        assert(has_error(res, SemanticErrorCode::InvalidCoefficientIndex));
        assert(has_error(res, SemanticErrorCode::InvalidOperatorTypes));
        assert(has_error(res, SemanticErrorCode::InvalidBuiltinArguments));
    }

} // namespace

int main()
{
    testParserToSemanticIncrement();
    testBrokenTwoIndependentErrors();
    testForallShadowing();
    testNameAndContextErrors();
    testPolyBuiltinsAndOperatorErrors();

    std::cout << "All SemanticAnalyzer tests passed!\n";
    return 0;
}
