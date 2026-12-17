// Из модуля Никитин.
#pragma once

#include "vfy/ast/ast.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace vfy::semantic
{

    using ast::SymbolId;

    enum class SemanticTypeKind
    {
        Int,
        Rat,
        Poly,
        Error
    };

    struct SemanticType
    {
        SemanticTypeKind kind{SemanticTypeKind::Error};
        std::string poly_degree;

        static SemanticType make_int() { return SemanticType{SemanticTypeKind::Int, {}}; }
        static SemanticType make_rat() { return SemanticType{SemanticTypeKind::Rat, {}}; }
        static SemanticType make_poly(std::string degree)
        {
            return SemanticType{SemanticTypeKind::Poly, std::move(degree)};
        }
        static SemanticType make_error() { return SemanticType{SemanticTypeKind::Error, {}}; }

        bool is_error() const noexcept { return kind == SemanticTypeKind::Error; }
        bool is_int() const noexcept { return kind == SemanticTypeKind::Int; }
        bool is_rat() const noexcept { return kind == SemanticTypeKind::Rat; }
        bool is_poly() const noexcept { return kind == SemanticTypeKind::Poly; }

        bool operator==(const SemanticType& other) const noexcept
        {
            if (kind != other.kind)
            {
                return false;
            }
            if (kind == SemanticTypeKind::Poly)
            {
                return poly_degree == other.poly_degree;
            }
            return true;
        }

        bool operator!=(const SemanticType& other) const noexcept { return !(*this == other); }

        std::string to_string() const
        {
            switch (kind)
            {
                case SemanticTypeKind::Int: return "int";
                case SemanticTypeKind::Rat: return "rat";
                case SemanticTypeKind::Poly: return "poly[" + poly_degree + "]";
                case SemanticTypeKind::Error: return "<error>";
            }
            return "<unknown>";
        }
    };

    enum class SymbolKind
    {
        Parameter,
        LocalVariable,
        Result,
        QuantifiedVariable
    };

    struct Symbol
    {
        SymbolId id{0};
        std::string name;
        SemanticType type;
        SymbolKind kind{SymbolKind::LocalVariable};
        SourceLocation declaration_location{};
    };

    struct AnalyzedProgram
    {
        ast::Program program;
        std::vector<Symbol> symbols;

        std::vector<SymbolId> parameter_symbols;
        std::vector<SymbolId> local_symbols;
        SymbolId result_symbol_id{0};

        std::unordered_map<const ast::Expression*, SemanticType> expression_types;
        std::unordered_map<const ast::Expression*, SymbolId> expression_symbols;
        std::unordered_map<const ast::VariableReference*, SymbolId> assignment_target_symbols;
    };

    enum class SemanticErrorCode
    {
        UndefinedName,
        DuplicateName,
        ForbiddenAssignmentTarget,
        ResultOutsideEnsures,
        LocalInRequiresOrEnsures,
        TypeMismatch,
        InvalidOperatorTypes,
        InvalidBuiltinArguments,
        InvalidCoefficientIndex
    };

    std::string to_string(SemanticErrorCode code);

    struct SemanticDiagnostic
    {
        SemanticErrorCode code{SemanticErrorCode::UndefinedName};
        SourceSpan span{};
        std::string message;
        std::optional<std::string> symbol_name;
        std::optional<std::string> expected_type;
        std::optional<std::string> actual_type;
    };

    struct SemanticResult
    {
        std::optional<AnalyzedProgram> analyzed_program;
        std::vector<SemanticDiagnostic> diagnostics;

        bool ok() const noexcept { return analyzed_program.has_value() && diagnostics.empty(); }
    };

    class SemanticAnalyzer
    {
    public:
        SemanticResult analyze(const ast::Program& program);
    };

} // namespace vfy::semantic
