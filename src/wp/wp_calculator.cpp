// Правила WP и подстановки из модуля Алейникова, адаптированы к общему AST.
#include "vfy/wp/wp_calculator.hpp"

#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace vfy::wp {
namespace {

using namespace ast;

FormulaPtr form(FormulaNode node, SourceSpan span = {})
{
    return std::make_shared<Formula>(Formula{std::move(node), span});
}

ExpressionPtr integer(ExpressionNode node)
{
    return std::make_shared<Expression>(Expression{std::move(node), {}, Type{}});
}

FormulaPtr truth()
{
    return form(BooleanLiteral{true});
}

FormulaPtr conjunction(const FormulaPtr& left, const FormulaPtr& right)
{
    const auto* lhs = std::get_if<BooleanLiteral>(&left->node);
    if (lhs && lhs->value) return right;
    const auto* rhs = std::get_if<BooleanLiteral>(&right->node);
    if (rhs && rhs->value) return left;
    return form(AndFormula{left, right});
}

FormulaPtr compare(const ExpressionPtr& left, ComparisonOperator op, const ExpressionPtr& right)
{
    return form(Comparison{left, op, right});
}

FormulaPtr nonzero(const ExpressionPtr& expression)
{
    return compare(expression, ComparisonOperator::NotEqual, integer(IntegerLiteral{"0"}));
}

template<class... Visitors>
struct Overload : Visitors... {
    using Visitors::operator()...;
};

// One substitution has one target. Sharing memoized subtrees avoids repeated
// work when the postcondition appears in both branches of a conditional.
class Substitution {
public:
    Substitution(SymbolId target, ExpressionPtr value) : target_(target), value_(std::move(value))
    {
        if (!target_ || !value_) throw std::logic_error("Неполные данные для подстановки");
    }

    FormulaPtr apply(const FormulaPtr& input)
    {
        if (const auto it = formulas_.find(input.get()); it != formulas_.end()) return it->second;
        auto node = input->node;
        std::visit(Overload{
            [](BooleanLiteral&) {},
            [&](Comparison& c) { c.left = apply(c.left); c.right = apply(c.right); },
            [&](NotFormula& n) { n.operand = apply(n.operand); },
            [&](ForAllFormula& q) {
                if (q.symbol != target_) q.body = apply(q.body);
            },
            [&](auto& binary) {
                binary.left = apply(binary.left);
                binary.right = apply(binary.right);
            }
        }, node);
        auto output = form(std::move(node), input->span);
        formulas_.emplace(input.get(), output);
        return output;
    }

private:
    ExpressionPtr apply(const ExpressionPtr& input)
    {
        if (const auto it = expressions_.find(input.get()); it != expressions_.end()) return it->second;
        auto node = input->node;
        bool replaced = std::visit(Overload{
            [](IntegerLiteral&) { return false; },
            [&](const VariableReference& v) { return v.symbol == target_; },
            [&](const ResultReference& r) { return r.symbol == target_; },
            [&](UnaryExpression& u) { u.operand = apply(u.operand); return false; },
            [&](BinaryExpression& b) {
                b.left = apply(b.left);
                b.right = apply(b.right);
                return false;
            },
            [&](BuiltinCall& b) {
                for (auto& arg : b.arguments) arg = apply(arg);
                return false;
            },
            [&](RatConstructor& r) {
                r.numerator = apply(r.numerator);
                r.denominator = apply(r.denominator);
                return false;
            }
        }, node);
        auto output = replaced ? value_
            : std::make_shared<Expression>(Expression{std::move(node), input->span, input->type});
        expressions_.emplace(input.get(), output);
        return output;
    }

    SymbolId target_;
    ExpressionPtr value_;
    std::unordered_map<const Expression*, ExpressionPtr> expressions_;
    std::unordered_map<const Formula*, FormulaPtr> formulas_;
};

FormulaPtr def(const ExpressionPtr& expression)
{
    if (!expression || !expression->type) throw std::logic_error("Нет типизированного выражения");
    return std::visit(Overload{
        [](const IntegerLiteral&) { return truth(); },
        [](const VariableReference&) { return truth(); },
        [](const ResultReference&) { return truth(); },
        [](const UnaryExpression& u) { return def(u.operand); },
        [](const BinaryExpression& b) {
            auto safe = conjunction(def(b.left), def(b.right));
            switch (b.op) {
                case BinaryOperator::IntegerDivide:
                case BinaryOperator::Modulo:
                    return conjunction(safe, compare(b.right, ComparisonOperator::Greater,
                                                     integer(IntegerLiteral{"0"})));
                case BinaryOperator::Divide:
                    return conjunction(safe, nonzero(integer(BuiltinCall{BuiltinFunction::Num, {b.right}})));
                default:
                    return safe;
            }
        },
        [](const RatConstructor& r) {
            return conjunction(conjunction(def(r.numerator), def(r.denominator)), nonzero(r.denominator));
        },
        [](const BuiltinCall& b) {
            auto safe = truth();
            for (const auto& arg : b.arguments) safe = conjunction(safe, def(arg));
            if (b.function == BuiltinFunction::Coeff || b.function == BuiltinFunction::SetCoeff) {
                const auto& poly = b.arguments.at(0);
                const auto& index = b.arguments.at(1);
                auto lower = compare(integer(IntegerLiteral{"0"}), ComparisonOperator::LessEqual, index);
                auto upper = compare(index, ComparisonOperator::LessEqual,
                                     integer(IntegerLiteral{poly->type->degree}));
                safe = conjunction(safe, conjunction(lower, upper));
            }
            return safe;
        }
    }, expression->node);
}

FormulaPtr def(const Formula& input)
{
    return std::visit(Overload{
        [](const BooleanLiteral&) { return truth(); },
        [](const Comparison& c) { return conjunction(def(c.left), def(c.right)); },
        [](const NotFormula& n) { return def(*n.operand); },
        [&](const ForAllFormula& q) {
            auto safe = def(*q.body);
            if (std::holds_alternative<BooleanLiteral>(safe->node)) return safe;
            return form(ForAllFormula{q.variable, safe, q.symbol}, input.span);
        },
        // Definedness applies to both operands of each logical connective.
        [](const auto& binary) { return conjunction(def(*binary.left), def(*binary.right)); }
    }, input.node);
}

FormulaPtr assign(SymbolId symbol, const ExpressionPtr& value, const FormulaPtr& post)
{
    return conjunction(def(value), Substitution(symbol, value).apply(post));
}

FormulaPtr weakest(const Statement& statement, const FormulaPtr& post);

FormulaPtr weakest(const std::vector<StatementPtr>& statements, FormulaPtr post)
{
    for (auto it = statements.rbegin(); it != statements.rend(); ++it) {
        post = weakest(**it, post);
    }
    return post;
}

FormulaPtr weakest(const Statement& statement, const FormulaPtr& post)
{
    return std::visit(Overload{
        [&](const Assignment& a) { return assign(a.target.symbol, a.value, post); },
        [&](const IfStatement& branch) {
            auto condition = std::make_shared<Formula>(branch.condition);
            auto yes = form(ImpliesFormula{condition, weakest(branch.then_block.statements, post)});
            auto no = form(ImpliesFormula{form(NotFormula{condition}), weakest(branch.else_block.statements, post)});
            return conjunction(def(branch.condition), conjunction(yes, no));
        },
        [](const WhileStatement& loop) {
            return conjunction(def(loop.invariant), std::make_shared<Formula>(loop.invariant));
        },
        [&](const AssertStatement& a) {
            return conjunction(def(a.condition), conjunction(std::make_shared<Formula>(a.condition), post));
        },
        [&](const AssumeStatement& a) {
            return conjunction(def(a.condition), form(ImpliesFormula{std::make_shared<Formula>(a.condition), post}));
        }
    }, statement.node);
}

} // namespace

ast::FormulaPtr VfyWpCalculator::calculateReturn(const semantic::AnalyzedProgram& analyzed)
{
    const auto& program = analyzed.program;
    auto post = conjunction(def(program.ensures), std::make_shared<ast::Formula>(program.ensures));
    return assign(analyzed.result_symbol_id, program.return_statement.value, post);
}

ast::FormulaPtr VfyWpCalculator::calculate(const semantic::AnalyzedProgram& analyzed)
{
    const auto& program = analyzed.program;
    auto post = weakest(program.statements, calculateReturn(analyzed));
    for (std::size_t i = program.local_variables.size(); i > 0; --i) {
        post = assign(analyzed.local_symbols.at(i - 1), program.local_variables[i - 1].initializer, post);
    }
    return post;
}

ast::FormulaPtr VfyWpCalculator::calculate(const semantic::AnalyzedProgram&,
                                           const ast::Statement& statement,
                                           const ast::Formula& postcondition)
{
    return weakest(statement, std::make_shared<ast::Formula>(postcondition));
}

ast::FormulaPtr VfyWpCalculator::definedness(const semantic::AnalyzedProgram&, const ast::Formula& formula)
{
    return def(formula);
}

} // namespace vfy::wp
