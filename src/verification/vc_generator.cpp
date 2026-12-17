// Из модуля Дейнека.
#include "vfy/verification/vc_generator.hpp"

#include <algorithm>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace vfy::verification {
namespace {

using namespace ast;
using semantic::AnalyzedProgram;
using semantic::SymbolId;
using SymbolSet = std::unordered_set<SymbolId>;

template <typename Node>
FormulaPtr formula(Node node)
{
    return std::make_shared<Formula>(Formula{std::move(node)});
}

bool isTrue(const FormulaPtr& value)
{
    const auto* literal = std::get_if<BooleanLiteral>(&value->node);
    return literal && literal->value;
}

FormulaPtr conjunction(FormulaPtr left, FormulaPtr right)
{
    if (isTrue(left)) {
        return right;
    }
    if (isTrue(right)) {
        return left;
    }
    return formula(AndFormula{std::move(left), std::move(right)});
}

FormulaPtr requireFormula(FormulaPtr value)
{
    if (!value) {
        throw std::logic_error("WP Calculator returned an empty formula");
    }
    return value;
}

template <class... Visitors>
struct Overload : Visitors... {
    using Visitors::operator()...;
};

struct Fact {
    FormulaPtr condition;
    SymbolSet symbols;
};

using Path = std::vector<Fact>;
using Statements = std::vector<StatementPtr>;

class Collector {
public:
    Collector(const AnalyzedProgram& program, WpCalculator& wp)
        : program_(program), wp_(wp)
    {
    }

    VCGenerationResult generate()
    {
        const auto& function = program_.program;
        auto precondition = std::make_shared<Formula>(function.requires_formula);

        if (hasLoop(function.statements)) {
            auto entry = extend({}, precondition);
            // Local initializers execute before the first statement. Keep their
            // scalar equalities until either side can be changed by a write.
            for (std::size_t i = 0; i < function.local_variables.size(); ++i) {
                const auto& local = function.local_variables[i];
                if (local.type.kind == TypeKind::Int) {
                    const auto id = program_.local_symbols.at(i);
                    auto lhs = std::make_shared<Expression>(
                        Expression{VariableReference{local.name, local.span, id}, local.span, local.type});
                    entry = extend(std::move(entry), formula(
                        Comparison{lhs, ComparisonOperator::Equal, local.initializer}));
                }
            }
            collectBlock(function.statements, requireFormula(wp_.calculateReturn(program_)), entry);
        }
        auto safety = requireFormula(wp_.definedness(program_, function.requires_formula));
        if (!isTrue(safety)) {
            add(VCKind::PreconditionSafety, std::move(safety),
                function.requires_formula.span.begin, "Precondition is defined");
        }
        add(VCKind::Main,
            formula(ImpliesFormula{precondition, requireFormula(wp_.calculate(program_))}),
            function.span.begin, "Function satisfies its contract");

        std::reverse(conditions_.begin(), conditions_.end());
        for (std::size_t index = 0; index < conditions_.size(); ++index) {
            conditions_[index].id = index + 1;
        }
        return {std::move(conditions_)};
    }

private:
    static bool hasLoop(const Statements& statements)
    {
        return std::any_of(statements.begin(), statements.end(), [](const auto& statement) {
            if (const auto* branch = std::get_if<IfStatement>(&statement->node)) {
                return hasLoop(branch->then_block.statements) ||
                       hasLoop(branch->else_block.statements);
            }
            return std::holds_alternative<WhileStatement>(statement->node);
        });
    }

    void referencedSymbols(const Expression& expression, SymbolSet& symbols) const
    {
        if (const auto symbol = program_.expression_symbols.find(&expression);
            symbol != program_.expression_symbols.end()) {
            symbols.insert(symbol->second);
        } else if (const auto* variable = std::get_if<VariableReference>(&expression.node);
                   variable && variable->symbol) {
            symbols.insert(variable->symbol);
        }
        std::visit(Overload{
            [&](const UnaryExpression& node) {
                referencedSymbols(*node.operand, symbols);
            },
            [&](const BinaryExpression& node) {
                referencedSymbols(*node.left, symbols);
                referencedSymbols(*node.right, symbols);
            },
            [&](const BuiltinCall& node) {
                for (const auto& argument : node.arguments) {
                    referencedSymbols(*argument, symbols);
                }
            },
            [&](const RatConstructor& node) {
                referencedSymbols(*node.numerator, symbols);
                referencedSymbols(*node.denominator, symbols);
            },
            [](const IntegerLiteral&) {},
            [](const VariableReference&) {},
            [](const ResultReference&) {}
        }, expression.node);
    }

    void referencedSymbols(const Formula& condition, SymbolSet& symbols) const
    {
        std::visit(Overload{
            [&](const BooleanLiteral&) {},
            [&](const Comparison& node) {
                referencedSymbols(*node.left, symbols);
                referencedSymbols(*node.right, symbols);
            },
            [&](const NotFormula& node) {
                referencedSymbols(*node.operand, symbols);
            },
            [&](const ForAllFormula& node) {
                referencedSymbols(*node.body, symbols);
            },
            [&](const auto& node) {
                referencedSymbols(*node.left, symbols);
                referencedSymbols(*node.right, symbols);
            }
        }, condition.node);
    }

    Path extend(Path path, FormulaPtr condition) const
    {
        // Keep conjuncts independently so a write only invalidates affected facts.
        if (const auto* both = std::get_if<AndFormula>(&condition->node)) {
            return extend(extend(std::move(path), both->left), both->right);
        }
        if (!isTrue(condition)) {
            SymbolSet symbols;
            referencedSymbols(*condition, symbols);
            path.push_back({std::move(condition), std::move(symbols)});
        }
        return path;
    }

    static FormulaPtr pathFormula(const Path& path)
    {
        auto result = formula(BooleanLiteral{true});
        for (const auto& fact : path) {
            result = conjunction(std::move(result), fact.condition);
        }
        return result;
    }

    void writtenSymbols(const Statement& statement, SymbolSet& symbols) const
    {
        if (const auto* assignment = std::get_if<Assignment>(&statement.node)) {
            symbols.insert(program_.assignment_target_symbols.at(&assignment->target));
        } else if (const auto* branch = std::get_if<IfStatement>(&statement.node)) {
            writtenSymbols(branch->then_block.statements, symbols);
            writtenSymbols(branch->else_block.statements, symbols);
        } else if (const auto* loop = std::get_if<WhileStatement>(&statement.node)) {
            writtenSymbols(loop->body.statements, symbols);
        }
    }

    void writtenSymbols(const Statements& statements, SymbolSet& symbols) const
    {
        for (const auto& statement : statements) {
            writtenSymbols(*statement, symbols);
        }
    }

    static void invalidate(Path& path, const SymbolSet& writes)
    {
        std::erase_if(path, [&](const Fact& fact) {
            return std::any_of(writes.begin(), writes.end(), [&](SymbolId id) {
                return fact.symbols.contains(id);
            });
        });
    }

    FormulaPtr collectBlock(const Statements& statements, FormulaPtr continuation, Path path)
    {
        std::vector<Path> entry_paths;
        entry_paths.reserve(statements.size());
        for (const auto& statement : statements) {
            entry_paths.push_back(path);
            SymbolSet writes;
            writtenSymbols(*statement, writes);
            invalidate(path, writes);
            if (const auto* assume = std::get_if<AssumeStatement>(&statement->node)) {
                path = extend(std::move(path), std::make_shared<Formula>(assume->condition));
            } else if (const auto* assertion = std::get_if<AssertStatement>(&statement->node)) {
                path = extend(std::move(path), std::make_shared<Formula>(assertion->condition));
            }
        }

        for (std::size_t index = statements.size(); index > 0; --index) {
            const auto& statement = *statements[index - 1];
            auto& entry = entry_paths[index - 1];
            if (const auto* branch = std::get_if<IfStatement>(&statement.node)) {
                auto guard = std::make_shared<Formula>(branch->condition);
                collectBlock(branch->else_block.statements, continuation,
                             extend(entry, formula(NotFormula{guard})));
                collectBlock(branch->then_block.statements, continuation, extend(entry, guard));
            } else if (const auto* loop = std::get_if<WhileStatement>(&statement.node)) {
                continuation = collectLoop(*loop, statement.span.begin, continuation, std::move(entry));
                continue;
            }
            continuation = requireFormula(wp_.calculate(program_, statement, *continuation));
        }
        return continuation;
    }

    FormulaPtr collectLoop(const WhileStatement& loop, SourceLocation location,
                           const FormulaPtr& continuation, Path entry)
    {
        // A fact about the first entry need not hold on subsequent iterations.
        SymbolSet writes;
        writtenSymbols(loop.body.statements, writes);
        invalidate(entry, writes);

        auto invariant = std::make_shared<Formula>(loop.invariant);
        auto guard = std::make_shared<Formula>(loop.condition);
        auto after_iteration = conjunction(
            requireFormula(wp_.definedness(program_, loop.invariant)), invariant);
        auto loop_path = extend(std::move(entry), invariant);
        auto body_path = extend(loop_path, guard);
        auto body_wp = collectBlock(loop.body.statements, after_iteration, body_path);
        auto guard_safety = requireFormula(wp_.definedness(program_, loop.condition));

        // Obligations are accumulated in reverse source order and reversed once.
        if (!isTrue(guard_safety)) {
            add(VCKind::LoopConditionSafety,
                formula(ImpliesFormula{pathFormula(loop_path), std::move(guard_safety)}),
                location, "Loop condition is defined");
        }
        add(VCKind::LoopExit,
            formula(ImpliesFormula{
                pathFormula(extend(std::move(loop_path), formula(NotFormula{guard}))), continuation
            }),
            location, "Loop exit establishes the continuation");
        add(VCKind::LoopPreservation,
            formula(ImpliesFormula{pathFormula(body_path), std::move(body_wp)}),
            location, "Loop body preserves the invariant");
        return after_iteration;
    }

    void add(VCKind kind, FormulaPtr condition, SourceLocation location, std::string description)
    {
        conditions_.push_back({0, std::move(condition), kind, location, std::move(description)});
    }

    const AnalyzedProgram& program_;
    WpCalculator& wp_;
    std::vector<VerificationCondition> conditions_;
};

} // namespace

VCGenerationResult VCGenerator::generate(const semantic::AnalyzedProgram& program,
                                         WpCalculator& wp_calculator)
{
    return Collector(program, wp_calculator).generate();
}

} // namespace vfy::verification
