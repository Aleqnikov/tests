// Проверки Алейникова на общем AST и точке входа WP из верификатора.
#include "vfy/integration/token_bridge.hpp"
#include "vfy/parser/parser.hpp"
#include "vfy/wp/wp_calculator.hpp"

#include <cassert>

using namespace vfy;
using namespace vfy::ast;

namespace {

semantic::AnalyzedProgram analyzed(const std::string& source)
{
    auto parsed = parser::Parser(tokenize(source)).parse();
    assert(parsed.ok());
    auto result = semantic::SemanticAnalyzer{}.analyze(*parsed.program);
    assert(result.ok());
    return std::move(*result.analyzed_program);
}

} // namespace

int main()
{
    wp::VfyWpCalculator calculator;
    auto sequential = analyzed(R"(
        function order(x: int) -> int
        requires true;
        ensures result > 15;
        { var y: int := x + 2; var z: int := y; z := z * 3; return z; }
    )");
    const auto wp = calculator.calculate(sequential);
    const auto& product = std::get<BinaryExpression>(std::get<Comparison>(wp->node).left->node);
    assert(product.op == BinaryOperator::Multiply);
    const auto& sum = std::get<BinaryExpression>(product.left->node);
    assert(std::get<VariableReference>(sum.left->node).symbol == sequential.parameter_symbols.at(0));
    assert(std::get<IntegerLiteral>(sum.right->node).value == "2");
    assert(std::holds_alternative<ResultReference>(
        std::get<Comparison>(sequential.program.ensures.node).left->node));

    auto shadowing = analyzed(R"(
        function shadow(x: int) -> int
        requires true;
        ensures forall (x: int). result = x;
        { return x; }
    )");
    const auto quantified = calculator.calculate(shadowing);
    const auto& binder = std::get<ForAllFormula>(quantified->node);
    const auto& body = std::get<Comparison>(binder.body->node);
    assert(std::get<VariableReference>(body.left->node).symbol == shadowing.parameter_symbols.at(0));
    assert(std::get<VariableReference>(body.right->node).symbol == binder.symbol);
    assert(binder.symbol != shadowing.parameter_symbols.at(0));

    auto safety = analyzed(R"(
        function bounds(p: poly[2], a: int, b: int) -> int
        requires true;
        ensures result = 0;
        {
            var x: int := a;
            if (a div b > 0) { assert a % b = 0; } else { assume a div b = 0; }
            while (x > b) invariant x >= 0; { x := x - 1; }
            return num(coeff(p, x));
        }
    )");
    const auto return_wp = calculator.calculateReturn(safety);
    const auto& bounds = std::get<AndFormula>(std::get<AndFormula>(return_wp->node).left->node);
    assert(std::get<Comparison>(bounds.left->node).op == ComparisonOperator::LessEqual);
    assert(std::get<IntegerLiteral>(std::get<Comparison>(bounds.right->node).right->node).value == "2");

    const auto& branch = *safety.program.statements.at(0);
    auto branch_wp = calculator.calculate(safety, branch, *return_wp);
    const auto& branch_safety = std::get<Comparison>(std::get<AndFormula>(branch_wp->node).left->node);
    assert(branch_safety.op == ComparisonOperator::Greater);
    assert(std::get<VariableReference>(branch_safety.left->node).name == "b");
    const auto loop_wp = calculator.calculate(safety, *safety.program.statements.at(1), *return_wp);
    assert(std::get<Comparison>(loop_wp->node).op == ComparisonOperator::GreaterEqual);
}
