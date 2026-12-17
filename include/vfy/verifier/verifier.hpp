#pragma once

#include "vfy/wp/wp_calculator.hpp"
#include "vfy/z3/result_processor.hpp"
#include "vfy/z3/z3_adapter.hpp"

namespace vfy {

struct ApplicationError {
    std::string stage;
    std::string message;
};

using ApplicationOutcome = std::variant<solver::VerificationResult, ApplicationError>;

class Verifier {
public:
    int run(int argc, char* argv[]);
    ApplicationOutcome verify_file(const std::filesystem::path& path,
                                   bool boolean_cross_check = false);

private:
    semantic::SemanticAnalyzer semantic_;
    wp::VfyWpCalculator wp_;
    verification::VCGenerator generator_;
    solver::ResultProcessor processor_;
};

} // namespace vfy
