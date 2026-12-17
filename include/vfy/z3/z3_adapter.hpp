#pragma once

#include "vfy/z3/types.hpp"

namespace vfy::solver {

struct SolverOptions {
    unsigned timeout_ms{15000};
    unsigned resource_limit{4000000};
    bool boolean_cross_check{false};
};

class Z3Adapter {
public:
    explicit Z3Adapter(SolverOptions options = {}) : options_(options) {}
    Z3CheckOutcome check(const std::vector<verification::VerificationCondition>& conditions) const;

private:
    SolverOptions options_;
};

} // namespace vfy::solver
