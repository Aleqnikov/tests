#include "boolean_cross_check.hpp"
#include "sat/dpll.hpp"

#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace vfy::solver {
namespace {

struct ProjectedNode {
    int literal;
    z3::expr expression;
};

class Projection {
public:
    std::optional<ProjectedNode> encode(const z3::expr& node)
    {
        if (const auto it = nodes_.find(node.id()); it != nodes_.end()) return it->second;
        auto projected = encode_node(node);
        if (projected) nodes_.emplace(node.id(), *projected);
        return projected;
    }

    SolverStatus check_negation(int literal)
    {
        clauses_.push_back({-literal});
        switch (sat::solve(clauses_, variable_count_)) {
            case sat::Answer::Sat: return SolverStatus::Sat;
            case sat::Answer::Unsat: return SolverStatus::Unsat;
            case sat::Answer::Limit: return SolverStatus::Unknown;
        }
        throw std::logic_error("Неизвестный ответ DPLL");
    }

private:
    std::optional<ProjectedNode> encode_node(const z3::expr& node)
    {
        if (node.is_quantifier()) return std::nullopt;

        if (node.is_not()) {
            const auto operand = encode(node.arg(0));
            if (!operand) return std::nullopt;
            return ProjectedNode{-operand->literal, !operand->expression};
        }

        if (node.is_and() || node.is_or() || node.is_implies()) {
            return encode_connective(node);
        }

        const int variable = ++variable_count_;
        if (node.is_true() || node.is_false()) {
            clauses_.push_back({node.is_true() ? variable : -variable});
            return ProjectedNode{variable, node};
        }

        // Identical comparisons share one atom via Z3's structural AST identity.
        // No relationships between distinct arithmetic atoms are assumed.
        auto& context = node.ctx();
        auto atom = context.bool_const(("$prop" + std::to_string(variable)).c_str());
        return ProjectedNode{variable, atom};
    }

    std::optional<ProjectedNode> encode_connective(const z3::expr& node)
    {
        std::vector<int> operands;
        z3::expr_vector projected(node.ctx());
        for (unsigned i = 0; i < node.num_args(); ++i) {
            const auto arg = encode(node.arg(i));
            if (!arg) return std::nullopt;
            operands.push_back(arg->literal);
            projected.push_back(arg->expression);
        }

        // Encode z <-> (a1 AND ... AND an) or z <-> (a1 OR ... OR an).
        // Use OR(!a, b) for the implication on the CNF side.
        const bool conjunction = node.is_and();
        if (node.is_implies()) operands[0] = -operands[0];
        const int variable = ++variable_count_;
        const int gate = conjunction ? variable : -variable;
        std::vector<int> reverse{gate};
        for (int operand : operands) {
            const int input = conjunction ? operand : -operand;
            clauses_.push_back({-gate, input});
            reverse.push_back(-input);
        }
        clauses_.push_back(std::move(reverse));

        // Z3 receives the connective directly, independently of the CNF.
        if (node.is_implies()) return ProjectedNode{variable, z3::implies(projected[0], projected[1])};
        if (conjunction) return ProjectedNode{variable, z3::mk_and(projected)};
        return ProjectedNode{variable, z3::mk_or(projected)};
    }

    int variable_count_{0};
    sat::Clauses clauses_;
    std::unordered_map<unsigned, ProjectedNode> nodes_;
};

} // namespace

BooleanCrossCheck check_boolean_projection(const z3::expr& condition, const SolverOptions& options)
{
    Projection projection;
    auto projected = projection.encode(condition);
    if (!projected) {
        return {std::nullopt, std::nullopt, "формула содержит квантор"};
    }
    const auto dpll = projection.check_negation(projected->literal);

    z3::solver solver(condition.ctx());
    solver.set("timeout", options.timeout_ms);
    solver.set("rlimit", options.resource_limit);
    solver.add(!projected->expression);
    const auto answer = solver.check();
    auto reference = SolverStatus::Unknown;
    if (answer == z3::sat) reference = SolverStatus::Sat;
    if (answer == z3::unsat) reference = SolverStatus::Unsat;
    if (dpll != SolverStatus::Unknown && reference != SolverStatus::Unknown && dpll != reference) {
        throw std::logic_error("DPLL и Z3 дали разные ответы на булевой проекции");
    }

    std::string reason;
    if (dpll == SolverStatus::Unknown) reason = "достигнут лимит DPLL";
    if (reference == SolverStatus::Unknown) {
        if (!reason.empty()) reason += ", ";
        reason += "Z3: " + solver.reason_unknown();
    }
    return {dpll, reference, std::move(reason)};
}

} // namespace vfy::solver
