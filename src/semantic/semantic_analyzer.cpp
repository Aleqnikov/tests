// Из модуля Никитин.
#include "vfy/semantic/semantic_analyzer.hpp"

#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <utility>

namespace vfy::semantic
{

    std::string to_string(SemanticErrorCode code)
    {
        switch (code)
        {
            case SemanticErrorCode::UndefinedName: return "UndefinedName";
            case SemanticErrorCode::DuplicateName: return "DuplicateName";
            case SemanticErrorCode::ForbiddenAssignmentTarget: return "ForbiddenAssignmentTarget";
            case SemanticErrorCode::ResultOutsideEnsures: return "ResultOutsideEnsures";
            case SemanticErrorCode::LocalInRequiresOrEnsures: return "LocalInRequiresOrEnsures";
            case SemanticErrorCode::TypeMismatch: return "TypeMismatch";
            case SemanticErrorCode::InvalidOperatorTypes: return "InvalidOperatorTypes";
            case SemanticErrorCode::InvalidBuiltinArguments: return "InvalidBuiltinArguments";
            case SemanticErrorCode::InvalidCoefficientIndex: return "InvalidCoefficientIndex";
        }
        return "Unknown";
    }

    namespace
    {

        enum class NameContext
        {
            Requires,
            Ensures,
            Invariant,
            Condition,
            AssertAssume,
            LocalInitializer,
            BodyExprAndReturn
        };

        bool is_non_negative_decimal(const std::string& text)
        {
            return !text.empty() &&
                   std::all_of(text.begin(), text.end(), [](unsigned char ch) {
                       return std::isdigit(ch) != 0;
                   });
        }

        bool is_decimal_greater(const std::string& a, const std::string& b)
        {
            auto trim_zeros = [](const std::string& s) -> std::string {
                std::size_t pos = s.find_first_not_of('0');
                return pos == std::string::npos ? "0" : s.substr(pos);
            };
            std::string sa = trim_zeros(a);
            std::string sb = trim_zeros(b);
            if (sa.size() != sb.size())
            {
                return sa.size() > sb.size();
            }
            return sa > sb;
        }

        SemanticType convert_ast_type(const ast::Type& t, bool& valid)
        {
            valid = true;
            switch (t.kind)
            {
                case ast::TypeKind::Int:
                    return SemanticType::make_int();
                case ast::TypeKind::Rat:
                    return SemanticType::make_rat();
                case ast::TypeKind::Poly:
                    if (!is_non_negative_decimal(t.degree))
                    {
                        valid = false;
                        return SemanticType::make_error();
                    }
                    return SemanticType::make_poly(t.degree);
            }
            valid = false;
            return SemanticType::make_error();
        }

        std::optional<std::pair<bool, std::string>> extract_int_literal(const ast::Expression& expr)
        {
            if (const auto* lit = std::get_if<ast::IntegerLiteral>(&expr.node))
            {
                if (is_non_negative_decimal(lit->value))
                {
                    return std::make_pair(false, lit->value);
                }
                return std::nullopt;
            }
            if (const auto* un = std::get_if<ast::UnaryExpression>(&expr.node))
            {
                if (un->operand)
                {
                    if (auto inner = extract_int_literal(*un->operand))
                    {
                        bool neg = (un->op == ast::UnaryOperator::Minus) ? !inner->first : inner->first;
                        return std::make_pair(neg, inner->second);
                    }
                }
            }
            return std::nullopt;
        }

        class AnalyzerImpl
        {
        public:
            SemanticResult run(const ast::Program& input_program)
            {
                analyzed_.program = input_program;
                ast::Program& fn = analyzed_.program;

                for (const auto& param : fn.parameters)
                {
                    bool type_ok = true;
                    SemanticType p_type = convert_ast_type(param.type, type_ok);
                    if (!type_ok)
                    {
                        emit_error(SemanticErrorCode::TypeMismatch, param.type.span,
                                   "Invalid poly[N] degree '" + param.type.degree + "'",
                                   param.name);
                    }

                    if (param.name == "result")
                    {
                        emit_error(SemanticErrorCode::DuplicateName, param.span,
                                   "Parameter cannot be named reserved identifier 'result'",
                                   param.name);
                        analyzed_.parameter_symbols.push_back(0);
                        continue;
                    }
                    if (param_map_.count(param.name) > 0)
                    {
                        emit_error(SemanticErrorCode::DuplicateName, param.span,
                                   "Duplicate parameter name '" + param.name + "'",
                                   param.name);
                        analyzed_.parameter_symbols.push_back(0);
                        continue;
                    }
                    SymbolId id = add_symbol(param.name, p_type, SymbolKind::Parameter, param.span.begin);
                    param_map_[param.name] = id;
                    analyzed_.parameter_symbols.push_back(id);
                }

                for (auto& decl : fn.local_variables)
                {
                    SemanticType init_type = SemanticType::make_error();
                    if (decl.initializer)
                    {
                        init_type = analyze_expr(decl.initializer, NameContext::LocalInitializer);
                    }

                    bool type_ok = true;
                    SemanticType decl_type = convert_ast_type(decl.type, type_ok);
                    if (!type_ok)
                    {
                        emit_error(SemanticErrorCode::TypeMismatch, decl.type.span,
                                   "Invalid poly[N] degree '" + decl.type.degree + "'",
                                   decl.name);
                    }

                    if (decl.name == "result")
                    {
                        emit_error(SemanticErrorCode::DuplicateName, decl.span,
                                   "Local variable cannot be named reserved identifier 'result'",
                                   decl.name);
                        analyzed_.local_symbols.push_back(0);
                        continue;
                    }
                    if (param_map_.count(decl.name) > 0 || local_map_.count(decl.name) > 0)
                    {
                        emit_error(SemanticErrorCode::DuplicateName, decl.span,
                                   "Duplicate variable declaration '" + decl.name + "'",
                                   decl.name);
                        analyzed_.local_symbols.push_back(0);
                        continue;
                    }

                    if (!init_type.is_error() && !decl_type.is_error() && init_type != decl_type)
                    {
                        emit_error(SemanticErrorCode::TypeMismatch, decl.span,
                                   "Initializer type '" + init_type.to_string() +
                                   "' does not match declared type '" + decl_type.to_string() + "'",
                                   decl.name, decl_type.to_string(), init_type.to_string());
                    }

                    SymbolId id = add_symbol(decl.name, decl_type, SymbolKind::LocalVariable, decl.span.begin);
                    local_map_[decl.name] = id;
                    analyzed_.local_symbols.push_back(id);
                }

                bool ret_type_ok = true;
                return_type_ = convert_ast_type(fn.return_type, ret_type_ok);
                if (!ret_type_ok)
                {
                    emit_error(SemanticErrorCode::TypeMismatch, fn.return_type.span,
                               "Invalid return poly[N] degree '" + fn.return_type.degree + "'");
                }
                analyzed_.result_symbol_id =
                        add_symbol("result", return_type_, SymbolKind::Result, fn.span.begin);

                analyze_formula(fn.requires_formula, NameContext::Requires);
                analyze_formula(fn.ensures, NameContext::Ensures);

                for (auto& stmt : fn.statements)
                {
                    if (stmt)
                    {
                        analyze_statement(stmt);
                    }
                }

                if (fn.return_statement.value)
                {
                    SemanticType val_type =
                            analyze_expr(fn.return_statement.value, NameContext::BodyExprAndReturn);
                    if (!val_type.is_error() && !return_type_.is_error() && val_type != return_type_)
                    {
                        emit_error(SemanticErrorCode::TypeMismatch, fn.return_statement.span,
                                   "Return expression type '" + val_type.to_string() +
                                   "' does not match function return type '" + return_type_.to_string() + "'",
                                   std::nullopt, return_type_.to_string(), val_type.to_string());
                    }
                }

                SemanticResult result;
                if (diagnostics_.empty())
                {
                    result.analyzed_program = std::move(analyzed_);
                }
                else
                {
                    result.diagnostics = std::move(diagnostics_);
                }
                return result;
            }

        private:
            SymbolId next_symbol_id_{1};
            AnalyzedProgram analyzed_;
            std::unordered_map<std::string, SymbolId> param_map_;
            std::unordered_map<std::string, SymbolId> local_map_;
            std::vector<std::unordered_map<std::string, SymbolId>> quantifier_scopes_;
            SemanticType return_type_{SemanticType::make_error()};
            std::vector<SemanticDiagnostic> diagnostics_;

            SymbolId add_symbol(const std::string& name, SemanticType type, SymbolKind kind, SourceLocation loc)
            {
                SymbolId id = next_symbol_id_++;
                analyzed_.symbols.push_back(Symbol{id, name, std::move(type), kind, loc});
                return id;
            }

            const Symbol& get_symbol(SymbolId id) const
            {
                return analyzed_.symbols[id - 1];
            }

            void emit_error(SemanticErrorCode code,
                            SourceSpan span,
                            const std::string& message,
                            std::optional<std::string> symbol_name = std::nullopt,
                            std::optional<std::string> expected_type = std::nullopt,
                            std::optional<std::string> actual_type = std::nullopt)
            {
                diagnostics_.push_back(SemanticDiagnostic{
                        code,
                        span,
                        message,
                        std::move(symbol_name),
                        std::move(expected_type),
                        std::move(actual_type)
                });
            }

            std::optional<SymbolId> lookup_quantifier(const std::string& name) const
            {
                for (auto it = quantifier_scopes_.rbegin(); it != quantifier_scopes_.rend(); ++it)
                {
                    auto found = it->find(name);
                    if (found != it->end())
                    {
                        return found->second;
                    }
                }
                return std::nullopt;
            }

            std::optional<SymbolId> resolve_name(const std::string& name, NameContext ctx, SourceSpan span)
            {
                if (auto q_id = lookup_quantifier(name))
                {
                    return q_id;
                }

                if (name == "result")
                {
                    if (ctx == NameContext::Ensures)
                    {
                        return analyzed_.result_symbol_id;
                    }
                    emit_error(SemanticErrorCode::ResultOutsideEnsures, span,
                               "'result' can only be used inside 'ensures' clauses",
                               "result");
                    return std::nullopt;
                }

                if (auto p_it = param_map_.find(name); p_it != param_map_.end())
                {
                    return p_it->second;
                }

                if (auto l_it = local_map_.find(name); l_it != local_map_.end())
                {
                    if (ctx == NameContext::Requires || ctx == NameContext::Ensures)
                    {
                        emit_error(SemanticErrorCode::LocalInRequiresOrEnsures, span,
                                   "Local variable '" + name + "' cannot be referenced in requires/ensures",
                                   name);
                        return std::nullopt;
                    }
                    return l_it->second;
                }

                emit_error(SemanticErrorCode::UndefinedName, span,
                           "Undefined or inaccessible identifier '" + name + "'",
                           name);
                return std::nullopt;
            }

            void analyze_statement(ast::StatementPtr& statement)
            {
                // Detach each occurrence before adding semantic information.
                statement = std::make_shared<ast::Statement>(*statement);
                auto& stmt = *statement;
                std::visit([&](auto& node) {
                    using T = std::decay_t<decltype(node)>;
                    if constexpr (std::is_same_v<T, ast::Assignment>)
                    {
                        analyze_assignment(node, stmt.span);
                    }
                    else if constexpr (std::is_same_v<T, ast::IfStatement>)
                    {
                        analyze_formula(node.condition, NameContext::Condition);
                        for (auto& s : node.then_block.statements)
                        {
                            if (s) analyze_statement(s);
                        }
                        for (auto& s : node.else_block.statements)
                        {
                            if (s) analyze_statement(s);
                        }
                    }
                    else if constexpr (std::is_same_v<T, ast::WhileStatement>)
                    {
                        analyze_formula(node.condition, NameContext::Condition);
                        analyze_formula(node.invariant, NameContext::Invariant);
                        for (auto& s : node.body.statements)
                        {
                            if (s) analyze_statement(s);
                        }
                    }
                    else if constexpr (std::is_same_v<T, ast::AssertStatement>)
                    {
                        analyze_formula(node.condition, NameContext::AssertAssume);
                    }
                    else if constexpr (std::is_same_v<T, ast::AssumeStatement>)
                    {
                        analyze_formula(node.condition, NameContext::AssertAssume);
                    }
                }, stmt.node);
            }

            void analyze_assignment(ast::Assignment& assign, SourceSpan span)
            {
                SemanticType rhs_type = SemanticType::make_error();
                if (assign.value)
                {
                    rhs_type = analyze_expr(assign.value, NameContext::BodyExprAndReturn);
                }

                const std::string& target_name = assign.target.name;
                if (target_name == "result")
                {
                    emit_error(SemanticErrorCode::ForbiddenAssignmentTarget, assign.target.span,
                               "Cannot assign to special identifier 'result'",
                               "result");
                    return;
                }

                if (auto l_it = local_map_.find(target_name); l_it != local_map_.end())
                {
                    const Symbol& sym = get_symbol(l_it->second);
                    assign.target.symbol = sym.id;
                    analyzed_.assignment_target_symbols[&assign.target] = sym.id;

                    if (!rhs_type.is_error() && !sym.type.is_error() && rhs_type != sym.type)
                    {
                        emit_error(SemanticErrorCode::TypeMismatch, span,
                                   "Cannot assign value of type '" + rhs_type.to_string() +
                                   "' to variable '" + target_name + "' of type '" + sym.type.to_string() + "'",
                                   target_name, sym.type.to_string(), rhs_type.to_string());
                    }
                    return;
                }

                if (param_map_.count(target_name) > 0)
                {
                    emit_error(SemanticErrorCode::ForbiddenAssignmentTarget, assign.target.span,
                               "Cannot assign to read-only parameter '" + target_name + "'",
                               target_name);
                    return;
                }

                emit_error(SemanticErrorCode::UndefinedName, assign.target.span,
                           "Undefined assignment target '" + target_name + "'",
                           target_name);
            }

            void analyze_formula(ast::FormulaPtr& formula, NameContext ctx)
            {
                formula = std::make_shared<ast::Formula>(*formula);
                analyze_formula(*formula, ctx);
            }

            void analyze_formula(ast::Formula& formula, NameContext ctx)
            {
                std::visit([&](auto& node) {
                    using T = std::decay_t<decltype(node)>;
                    if constexpr (std::is_same_v<T, ast::BooleanLiteral>)
                    {
                    }
                    else if constexpr (std::is_same_v<T, ast::Comparison>)
                    {
                        SemanticType lhs_type = node.left ? analyze_expr(node.left, ctx) : SemanticType::make_error();
                        SemanticType rhs_type = node.right ? analyze_expr(node.right, ctx) : SemanticType::make_error();

                        if (lhs_type.is_error() || rhs_type.is_error())
                        {
                            return;
                        }

                        if (lhs_type.is_poly() || rhs_type.is_poly())
                        {
                            emit_error(SemanticErrorCode::InvalidOperatorTypes, formula.span,
                                       "Comparison operators are not supported for poly[N] types",
                                       std::nullopt, "int or rat",
                                       lhs_type.to_string() + " and " + rhs_type.to_string());
                            return;
                        }

                        if (lhs_type != rhs_type)
                        {
                            emit_error(SemanticErrorCode::InvalidOperatorTypes, formula.span,
                                       "Comparison operands must have matching types (got '" +
                                       lhs_type.to_string() + "' and '" + rhs_type.to_string() + "')",
                                       std::nullopt, lhs_type.to_string(), rhs_type.to_string());
                        }
                    }
                    else if constexpr (std::is_same_v<T, ast::NotFormula>)
                    {
                        if (node.operand) analyze_formula(node.operand, ctx);
                    }
                    else if constexpr (std::is_same_v<T, ast::AndFormula> ||
                                       std::is_same_v<T, ast::OrFormula> ||
                                       std::is_same_v<T, ast::ImpliesFormula>)
                    {
                        if (node.left) analyze_formula(node.left, ctx);
                        if (node.right) analyze_formula(node.right, ctx);
                    }
                    else if constexpr (std::is_same_v<T, ast::ForAllFormula>)
                    {
                        SymbolId q_id = add_symbol(node.variable, SemanticType::make_int(),
                                                   SymbolKind::QuantifiedVariable, formula.span.begin);
                        node.symbol = q_id;

                        quantifier_scopes_.emplace_back();
                        quantifier_scopes_.back()[node.variable] = q_id;

                        if (node.body)
                        {
                            analyze_formula(node.body, ctx);
                        }

                        quantifier_scopes_.pop_back();
                    }
                }, formula.node);
            }

            SemanticType analyze_expr(ast::ExpressionPtr& expression, NameContext ctx)
            {
                expression = std::make_shared<ast::Expression>(*expression);
                auto& expr = *expression;
                SemanticType result = SemanticType::make_error();
                std::visit([&](auto& node) {
                    using T = std::decay_t<decltype(node)>;
                    if constexpr (std::is_same_v<T, ast::IntegerLiteral>)
                    {
                        result = SemanticType::make_int();
                    }
                    else if constexpr (std::is_same_v<T, ast::VariableReference>)
                    {
                        if (auto id_opt = resolve_name(node.name, ctx, node.span))
                        {
                            node.symbol = *id_opt;
                            analyzed_.expression_symbols[&expr] = *id_opt;
                            result = get_symbol(*id_opt).type;
                        }
                    }
                    else if constexpr (std::is_same_v<T, ast::ResultReference>)
                    {
                        if (auto id_opt = resolve_name("result", ctx, expr.span))
                        {
                            node.symbol = *id_opt;
                            analyzed_.expression_symbols[&expr] = *id_opt;
                            result = get_symbol(*id_opt).type;
                        }
                    }
                    else if constexpr (std::is_same_v<T, ast::UnaryExpression>)
                    {
                        SemanticType op_type = node.operand ? analyze_expr(node.operand, ctx) : SemanticType::make_error();
                        if (!op_type.is_error())
                        {
                            if (op_type.is_int() || op_type.is_rat())
                            {
                                result = op_type;
                            }
                            else
                            {
                                emit_error(SemanticErrorCode::InvalidOperatorTypes, expr.span,
                                           "Unary operator requires 'int' or 'rat', got '" + op_type.to_string() + "'",
                                           std::nullopt, "int or rat", op_type.to_string());
                            }
                        }
                    }
                    else if constexpr (std::is_same_v<T, ast::BinaryExpression>)
                    {
                        result = analyze_binary_expr(node, expr.span, ctx);
                    }
                    else if constexpr (std::is_same_v<T, ast::RatConstructor>)
                    {
                        SemanticType num_t = node.numerator ? analyze_expr(node.numerator, ctx) : SemanticType::make_error();
                        SemanticType den_t = node.denominator ? analyze_expr(node.denominator, ctx) : SemanticType::make_error();
                        if (!num_t.is_error() && !den_t.is_error())
                        {
                            if (!num_t.is_int() || !den_t.is_int())
                            {
                                emit_error(SemanticErrorCode::InvalidBuiltinArguments, expr.span,
                                           "Builtin 'rat' expects (int, int), got (" +
                                           num_t.to_string() + ", " + den_t.to_string() + ")",
                                           "rat", "(int, int)", num_t.to_string() + ", " + den_t.to_string());
                            }
                            else
                            {
                                result = SemanticType::make_rat();
                            }
                        }
                    }
                    else if constexpr (std::is_same_v<T, ast::BuiltinCall>)
                    {
                        result = analyze_builtin_call(node, expr.span, ctx);
                    }
                }, expr.node);

                if (result.is_int()) expr.type = ast::Type{ast::TypeKind::Int, {}, expr.span};
                if (result.is_rat()) expr.type = ast::Type{ast::TypeKind::Rat, {}, expr.span};
                if (result.is_poly()) expr.type = ast::Type{ast::TypeKind::Poly, result.poly_degree, expr.span};
                analyzed_.expression_types[&expr] = result;
                return result;
            }

            SemanticType analyze_binary_expr(ast::BinaryExpression& bin, SourceSpan span, NameContext ctx)
            {
                SemanticType lhs = bin.left ? analyze_expr(bin.left, ctx) : SemanticType::make_error();
                SemanticType rhs = bin.right ? analyze_expr(bin.right, ctx) : SemanticType::make_error();

                if (lhs.is_error() || rhs.is_error())
                {
                    return SemanticType::make_error();
                }

                switch (bin.op)
                {
                    case ast::BinaryOperator::Add:
                    case ast::BinaryOperator::Subtract:
                        if ((lhs.is_int() && rhs.is_int()) || (lhs.is_rat() && rhs.is_rat()))
                        {
                            return lhs;
                        }
                        emit_error(SemanticErrorCode::InvalidOperatorTypes, span,
                                   "Operators '+' and '-' require matching 'int' or 'rat' operands, got '" +
                                   lhs.to_string() + "' and '" + rhs.to_string() + "'",
                                   std::nullopt, "matching int/int or rat/rat",
                                   lhs.to_string() + ", " + rhs.to_string());
                        return SemanticType::make_error();

                    case ast::BinaryOperator::Multiply:
                        if (lhs.is_int() && rhs.is_int()) return SemanticType::make_int();
                        if ((lhs.is_rat() && rhs.is_rat()) ||
                            (lhs.is_int() && rhs.is_rat()) ||
                            (lhs.is_rat() && rhs.is_int()))
                        {
                            return SemanticType::make_rat();
                        }
                        emit_error(SemanticErrorCode::InvalidOperatorTypes, span,
                                   "Operator '*' does not support operands of types '" +
                                   lhs.to_string() + "' and '" + rhs.to_string() + "'",
                                   std::nullopt, "int or rat", lhs.to_string() + ", " + rhs.to_string());
                        return SemanticType::make_error();

                    case ast::BinaryOperator::Divide:
                        if (lhs.is_rat() && rhs.is_rat()) return SemanticType::make_rat();
                        emit_error(SemanticErrorCode::InvalidOperatorTypes, span,
                                   "Operator '/' requires 'rat' operands, got '" +
                                   lhs.to_string() + "' and '" + rhs.to_string() + "'",
                                   std::nullopt, "rat / rat", lhs.to_string() + ", " + rhs.to_string());
                        return SemanticType::make_error();

                    case ast::BinaryOperator::IntegerDivide:
                    case ast::BinaryOperator::Modulo:
                        if (lhs.is_int() && rhs.is_int()) return SemanticType::make_int();
                        emit_error(SemanticErrorCode::InvalidOperatorTypes, span,
                                   "Operators 'div' and '%' require 'int' operands, got '" +
                                   lhs.to_string() + "' and '" + rhs.to_string() + "'",
                                   std::nullopt, "int, int", lhs.to_string() + ", " + rhs.to_string());
                        return SemanticType::make_error();
                }
                return SemanticType::make_error();
            }

            SemanticType analyze_builtin_call(ast::BuiltinCall& call, SourceSpan span, NameContext ctx)
            {
                std::vector<SemanticType> arg_types;
                arg_types.reserve(call.arguments.size());
                bool has_error_arg = false;
                for (auto& arg : call.arguments)
                {
                    SemanticType t = arg ? analyze_expr(arg, ctx) : SemanticType::make_error();
                    if (t.is_error()) has_error_arg = true;
                    arg_types.push_back(t);
                }

                switch (call.function)
                {
                    case ast::BuiltinFunction::Abs:
                        if (call.arguments.size() != 1)
                        {
                            emit_error(SemanticErrorCode::InvalidBuiltinArguments, span,
                                       "Builtin 'abs' expects 1 argument", "abs");
                            return SemanticType::make_error();
                        }
                        if (has_error_arg) return SemanticType::make_error();
                        if (!arg_types[0].is_int())
                        {
                            emit_error(SemanticErrorCode::InvalidBuiltinArguments, span,
                                       "Builtin 'abs' expects 'int', got '" + arg_types[0].to_string() + "'",
                                       "abs", "int", arg_types[0].to_string());
                            return SemanticType::make_error();
                        }
                        return SemanticType::make_int();

                    case ast::BuiltinFunction::Num:
                    case ast::BuiltinFunction::Den:
                    {
                        std::string fname = (call.function == ast::BuiltinFunction::Num) ? "num" : "den";
                        if (call.arguments.size() != 1)
                        {
                            emit_error(SemanticErrorCode::InvalidBuiltinArguments, span,
                                       "Builtin '" + fname + "' expects 1 argument", fname);
                            return SemanticType::make_error();
                        }
                        if (has_error_arg) return SemanticType::make_error();
                        if (!arg_types[0].is_rat())
                        {
                            emit_error(SemanticErrorCode::InvalidBuiltinArguments, span,
                                       "Builtin '" + fname + "' expects 'rat', got '" + arg_types[0].to_string() + "'",
                                       fname, "rat", arg_types[0].to_string());
                            return SemanticType::make_error();
                        }
                        return SemanticType::make_int();
                    }

                    case ast::BuiltinFunction::ZeroPoly:
                    {
                        if (call.arguments.size() != 1)
                        {
                            emit_error(SemanticErrorCode::InvalidBuiltinArguments, span,
                                       "Builtin 'zero_poly' expects 1 argument", "zero_poly");
                            return SemanticType::make_error();
                        }
                        if (has_error_arg) return SemanticType::make_error();
                        auto lit = extract_int_literal(*call.arguments[0]);
                        if (!lit || lit->first)
                        {
                            emit_error(SemanticErrorCode::InvalidBuiltinArguments, span,
                                       "Builtin 'zero_poly' requires a non-negative integer literal",
                                       "zero_poly", "non-negative integer literal", arg_types[0].to_string());
                            return SemanticType::make_error();
                        }
                        return SemanticType::make_poly(lit->second);
                    }

                    case ast::BuiltinFunction::Size:
                        if (call.arguments.size() != 1)
                        {
                            emit_error(SemanticErrorCode::InvalidBuiltinArguments, span,
                                       "Builtin 'size' expects 1 argument", "size");
                            return SemanticType::make_error();
                        }
                        if (has_error_arg) return SemanticType::make_error();
                        if (!arg_types[0].is_poly())
                        {
                            emit_error(SemanticErrorCode::InvalidBuiltinArguments, span,
                                       "Builtin 'size' expects 'poly[N]', got '" + arg_types[0].to_string() + "'",
                                       "size", "poly[N]", arg_types[0].to_string());
                            return SemanticType::make_error();
                        }
                        return SemanticType::make_int();

                    case ast::BuiltinFunction::Coeff:
                        if (call.arguments.size() != 2)
                        {
                            emit_error(SemanticErrorCode::InvalidBuiltinArguments, span,
                                       "Builtin 'coeff' expects 2 arguments", "coeff");
                            return SemanticType::make_error();
                        }
                        if (has_error_arg) return SemanticType::make_error();
                        if (!arg_types[0].is_poly() || !arg_types[1].is_int())
                        {
                            emit_error(SemanticErrorCode::InvalidBuiltinArguments, span,
                                       "Builtin 'coeff' expects (poly[N], int)", "coeff",
                                       "(poly[N], int)", arg_types[0].to_string() + ", " + arg_types[1].to_string());
                            return SemanticType::make_error();
                        }
                        check_literal_coeff_index(*call.arguments[1], arg_types[0].poly_degree);
                        return SemanticType::make_rat();

                    case ast::BuiltinFunction::SetCoeff:
                        if (call.arguments.size() != 3)
                        {
                            emit_error(SemanticErrorCode::InvalidBuiltinArguments, span,
                                       "Builtin 'set_coeff' expects 3 arguments", "set_coeff");
                            return SemanticType::make_error();
                        }
                        if (has_error_arg) return SemanticType::make_error();
                        if (!arg_types[0].is_poly() || !arg_types[1].is_int() || !arg_types[2].is_rat())
                        {
                            emit_error(SemanticErrorCode::InvalidBuiltinArguments, span,
                                       "Builtin 'set_coeff' expects (poly[N], int, rat)", "set_coeff",
                                       "(poly[N], int, rat)",
                                       arg_types[0].to_string() + ", " + arg_types[1].to_string() + ", " + arg_types[2].to_string());
                            return SemanticType::make_error();
                        }
                        check_literal_coeff_index(*call.arguments[1], arg_types[0].poly_degree);
                        return arg_types[0];
                }
                return SemanticType::make_error();
            }

            void check_literal_coeff_index(const ast::Expression& index_expr, const std::string& poly_n)
            {
                if (auto lit = extract_int_literal(index_expr))
                {
                    bool out_of_range = lit->first || is_decimal_greater(lit->second, poly_n);
                    if (out_of_range)
                    {
                        std::string idx_str = (lit->first ? "-" : "") + lit->second;
                        emit_error(SemanticErrorCode::InvalidCoefficientIndex, index_expr.span,
                                   "Coefficient index " + idx_str + " is out of range [0.." + poly_n + "]");
                    }
                }
            }
        };

    } // namespace

    SemanticResult SemanticAnalyzer::analyze(const ast::Program& program)
    {
        AnalyzerImpl impl;
        return impl.run(program);
    }

} // namespace vfy::semantic
