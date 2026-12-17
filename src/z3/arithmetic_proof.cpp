// Arithmetic proof strategy adapted from ai_slop.
#include "arithmetic_proof.hpp"

#include <chrono>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vfy::solver {
namespace {

using Clock = std::chrono::steady_clock;

struct ProofLimit {};

class ProofBudget {
public:
    ProofBudget(unsigned timeout_ms, unsigned resource_limit)
        : deadline_(Clock::now() + std::chrono::milliseconds(timeout_ms)),
          resource_limit_(resource_limit) {}

    void visit(unsigned depth = 0)
    {
        if (depth >= 256 || remaining_visits_ == 0 || Clock::now() >= deadline_) {
            throw ProofLimit{};
        }
        --remaining_visits_;
    }

    bool unsat(z3::solver& solver) const
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline_ - Clock::now()).count();
        if (left <= 0) throw ProofLimit{};
#ifndef __EMSCRIPTEN__
        solver.set("timeout", static_cast<unsigned>(left));
#endif
        solver.set("rlimit", resource_limit_);
        return solver.check() == z3::unsat;
    }

private:
    Clock::time_point deadline_;
    unsigned resource_limit_;
    unsigned remaining_visits_{100'000};
};

bool operation(const z3::expr& expr, Z3_decl_kind kind)
{
    return expr.is_app() && expr.decl().decl_kind() == kind;
}

bool is_div_or_mod(const z3::expr& expr)
{
    return operation(expr, Z3_OP_IDIV) || operation(expr, Z3_OP_MOD);
}

struct Terms {
    std::unordered_set<unsigned> seen;
    std::vector<z3::expr> ordered;
    bool quantified = false;
};

// Постфиксный обход DAG Z3. В режиме ground не заходит под связывание.
void collect_terms(Terms& terms, const z3::expr& expr, bool visit_quantifiers,
                   ProofBudget& budget, unsigned depth = 0)
{
    budget.visit(depth);
    if (!terms.seen.insert(expr.id()).second) return;
    if (expr.is_quantifier()) {
        terms.quantified = true;
        if (visit_quantifiers) collect_terms(terms, expr.body(), true, budget, depth + 1);
    } else if (expr.is_app()) {
        for (unsigned i = 0; i < expr.num_args(); ++i) {
            collect_terms(terms, expr.arg(i), visit_quantifiers, budget, depth + 1);
        }
        terms.ordered.push_back(expr);
    }
}

bool int_forall(const z3::expr& expr)
{
    return expr.is_quantifier() && expr.is_forall()
           && Z3_get_quantifier_num_bound(expr.ctx(), expr) == 1
           && Z3_get_sort_kind(expr.ctx(), Z3_get_quantifier_bound_sort(expr.ctx(), expr, 0)) == Z3_INT_SORT;
}

z3::expr instance(z3::expr body, const z3::expr& value)
{
    z3::expr_vector variables(body.ctx());
    variables.push_back(value);
    return body.substitute(variables);
}

// Once negations reach atoms, each exposed quantifier occurs positively.
// Only skolemize an existential outside any remaining quantifier.
z3::expr negation_normal_form(const z3::expr& expr, bool negative,
                              z3::expr_vector& witnesses,
                              ProofBudget& budget, unsigned depth = 0)
{
    budget.visit(depth);
    if (expr.is_not()) {
        return negation_normal_form(expr.arg(0), !negative, witnesses, budget, depth + 1);
    }
    if (expr.is_and() || expr.is_or()) {
        z3::expr_vector terms(expr.ctx());
        for (unsigned i = 0; i < expr.num_args(); ++i) {
            terms.push_back(negation_normal_form(expr.arg(i), negative, witnesses, budget, depth + 1));
        }
        return expr.is_and() != negative ? z3::mk_and(terms) : z3::mk_or(terms);
    }
    if (expr.is_implies()) {
        const auto lhs = negation_normal_form(expr.arg(0), !negative, witnesses, budget, depth + 1);
        const auto rhs = negation_normal_form(expr.arg(1), negative, witnesses, budget, depth + 1);
        return negative ? lhs && rhs : lhs || rhs;
    }
    if (negative && int_forall(expr)) {
        auto& ctx = expr.ctx();
        const z3::expr witness(ctx, Z3_mk_fresh_const(ctx, "vfy_witness", ctx.int_sort()));
        witnesses.push_back(witness);
        return negation_normal_form(instance(expr.body(), witness), true, witnesses, budget, depth + 1);
    }
    return negative ? !expr : expr;
}

// Replacing a positive universal by finitely many ground instances weakens
// the query. Other logical contexts are left for the original solver.
z3::expr instantiate(const z3::expr& expr, const std::vector<z3::expr>& candidates,
                     ProofBudget& budget, unsigned depth = 0)
{
    budget.visit(depth);
    if (int_forall(expr)) {
        z3::expr_vector instances(expr.ctx());
        for (const auto& candidate : candidates) {
            budget.visit();
            instances.push_back(instance(expr.body(), candidate));
        }
        return z3::mk_and(instances);
    }
    if (expr.is_and() || expr.is_or()) {
        z3::expr_vector terms(expr.ctx());
        for (unsigned i = 0; i < expr.num_args(); ++i) {
            terms.push_back(instantiate(expr.arg(i), candidates, budget, depth + 1));
        }
        return expr.is_and() ? z3::mk_and(terms) : z3::mk_or(terms);
    }
    return expr;
}

z3::expr absolute(const z3::expr& value)
{
    return z3::ite(value >= 0, value, -value);
}

z3::expr divides(const z3::expr& value, const z3::expr& divisor)
{
    return z3::mod(value, divisor) == 0;
}

void add_sign_lemma(z3::expr_vector& facts, const z3::expr& value, const z3::expr& divisor)
{
    const auto magnitude = absolute(value).simplify();
    facts.push_back(z3::implies(divisor > 0, divides(value, divisor) == divides(magnitude, divisor)));
}

// В ветвях sign/abs выделяем альтернативы x и -x. Обе имеют одно
// и то же множество положительных делителей, независимо от условия ite.
void signed_choices(const z3::expr& value, std::vector<z3::expr>& choices,
                    ProofBudget& budget, unsigned depth = 0)
{
    budget.visit(depth);
    choices.push_back(value);
    if (operation(value, Z3_OP_ITE) && z3::eq((value.arg(1) + value.arg(2)).simplify(), value.ctx().int_val(0))) {
        signed_choices(value.arg(1), choices, budget, depth + 1);
        signed_choices(value.arg(2), choices, budget, depth + 1);
    }
}

// Для остатка по d подставляет два факта. При d|b вычитание b*q
// сохраняет делимость на d. Если b|a, d|(a/b) эквивалентно (b*d)|a.
void add_divisibility_facts(z3::expr_vector& facts, const z3::expr& remainder, ProofBudget& budget)
{
    const auto value = remainder.arg(0), divisor = remainder.arg(1);
    const auto is_divisible = remainder == 0;
    add_sign_lemma(facts, value, divisor);
    std::vector<z3::expr> choices;
    signed_choices(value, choices, budget);
    for (const auto& choice : choices) {
        if (!z3::eq(choice, value)) {
            facts.push_back(z3::implies(divisor > 0, divides(choice, divisor) == is_divisible));
        }
        if (!is_div_or_mod(choice)) continue;
        const auto a = choice.arg(0), b = choice.arg(1);
        const auto guard = divisor > 0 && b > 0;
        if (operation(choice, Z3_OP_MOD)) {
            facts.push_back(z3::implies(guard && divides(b, divisor),
                                       divides(a, divisor) == is_divisible));
        } else {
            const auto factor = b * divisor;
            facts.push_back(z3::implies(guard && divides(a, b), divides(a, factor) == is_divisible));
            // При d > 1 число b лежит строго между 0 и b*d.
            facts.push_back(z3::implies(b > 0 && divisor > 1, !divides(b, factor)));
            add_sign_lemma(facts, a, factor);
        }
    }
}

// Все леммы действуют только при положительном делителе. Они следуют
// из единственности пары (частное, остаток) при 0 <= остаток < делителя.
void add_local_facts(z3::expr_vector& facts, const Terms& terms, ProofBudget& budget)
{
    std::unordered_map<unsigned, z3::expr> first_quotient;
    for (const auto& expr : terms.ordered) {
        if (!is_div_or_mod(expr)) continue;
        const auto a = expr.arg(0), b = expr.arg(1);
        const auto r = z3::mod(a, b);
        const auto positive = b > 0;
        facts.push_back(z3::implies(positive, r >= 0 && r < b));
        if (operation(expr, Z3_OP_IDIV)) {
            facts.push_back(z3::implies(positive, a == b * expr + r));
            facts.push_back(z3::implies(positive && a > 0 && r == 0, expr > 0));
            // При точном делении a и c на общий b сохраняется отношение:
            // (a div b) * c = a * (c div b). Достаточно одной пары
            // с первым частным на каждый новый терм с тем же делителем.
            const auto [first, inserted] = first_quotient.emplace(b.id(), expr);
            if (!inserted) {
                const auto& other = first->second;
                const auto c = other.arg(0);
                facts.push_back(z3::implies(positive && r == 0 && divides(c, b),
                                            expr * c == a * other));
            }
            add_sign_lemma(facts, a, b);
        } else {
            facts.push_back(z3::implies(positive && (a == 0 || a == b), r == 0));
            facts.push_back(z3::implies(positive && a >= 0 && a < b, r == a));
            facts.push_back(z3::implies(positive && a > 0 && r == 0, b <= a));
            add_divisibility_facts(facts, expr, budget);
        }
    }
}

z3::func_decl fresh_binary_int_function(z3::context& ctx, const char* prefix)
{
    const auto integers = ctx.int_sort();
    const Z3_sort arguments[] = {integers, integers};
    return z3::func_decl(ctx, Z3_mk_fresh_func_decl(ctx, prefix, 2, arguments, integers));
}

// Даёт решателю рассуждать о введённых леммах без повторного запуска
// встроенных дорогих правил для div/mod. Настоящие div/mod служат одной
// из интерпретаций этих свободных функций, поэтому UNSAT переносится назад.
void add_abstract_assertions(z3::solver& solver, const z3::expr_vector& assertions,
                              ProofBudget& budget)
{
    Terms terms;
    for (const auto& assertion : assertions) collect_terms(terms, assertion, false, budget);
    auto& ctx = solver.ctx();
    const auto quotient = fresh_binary_int_function(ctx, "vfy_quotient");
    const auto remainder = fresh_binary_int_function(ctx, "vfy_remainder");
    z3::expr_vector originals(ctx), replacements(ctx);
    for (const auto& term : terms.ordered) {
        if (!is_div_or_mod(term)) continue;
        const auto a = term.arg(0).substitute(originals, replacements);
        const auto b = term.arg(1).substitute(originals, replacements);
        originals.push_back(term);
        replacements.push_back(operation(term, Z3_OP_IDIV) ? quotient(a, b) : remainder(a, b));
    }
    for (auto assertion : assertions) {
        budget.visit();
        solver.add(assertion.substitute(originals, replacements));
    }
}

std::vector<z3::expr> candidates_for(const z3::expr& branch, const Terms& terms,
                                     const z3::expr_vector& witnesses, ProofBudget& budget)
{
    const auto one = branch.ctx().int_val(1);
    std::unordered_set<unsigned> witness_ids;
    for (const auto& witness : witnesses) witness_ids.insert(witness.id());

    std::vector<z3::expr> denominators;
    std::unordered_set<unsigned> denominator_ids;
    for (const auto& term : terms.ordered) {
        if (operation(term, Z3_OP_IDIV) && denominator_ids.insert(term.arg(1).id()).second) {
            denominators.push_back(term.arg(1));
        }
    }

    std::vector<z3::expr> candidates;
    std::unordered_set<unsigned> chosen;
    auto add_candidate = [&](const z3::expr& expression) {
        budget.visit();
        auto candidate = expression.simplify();
        if (chosen.insert(candidate.id()).second) candidates.push_back(candidate);
        if (candidates.size() > 64) throw ProofLimit{};
    };

    for (const auto& term : terms.ordered) {
        if (witness_ids.contains(term.id())) add_candidate(term);
        if (!is_div_or_mod(term)) continue;
        // The positive divisor d corresponds to k = d-1 in abs(k)+1.
        const auto divisor = term.arg(1);
        add_candidate(divisor - one);
        for (const auto& denominator : denominators) {
            // A common divisor of exact quotients lifts to a divisor of
            // the original numbers after multiplying by the denominator.
            add_candidate(denominator * divisor - one);
        }
    }
    return candidates;
}

bool check_branch(const z3::expr& branch, const z3::expr_vector& witnesses, ProofBudget& budget)
{
    Terms ground;
    collect_terms(ground, branch, false, budget);

    if (ground.quantified) {
        const auto candidates = candidates_for(branch, ground, witnesses, budget);
        if (!candidates.empty()) {
            const auto expanded = instantiate(branch, candidates, budget).simplify();
            Terms terms;
            collect_terms(terms, expanded, false, budget);
            if (!terms.quantified && terms.ordered.size() <= 4096) {
                auto& ctx = branch.ctx();
                z3::expr_vector assertions(ctx);
                assertions.push_back(expanded);
                add_local_facts(assertions, terms, budget);
                auto pipeline = z3::tactic(ctx, "simplify") & z3::tactic(ctx, "propagate-values") &
                                z3::tactic(ctx, "solve-eqs") & z3::tactic(ctx, "elim-term-ite") &
                                z3::tactic(ctx, "smt");
                auto proof = pipeline.mk_solver();
                add_abstract_assertions(proof, assertions, budget);
                if (budget.unsat(proof)) return true;
            }
        }
    }

    z3::solver native(branch.ctx());
    native.add(branch);
    return budget.unsat(native);
}

// C and (A or B) is unsatisfiable exactly when C and A, and C and B,
// are both unsatisfiable. Split a few such case distinctions to keep
// irrelevant witnesses and division lemmas out of each proof.
std::vector<z3::expr> split_branch(const z3::expr& branch)
{
    if (!branch.is_and() || branch.num_args() > 256) return {};
    for (unsigned i = 0; i < branch.num_args(); ++i) {
        const auto clause = branch.arg(i);
        if (!clause.is_or() || clause.num_args() > 8) continue;
        bool has_conjunction = false;
        for (unsigned j = 0; j < clause.num_args(); ++j) {
            has_conjunction |= clause.arg(j).is_and();
        }
        if (!has_conjunction) continue;

        z3::expr_vector common(branch.ctx());
        for (unsigned j = 0; j < branch.num_args(); ++j) {
            if (i != j) common.push_back(branch.arg(j));
        }
        const auto base = z3::mk_and(common);
        std::vector<z3::expr> cases;
        for (unsigned j = 0; j < clause.num_args(); ++j) {
            cases.push_back((base && clause.arg(j)).simplify());
        }
        return cases;
    }
    return {};
}

} // namespace

bool prove_arithmetic_unsat(const z3::expr& negated_condition,
                            unsigned timeout_ms, unsigned resource_limit)
{
    if (timeout_ms == 0) return false;
    try {
        ProofBudget budget(timeout_ms, resource_limit);
        Terms original;
        collect_terms(original, negated_condition, true, budget);
        if (!original.quantified) return false;
        bool has_euclidean_arithmetic = false;
        for (const auto& term : original.ordered) {
            has_euclidean_arithmetic |= is_div_or_mod(term);
        }
        if (!has_euclidean_arithmetic) return false;

        z3::expr_vector witnesses(negated_condition.ctx());
        const auto normal = negation_normal_form(negated_condition, false, witnesses, budget).simplify();
        std::vector<z3::expr> pending{normal};
        unsigned splits = 0;
        while (!pending.empty()) {
            budget.visit();
            const auto branch = pending.back();
            pending.pop_back();
            if (branch.is_false()) continue;
            if (splits < 4) {
                const auto cases = split_branch(branch);
                if (!cases.empty()) {
                    pending.insert(pending.end(), cases.begin(), cases.end());
                    ++splits;
                    continue;
                }
            }
            if (!check_branch(branch, witnesses, budget)) return false;
        }
        return true;
    } catch (const ProofLimit&) {
        return false;
    } catch (const z3::exception&) {
        // The caller still checks the unchanged query with its usual solver.
        return false;
    }
}

} // namespace vfy::solver
