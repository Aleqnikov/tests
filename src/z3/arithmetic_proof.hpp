#pragma once

#include <z3++.h>

namespace vfy::solver {

// Accept only UNSAT of the weaker query. Other answers use the original query.
bool prove_arithmetic_unsat(const z3::expr& negated_condition,
                            unsigned timeout_ms, unsigned resource_limit);

} // namespace vfy::solver
