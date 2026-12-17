#pragma once

#include "vfy/z3/types.hpp"

#include <iostream>
#include <utility>

namespace vfy::solver {

struct ResultProcessorConfig {
    std::filesystem::path output_directory{"counterexamples"};
};

class ResultProcessor {
public:
    explicit ResultProcessor(ResultProcessorConfig config = {}, std::ostream& output = std::cout)
        : config_(std::move(config)), output_(output) {}
    ResultProcessingOutcome process(const VerificationRun& run) const;

private:
    ResultProcessorConfig config_;
    std::ostream& output_;
};

} // namespace vfy::solver
