// Из модуля Дейнека.
#pragma once

#include "vfy/verification/wp_calculator.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace vfy::verification {

enum class VCKind {
    Main,
    LoopPreservation,
    LoopExit,
    LoopConditionSafety,
    PreconditionSafety
};

struct VerificationCondition {
    std::size_t id;
    ast::FormulaPtr formula;
    VCKind kind;
    SourceLocation location;
    std::string description;
};

struct VCGenerationResult {
    std::vector<VerificationCondition> conditions;
};

class VCGenerator {
public:
    VCGenerationResult generate(const semantic::AnalyzedProgram& program,
                                WpCalculator& wp_calculator);
};

} // namespace vfy::verification
