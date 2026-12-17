#pragma once

#include "vfy/z3/z3_adapter.hpp"

#include <z3++.h>

namespace vfy::solver {

BooleanCrossCheck check_boolean_projection(const z3::expr& condition, const SolverOptions& options);

} // namespace vfy::solver
