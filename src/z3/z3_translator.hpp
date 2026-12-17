#pragma once

#include "vfy/z3/types.hpp"

#include <unordered_map>
#include <z3++.h>

namespace vfy::solver {

class Z3Translator {
public:
    explicit Z3Translator(z3::context& context) : context_(context) {}
    z3::expr translate(const ast::FormulaPtr& formula);
    Counterexample counterexample(std::size_t vc_id, const z3::expr& condition, const z3::model& model) const;

private:
    // A rational is a pair of integers. A polynomial is a pair of Int arrays
    // whose observable indices are limited by its VFY type and Def.
    using Pair = std::pair<z3::expr, z3::expr>;
    using Encoded = std::variant<z3::expr, Pair>;

    struct FreeSymbol {
        std::string name;
        ast::Type type;
        Encoded encoding;
    };

    Encoded expression(const ast::ExpressionPtr& node);
    Encoded variable(ast::SymbolId id, const std::string& name, const ast::Type& type);

    z3::expr integer(const ast::ExpressionPtr& value);
    Pair rational(const ast::ExpressionPtr& value);
    Pair polynomial(const ast::ExpressionPtr& value);
    z3::expr comparison(const ast::Comparison& node);
    z3::expr quantify(const ast::ForAllFormula& node);

    z3::context& context_;
    std::unordered_map<ast::SymbolId, FreeSymbol> free_symbols_;
    std::unordered_map<ast::SymbolId, z3::expr> bound_symbols_;
    std::unordered_map<const ast::Expression*, Encoded> expressions_;
    std::unordered_map<const ast::Formula*, z3::expr> formulas_;
};

} // namespace vfy::solver
