// Из модуля Дейнека.
#pragma once

#include "vfy/semantic/semantic_analyzer.hpp"

namespace vfy::verification {

// Contract for module #4. The analyzed program supplies types and symbol bindings
// for the original AST nodes passed to these operations.
class WpCalculator {
public:
    virtual ~WpCalculator() = default;

    virtual ast::FormulaPtr calculate(const semantic::AnalyzedProgram& program) = 0;
    virtual ast::FormulaPtr calculate(const semantic::AnalyzedProgram& program,
                                      const ast::Statement& statement,
                                      const ast::Formula& postcondition) = 0;

    // WP of the final return against ensures, including definedness of both.
    virtual ast::FormulaPtr calculateReturn(const semantic::AnalyzedProgram& program) = 0;

    // Return a BooleanLiteral(true) when there is no definedness obligation.
    virtual ast::FormulaPtr definedness(const semantic::AnalyzedProgram& program,
                                        const ast::Formula& formula) = 0;
};

} // namespace vfy::verification
