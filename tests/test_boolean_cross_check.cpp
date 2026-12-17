#include "sat/dpll.hpp"
#include "vfy/z3/z3_adapter.hpp"

#include <cassert>
#include <random>
#include <utility>

using namespace vfy;
using namespace vfy::ast;
using namespace vfy::solver;
using namespace vfy::verification;

namespace {

FormulaPtr formula(FormulaNode node)
{
    return std::make_shared<Formula>(Formula{std::move(node)});
}

FormulaPtr compare(SymbolId id, const std::string& name, ComparisonOperator op)
{
    auto variable = std::make_shared<Expression>(Expression{VariableReference{name, {}, id}, {}, Type{}});
    auto zero = std::make_shared<Expression>(Expression{IntegerLiteral{"0"}, {}, Type{}});
    return formula(Comparison{variable, op, zero});
}

struct TruthTable {
    FormulaPtr formula;
    unsigned rows;
};

TruthTable generate(std::mt19937& random, unsigned depth,
                    const TruthTable& a, const TruthTable& b)
{
    if (depth == 0) {
        switch (random() % 4) {
            case 0: return a;
            case 1: return b;
            case 2: return {formula(BooleanLiteral{true}), 0b1111};
            default: return {formula(BooleanLiteral{false}), 0};
        }
    }

    const auto left = generate(random, depth - 1, a, b);
    const auto op = random() % 4;
    if (op == 0) {
        return {formula(NotFormula{left.formula}), left.rows ^ 0b1111};
    }

    const auto right = generate(random, depth - 1, a, b);
    switch (op) {
        case 1: return {formula(AndFormula{left.formula, right.formula}), left.rows & right.rows};
        case 2: return {formula(OrFormula{left.formula, right.formula}), left.rows | right.rows};
        default:
            return {formula(ImpliesFormula{left.formula, right.formula}),
                    (left.rows ^ 0b1111) | right.rows};
    }
}

SolverResult check(const FormulaPtr& condition, bool cross_check = true)
{
    Z3Adapter adapter({.boolean_cross_check = cross_check});
    auto outcome = adapter.check({{1, condition, VCKind::Main, {}, {}}});
    assert(std::holds_alternative<std::vector<SolverResult>>(outcome));
    return std::get<std::vector<SolverResult>>(outcome).at(0);
}

} // namespace

int main()
{
    // No initial unit clause. This contradiction requires a decision and backtracking.
    assert(sat::solve({{1, 2}, {1, -2}, {-1, 2}, {-1, -2}}, 2) == sat::Answer::Unsat);
    assert(sat::solve({{1, 2}, {1, -2}, {-1, 2}}, 2) == sat::Answer::Sat);
    assert(sat::solve({{}}, 0) == sat::Answer::Unsat);
    assert(sat::solve({}, 0) == sat::Answer::Sat);

    const TruthTable a{compare(1, "a", ComparisonOperator::Greater), 0b1100};
    const TruthTable b{compare(2, "b", ComparisonOperator::Greater), 0b1010};

    std::mt19937 random(613);
    for (unsigned i = 0; i < 64; ++i) {
        const auto entry = generate(random, 3, a, b);
        const auto result = check(entry.formula);
        const auto expected = entry.rows == 0b1111 ? SolverStatus::Unsat : SolverStatus::Sat;
        assert(result.status == expected);
        assert(result.boolean_cross_check);
        assert(result.boolean_cross_check->dpll == expected);
        assert(result.boolean_cross_check->z3 == expected);
    }

    // Independently constructed copies of the same predicate share one atom.
    const auto same = check(formula(ImpliesFormula{a.formula, compare(1, "a", ComparisonOperator::Greater)}));
    assert(same.boolean_cross_check.value().dpll == SolverStatus::Unsat);

    // The integer comparison a <= 0 is the complement of a > 0 in Z3.
    // The projection treats the two different comparisons as independent atoms.
    const auto complete = check(formula(OrFormula{a.formula, compare(1, "a", ComparisonOperator::LessEqual)}));
    assert(complete.status == SolverStatus::Unsat);
    assert(complete.boolean_cross_check.value().dpll == SolverStatus::Sat);
    assert(complete.boolean_cross_check.value().z3 == SolverStatus::Sat);

    const auto quantified = check(formula(ForAllFormula{"i", formula(BooleanLiteral{true}), 3}));
    assert(quantified.status == SolverStatus::Unsat);
    assert(quantified.boolean_cross_check && !quantified.boolean_cross_check->dpll);
    assert(!quantified.boolean_cross_check->z3 && !quantified.boolean_cross_check->reason.empty());

    assert(!check(a.formula, false).boolean_cross_check);
}
