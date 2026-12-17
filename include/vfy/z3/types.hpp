#pragma once

#include "vfy/verification/vc_generator.hpp"

#include <filesystem>
#include <optional>
#include <variant>
#include <vector>

namespace vfy::solver {

enum class SolverStatus { Unsat, Sat, Unknown };
enum class Verdict { Proved, Failed, Unknown };

struct IntegerValue { std::string decimal; };
struct RationalValue { std::string numerator, denominator; };
struct PolynomialValue { std::vector<RationalValue> coefficients; };
using Value = std::variant<IntegerValue, RationalValue, PolynomialValue>;

struct NamedValue {
    ast::SymbolId symbol;
    std::string name;
    ast::Type type;
    Value value;
};

struct Counterexample {
    std::size_t vc_id;
    std::vector<NamedValue> values;
    std::string condition;
    std::vector<std::string> notes;
};

struct BooleanCrossCheck {
    std::optional<SolverStatus> dpll;
    std::optional<SolverStatus> z3;
    std::string reason;
};

struct SolverResult {
    std::size_t vc_id;
    SolverStatus status;
    std::optional<Counterexample> counterexample;
    std::string reason;
    std::optional<BooleanCrossCheck> boolean_cross_check{};
};

enum class AdapterErrorKind { Translation, Solver, Model };

struct AdapterError {
    std::optional<std::size_t> vc_id;
    AdapterErrorKind category;
    std::string message;
};

using Z3CheckOutcome = std::variant<std::vector<SolverResult>, AdapterError>;

struct VerificationRun {
    std::string function_name;
    std::filesystem::path source_file;
    std::vector<verification::VerificationCondition> conditions;
    std::vector<SolverResult> solver_results;
};

struct VCReportEntry {
    verification::VerificationCondition condition;
    SolverResult result;
};

struct VerificationResult {
    Verdict verdict;
    std::vector<VCReportEntry> conditions;
    std::vector<Counterexample> counterexamples;
    std::optional<std::filesystem::path> counterexample_file;
    std::vector<std::string> warnings;
};

struct ProcessingError { std::string message; };
using ResultProcessingOutcome = std::variant<VerificationResult, ProcessingError>;

} // namespace vfy::solver
