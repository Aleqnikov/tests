#include "vfy/z3/z3_adapter.hpp"
#include "boolean_cross_check.hpp"
#include "z3_translator.hpp"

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
            z3::solver solver(context);
            solver.set("timeout", options_.timeout_ms);
            solver.set("rlimit", options_.resource_limit);
            solver.add(!condition);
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
