#include "sat/dpll.hpp"

#include <cstdlib>
#include <utility>

namespace vfy::sat {
namespace {

constexpr std::size_t inspection_limit = 1'000'000;
constexpr unsigned decision_depth_limit = 256;

Answer search(const Clauses& clauses, std::vector<int> values,
              std::size_t& remaining, unsigned depth)
{
    for (;;) {
        bool changed = false;
        int branch = 0;
        for (const auto& clause : clauses) {
            bool satisfied = false;
            std::size_t unassigned = 0;
            int last_unassigned = 0;
            for (int literal : clause) {
                if (remaining == 0) return Answer::Limit;
                --remaining;
                const int value = values[std::abs(literal)];
                if (value == 0) {
                    ++unassigned;
                    last_unassigned = literal;
                } else if ((value > 0) == (literal > 0)) {
                    satisfied = true;
                    break;
                }
            }
            if (satisfied) continue;
            if (unassigned == 0) return Answer::Unsat;
            if (unassigned == 1) {
                values[std::abs(last_unassigned)] = last_unassigned > 0 ? 1 : -1;
                changed = true;
            } else if (branch == 0) {
                branch = std::abs(last_unassigned);
            }
        }

        // Scan again after unit propagation before choosing a free variable.
        if (changed) continue;
        if (branch == 0) return Answer::Sat;
        if (depth == decision_depth_limit) return Answer::Limit;

        values[branch] = 1;
        const auto positive = search(clauses, values, remaining, depth + 1);
        if (positive == Answer::Sat) return Answer::Sat;
        if (remaining == 0) return Answer::Limit;
        values[branch] = -1;
        const auto negative = search(clauses, std::move(values), remaining, depth + 1);
        if (positive == Answer::Unsat || negative == Answer::Sat) return negative;
        return Answer::Limit;
    }
}

} // namespace

Answer solve(const Clauses& clauses, std::size_t variable_count)
{
    auto remaining = inspection_limit;
    return search(clauses, std::vector<int>(variable_count + 1), remaining, 0);
}

} // namespace vfy::sat
