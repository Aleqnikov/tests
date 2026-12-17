#pragma once

#include <cstddef>
#include <vector>

namespace vfy::sat {

// Each signed literal uses a variable index in [1, variable_count].
using Clauses = std::vector<std::vector<int>>;
enum class Answer { Sat, Unsat, Limit };

Answer solve(const Clauses& clauses, std::size_t variable_count);

} // namespace vfy::sat
