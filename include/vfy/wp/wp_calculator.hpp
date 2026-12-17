#pragma once

#include "vfy/verification/wp_calculator.hpp"

namespace vfy::wp {

class VfyWpCalculator final : public verification::WpCalculator {
public:
    ast::FormulaPtr calculate(const semantic::AnalyzedProgram& program) override;
    ast::FormulaPtr calculate(const semantic::AnalyzedProgram& program,
                              const ast::Statement& statement,
                              const ast::Formula& postcondition) override;
    ast::FormulaPtr calculateReturn(const semantic::AnalyzedProgram& program) override;
    ast::FormulaPtr definedness(const semantic::AnalyzedProgram& program,
                                const ast::Formula& formula) override;
};

} // namespace vfy::wp
