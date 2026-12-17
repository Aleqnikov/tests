// Из модуля Дейнека.
#include "vfy/verification/vc_generator.hpp"

#include <iostream>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace {

using namespace vfy;
using namespace vfy::ast;
using namespace vfy::semantic;
using namespace vfy::verification;

void check(bool passed, const char* message)
{
    if (!passed) {
        throw std::runtime_error(message);
    }
}

SourceSpan span(std::size_t line)
{
    return {{line, 1}, {line, 2}};
}

Formula boolean(bool value)
{
    return {BooleanLiteral{value}};
}

FormulaPtr ptr(const Formula& formula)
{
    return std::make_shared<Formula>(formula);
}

ExpressionPtr integer(int value)
{
    return std::make_shared<Expression>(Expression{IntegerLiteral{std::to_string(value)}});
}

Formula comparison(const std::string& name, ComparisonOperator op, int value)
{
    auto variable = std::make_shared<Expression>(Expression{VariableReference{name}});
    return {Comparison{variable, op, integer(value)}};
}

template <typename Node>
StatementPtr statement(Node node, std::size_t line)
{
    return std::make_shared<Statement>(Statement{std::move(node), span(line)});
}

StatementPtr loop(Formula guard, Formula invariant, Block body, std::size_t line)
{
    return statement(WhileStatement{guard, invariant, std::move(body)}, line);
}

Program function()
{
    Program program;
    program.name = "example";
    program.span = span(1);
    program.requires_formula = {BooleanLiteral{true}, span(2)};
    program.ensures = boolean(true);
    program.return_statement.value = integer(0);
    return program;
}

class TestWp final : public WpCalculator {
public:
    Formula main = boolean(true);
    Formula after = boolean(true);
    std::unordered_map<const Formula*, Formula> safety;
    int return_calls = 0;

    FormulaPtr calculate(const AnalyzedProgram&) override
    {
        return ptr(main);
    }

    FormulaPtr calculate(const AnalyzedProgram&, const Statement& command,
                         const Formula& continuation) override
    {
        if (const auto* assertion = std::get_if<AssertStatement>(&command.node)) {
            return ptr({AndFormula{ptr(assertion->condition), ptr(continuation)}});
        }
        if (const auto* assumption = std::get_if<AssumeStatement>(&command.node)) {
            return ptr({ImpliesFormula{ptr(assumption->condition), ptr(continuation)}});
        }
        return ptr(continuation);
    }

    FormulaPtr calculateReturn(const AnalyzedProgram&) override
    {
        ++return_calls;
        return ptr(after);
    }

    FormulaPtr definedness(const AnalyzedProgram&, const Formula& formula) override
    {
        const auto found = safety.find(&formula);
        return ptr(found == safety.end() ? boolean(true) : found->second);
    }
};

using State = std::unordered_map<std::string, int>;

int value(const Expression& expression, const State& state)
{
    if (const auto* literal = std::get_if<IntegerLiteral>(&expression.node)) {
        return std::stoi(literal->value);
    }
    return state.at(std::get<VariableReference>(expression.node).name);
}

bool evaluate(const Formula& condition, const State& state = {})
{
    if (const auto* node = std::get_if<BooleanLiteral>(&condition.node)) {
        return node->value;
    }
    if (const auto* node = std::get_if<NotFormula>(&condition.node)) {
        return !evaluate(*node->operand, state);
    }
    if (const auto* node = std::get_if<AndFormula>(&condition.node)) {
        return evaluate(*node->left, state) && evaluate(*node->right, state);
    }
    if (const auto* node = std::get_if<ImpliesFormula>(&condition.node)) {
        return !evaluate(*node->left, state) || evaluate(*node->right, state);
    }
    const auto& node = std::get<Comparison>(condition.node);
    const auto left = value(*node.left, state);
    const auto right = value(*node.right, state);
    switch (node.op) {
        case ComparisonOperator::Equal: return left == right;
        case ComparisonOperator::NotEqual: return left != right;
        case ComparisonOperator::Less: return left < right;
        case ComparisonOperator::LessEqual: return left <= right;
        case ComparisonOperator::Greater: return left > right;
        case ComparisonOperator::GreaterEqual: return left >= right;
    }
    throw std::runtime_error("Unhandled comparison");
}

void mainWithoutLoops()
{
    AnalyzedProgram analyzed;
    analyzed.program = function();
    analyzed.program.statements = {
        statement(IfStatement{boolean(true), {}, {}}, 4)
    };
    TestWp wp;
    wp.main = boolean(false);

    const auto result = VCGenerator{}.generate(analyzed, wp);
    check(result.conditions.size() == 1, "A loop-free function has only Main");
    const auto& main = result.conditions.front();
    check(main.kind == VCKind::Main && main.id == 1 && main.location.line == 1,
          "Main metadata");
    check(!evaluate(*main.formula), "Main must require the function WP");
    check(wp.return_calls == 0, "Loop-free function needs no separate return WP");
}

void preservationExitAndSafety()
{
    AnalyzedProgram analyzed;
    analyzed.program = function();
    auto command = loop(comparison("x", ComparisonOperator::Greater, 0), boolean(true),
                        {{statement(AssertStatement{boolean(false)}, 6)}}, 5);
    analyzed.program.statements = {
        command,
        statement(AssertStatement{boolean(false)}, 7)
    };
    const auto& while_node = std::get<WhileStatement>(command->node);
    TestWp wp;
    wp.safety.emplace(&analyzed.program.requires_formula, boolean(false));
    wp.safety.emplace(&while_node.condition, boolean(false));

    const auto [conditions] = VCGenerator{}.generate(analyzed, wp);
    check(conditions.size() == 5, "Main, requires safety and three loop VCs");
    check(conditions[1].kind == VCKind::PreconditionSafety && conditions[1].location.line == 2,
          "Precondition safety metadata");
    check(!evaluate(*conditions[1].formula), "Precondition safety is unconditional");
    const State positive{{"x", 1}};
    const State zero{{"x", 0}};
    check(conditions[2].kind == VCKind::LoopPreservation &&
          !evaluate(*conditions[2].formula, positive) && evaluate(*conditions[2].formula, zero),
          "Preservation uses guard and body WP");
    check(conditions[3].kind == VCKind::LoopExit &&
          !evaluate(*conditions[3].formula, zero) && evaluate(*conditions[3].formula, positive),
          "Exit uses the WP of statements after the loop");
    check(conditions[4].kind == VCKind::LoopConditionSafety &&
          !evaluate(*conditions[4].formula, zero), "Guard safety applies even on exit");
    for (std::size_t index = 2; index < conditions.size(); ++index) {
        check(conditions[index].id == index + 1 && conditions[index].location.line == 5,
              "Loop obligations have unique IDs and point at the while");
    }
}

void pathAndNestedLoops()
{
    auto program = function();
    program.parameters.push_back({"x", {}, span(1)});
    program.requires_formula = comparison("x", ComparisonOperator::GreaterEqual, 0);
    auto inner = loop(boolean(true), boolean(true),
                     {{statement(AssertStatement{boolean(false)}, 8)}}, 7);
    auto outer = loop(boolean(true), boolean(true), {{inner}}, 6);
    auto other = loop(boolean(true), boolean(true), {}, 9);
    program.statements = {
        statement(IfStatement{comparison("x", ComparisonOperator::Less, 0), {{outer}}, {{other}}}, 5)
    };

    auto semantic = SemanticAnalyzer{}.analyze(program);
    check(semantic.ok(), "Semantic analysis of nested loops");
    TestWp wp;
    const auto [conditions] = VCGenerator{}.generate(*semantic.analyzed_program, wp);
    check(conditions.size() == 7, "Exactly two obligations for each of three loops");
    check(conditions[1].location.line == 6 && conditions[3].location.line == 7 &&
          conditions[5].location.line == 9, "Loop conditions follow source order");
    check(evaluate(*conditions[3].formula, {{"x", 1}}) &&
          evaluate(*conditions[3].formula, {{"x", -1}}),
          "Both requires and the enclosing branch restrict the nested loop");
}

void mutablePathAndInvariantDefinedness()
{
    auto program = function();
    program.local_variables.push_back({"x", {}, integer(0), span(3)});
    auto increment = statement(Assignment{{"x", span(7)}, integer(1)}, 7);
    auto command = loop(boolean(true), boolean(true), {{increment}}, 6);
    program.statements = {
        statement(IfStatement{comparison("x", ComparisonOperator::Equal, 0), {{command}}, {}}, 5)
    };

    auto semantic = SemanticAnalyzer{}.analyze(program);
    check(semantic.ok(), "Semantic analysis resolves assignment targets");
    const auto& analyzed_branch = std::get<IfStatement>(semantic.analyzed_program->program.statements.at(0)->node);
    const auto& analyzed_loop = std::get<WhileStatement>(analyzed_branch.then_block.statements.at(0)->node);
    const auto& invariant = analyzed_loop.invariant;
    TestWp wp;
    wp.safety.emplace(&invariant, boolean(false));
    const auto [conditions] = VCGenerator{}.generate(*semantic.analyzed_program, wp);
    check(!evaluate(*conditions[1].formula, {{"x", 1}}),
          "A path fact about a reassigned variable cannot mask an invalid invariant");
}

void assumeScopesFollowingLoop()
{
    auto program = function();
    program.statements = {
        statement(AssumeStatement{boolean(false)}, 4),
        loop(boolean(true), boolean(true),
             {{statement(AssertStatement{boolean(false)}, 6)}}, 5)
    };
    auto semantic = SemanticAnalyzer{}.analyze(program);
    check(semantic.ok(), "Semantic analysis of assume and while");
    TestWp wp;
    const auto [conditions] = VCGenerator{}.generate(*semantic.analyzed_program, wp);
    check(conditions.size() == 3 && evaluate(*conditions[1].formula),
          "Assume constrains following loop obligations without its own VC");
}

} // namespace

int main()
{
    try {
        mainWithoutLoops();
        preservationExitAndSafety();
        pathAndNestedLoops();
        mutablePathAndInvariantDefinedness();
        assumeScopesFollowingLoop();
        std::cout << "5 VC Generator tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
