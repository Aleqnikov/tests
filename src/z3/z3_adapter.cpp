#include "vfy/z3/z3_adapter.hpp"
#include "arithmetic_proof.hpp"
#include "boolean_cross_check.hpp"
#include "z3_translator.hpp"

#include <algorithm>
#include <chrono>

namespace vfy::solver {

Z3CheckOutcome Z3Adapter::check(const std::vector<verification::VerificationCondition>& conditions) const
{
    std::vector<SolverResult> results;
    std::optional<std::size_t> vc_id;
    AdapterErrorKind stage = AdapterErrorKind::Solver;
    try {
        results.reserve(conditions.size());
        for (const auto& vc : conditions) {
            vc_id = vc.id;
            stage = AdapterErrorKind::Solver;
            z3::context context;
            stage = AdapterErrorKind::Translation;
            Z3Translator translator(context);
            const auto translated = translator.translate(vc.formula);
            const auto condition = translated.simplify();

            stage = AdapterErrorKind::Solver;
            using Clock = std::chrono::steady_clock;
            using std::chrono::milliseconds;
            constexpr unsigned proof_time_cap_ms = 7000;
            constexpr unsigned proof_work_cap = 4'000'000;

            const auto query = !condition;
            const auto start = Clock::now();
            const auto proof_time_ms = options_.timeout_ms
                ? std::min(proof_time_cap_ms, options_.timeout_ms / 2) : proof_time_cap_ms;
            const auto proof_work = options_.resource_limit
                ? std::min(proof_work_cap, options_.resource_limit) : proof_work_cap;

            if (prove_arithmetic_unsat(query, proof_time_ms, proof_work)) {
                results.push_back({vc.id, SolverStatus::Unsat, std::nullopt, {}});
            } else {
                z3::solver solver(context);
                solver.set("rlimit", options_.resource_limit);
                solver.add(query);
                const auto elapsed = std::chrono::duration_cast<milliseconds>(Clock::now() - start);
                const auto remaining = milliseconds(options_.timeout_ms) - elapsed;
                if (options_.timeout_ms && remaining.count() <= 0) {
                    results.push_back({vc.id, SolverStatus::Unknown, std::nullopt, "timeout"});
                } else {
                    solver.set("timeout", options_.timeout_ms ? static_cast<unsigned>(remaining.count()) : 0u);
                    const auto answer = solver.check();
                    if (answer == z3::unsat) {
                        results.push_back({vc.id, SolverStatus::Unsat, std::nullopt, {}});
                    } else if (answer == z3::sat) {
                        stage = AdapterErrorKind::Model;
                        results.push_back({vc.id, SolverStatus::Sat,
                                           translator.counterexample(vc.id, condition, solver.get_model()), {}});
                    } else {
                        results.push_back({vc.id, SolverStatus::Unknown, std::nullopt, solver.reason_unknown()});
                    }
                }
            }
            if (options_.boolean_cross_check) {
                stage = AdapterErrorKind::Solver;
                results.back().boolean_cross_check = check_boolean_projection(translated, options_);
            }
        }
        return results;
    } catch (const std::exception& error) {
        return AdapterError{vc_id, stage, error.what()};
    }
}

} // namespace vfy::solver
