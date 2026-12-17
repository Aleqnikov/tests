// Кодирование рациональных чисел и полиномов из модуля Чечулина.
#include "z3_translator.hpp"

#include <algorithm>
#include <charconv>
#include <stdexcept>

namespace vfy::solver {
namespace {

using namespace ast;

template<class... Visitors>
struct Overload : Visitors... {
    using Visitors::operator()...;
};

z3::expr magnitude(const z3::expr& value)
{
    return z3::ite(value >= 0, value, -value);
}

std::string numeral(const z3::model& model, const z3::expr& value)
{
    std::string decimal;
    if (!model.eval(value, true).simplify().is_numeral(decimal)) {
        throw std::runtime_error("Z3 не вернул точное целое в модели");
    }
    return decimal;
}

} // namespace

z3::expr Z3Translator::translate(const FormulaPtr& formula)
{
    if (!formula) throw std::runtime_error("Пустая формула VC");
    if (const auto it = formulas_.find(formula.get()); it != formulas_.end()) return it->second;
    auto result = std::visit(Overload{
        [&](const BooleanLiteral& b) { return context_.bool_val(b.value); },
        [&](const Comparison& c) { return comparison(c); },
        [&](const NotFormula& n) { return !translate(n.operand); },
        [&](const AndFormula& b) { return translate(b.left) && translate(b.right); },
        [&](const OrFormula& b) { return translate(b.left) || translate(b.right); },
        [&](const ImpliesFormula& b) { return z3::implies(translate(b.left), translate(b.right)); },
        [&](const ForAllFormula& q) { return quantify(q); }
    }, formula->node);
    formulas_.emplace(formula.get(), result);
    return result;
}

z3::expr Z3Translator::quantify(const ForAllFormula& node)
{
    if (!node.symbol) throw std::runtime_error("Не задан SymbolId квантора");
    // Each declaration has a unique id. Copies of a binder created by WP
    // reuse its constant, so cached subexpressions still refer to that binder.
    auto name = "$q" + std::to_string(node.symbol) + "_" + node.variable;
    auto bound = context_.int_const(name.c_str());
    const auto [_, inserted] = bound_symbols_.emplace(node.symbol, bound);
    if (!inserted) throw std::runtime_error("Повторное связывание SymbolId в кванторе");
    auto body = translate(node.body);
    bound_symbols_.erase(node.symbol);
    return z3::forall(bound, body);
}

z3::expr Z3Translator::comparison(const Comparison& node)
{
    if (!node.left || !node.right || !node.left->type || !node.right->type ||
        node.left->type->kind != node.right->type->kind ||
        node.left->type->kind == TypeKind::Poly) {
        throw std::runtime_error("Несовместимые типы в сравнении");
    }
    const auto [left, right] = [&]() -> Pair {
        if (node.left->type->kind == TypeKind::Int) return {integer(node.left), integer(node.right)};
        auto [ln, ld] = rational(node.left);
        auto [rn, rd] = rational(node.right);
        return {ln * rd, rn * ld};
    }();

    switch (node.op) {
        case ComparisonOperator::Equal: return left == right;
        case ComparisonOperator::NotEqual: return left != right;
        case ComparisonOperator::Less: return left < right;
        case ComparisonOperator::LessEqual: return left <= right;
        case ComparisonOperator::Greater: return left > right;
        case ComparisonOperator::GreaterEqual: return left >= right;
    }
    throw std::runtime_error("Неизвестная операция сравнения");
}

Z3Translator::Encoded Z3Translator::variable(SymbolId id, const std::string& name, const Type& type)
{
    if (!id) throw std::runtime_error("Не задан SymbolId для " + name);
    if (const auto it = bound_symbols_.find(id); it != bound_symbols_.end()) return it->second;
    if (const auto it = free_symbols_.find(id); it != free_symbols_.end()) return it->second.encoding;
    const auto base = "$v" + std::to_string(id) + "_" + name;
    Encoded encoding = [&]() -> Encoded {
        if (type.kind == TypeKind::Int) return context_.int_const(base.c_str());
        const auto sort = type.kind == TypeKind::Rat ? context_.int_sort()
            : context_.array_sort(context_.int_sort(), context_.int_sort());
        return Pair{context_.constant((base + "_num").c_str(), sort),
                    context_.constant((base + "_den").c_str(), sort)};
    }();
    free_symbols_.emplace(id, FreeSymbol{name, type, encoding});
    return encoding;
}

Z3Translator::Encoded Z3Translator::expression(const ExpressionPtr& input)
{
    if (!input || !input->type) throw std::runtime_error("Нет типизированного выражения для Z3");
    if (const auto it = expressions_.find(input.get()); it != expressions_.end()) return it->second;
    const auto& type = *input->type;
    auto value = std::visit(Overload{
        [&](const IntegerLiteral& n) -> Encoded {
            return context_.int_val(n.value.c_str());
        },
        [&](const VariableReference& v) { return variable(v.symbol, v.name, type); },
        [&](const ResultReference&) -> Encoded {
            throw std::runtime_error("result должен быть подставлен до трансляции");
        },
        [&](const UnaryExpression& u) -> Encoded {
            if (u.op == UnaryOperator::Plus) return expression(u.operand);
            if (type.kind == TypeKind::Int) return -integer(u.operand);
            auto [n, d] = rational(u.operand);
            return Pair{-n, d};
        },
        [&](const BinaryExpression& b) -> Encoded {
            if (type.kind == TypeKind::Int) {
                auto left = integer(b.left);
                auto right = integer(b.right);
                switch (b.op) {
                    case BinaryOperator::Add: return left + right;
                    case BinaryOperator::Subtract: return left - right;
                    case BinaryOperator::Multiply: return left * right;
                    case BinaryOperator::IntegerDivide: return left / right;
                    case BinaryOperator::Modulo: return z3::mod(left, right);
                    default: throw std::runtime_error("Неверная операция над int");
                }
            }
            auto [ln, ld] = rational(b.left);
            auto [rn, rd] = rational(b.right);
            switch (b.op) {
                case BinaryOperator::Add: return Pair{ln * rd + rn * ld, ld * rd};
                case BinaryOperator::Subtract: return Pair{ln * rd - rn * ld, ld * rd};
                case BinaryOperator::Multiply: return Pair{ln * rn, ld * rd};
                case BinaryOperator::Divide: {
                    auto n = ln * rd;
                    return Pair{z3::ite(rn > 0, n, -n), ld * magnitude(rn)};
                }
                default: throw std::runtime_error("Неверная операция над rat");
            }
        },
        [&](const RatConstructor& r) -> Encoded {
            auto n = integer(r.numerator);
            auto d = integer(r.denominator);
            return Pair{z3::ite(d > 0, n, -n), magnitude(d)};
        },
        [&](const BuiltinCall& b) -> Encoded {
            const auto& arg = b.arguments.at(0);
            switch (b.function) {
                case BuiltinFunction::Abs: return magnitude(integer(arg));
                case BuiltinFunction::Num: return rational(arg).first;
                case BuiltinFunction::Den: return rational(arg).second;
                case BuiltinFunction::Size:
                    return context_.int_val(arg->type.value().degree.c_str()) + 1;
                case BuiltinFunction::ZeroPoly: {
                    auto zeros = z3::const_array(context_.int_sort(), context_.int_val(0));
                    return Pair{zeros, zeros};
                }
                case BuiltinFunction::Coeff: {
                    auto [n, d] = polynomial(arg);
                    auto index = integer(b.arguments.at(1));
                    return Pair{z3::select(n, index), magnitude(z3::select(d, index)) + 1};
                }
                case BuiltinFunction::SetCoeff: {
                    auto [n, d] = polynomial(arg);
                    auto index = integer(b.arguments.at(1));
                    auto [cn, cd] = rational(b.arguments.at(2));
                    // Decode raw denominators as abs(raw)+1, covering exactly
                    // the positive integers without a quantified axiom.
                    return Pair{z3::store(n, index, cn), z3::store(d, index, cd - 1)};
                }
            }
            throw std::runtime_error("Неизвестная встроенная функция");
        }
    }, input->node);
    expressions_.emplace(input.get(), value);
    return value;
}

z3::expr Z3Translator::integer(const ExpressionPtr& value)
{
    return std::get<z3::expr>(expression(value));
}

Z3Translator::Pair Z3Translator::rational(const ExpressionPtr& value)
{
    auto encoded = expression(value);
    if (const auto* integer_value = std::get_if<z3::expr>(&encoded)) {
        // Semantic analysis only permits int-to-rat promotion for mixed multiplication.
        return {*integer_value, context_.int_val(1)};
    }
    return std::get<Pair>(encoded);
}

Z3Translator::Pair Z3Translator::polynomial(const ExpressionPtr& value)
{
    return std::get<Pair>(expression(value));
}

Counterexample Z3Translator::counterexample(std::size_t vc_id, const z3::expr& condition,
                                           const z3::model& model) const
{
    Counterexample output{vc_id, {}, condition.to_string(), {}};
    constexpr std::size_t max_printed_degree = 4095;
    for (const auto& [id, symbol] : free_symbols_) {
        if (const auto* i = std::get_if<z3::expr>(&symbol.encoding)) {
            if (model.has_interp(i->decl())) {
                output.values.push_back({id, symbol.name, symbol.type, IntegerValue{numeral(model, *i)}});
            }
            continue;
        }
        const auto& [n, d] = std::get<Pair>(symbol.encoding);
        const bool has_n = model.has_interp(n.decl());
        const bool has_d = model.has_interp(d.decl());
        if (!has_n && !has_d) continue;

        if (symbol.type.kind == TypeKind::Rat) {
            output.values.push_back({id, symbol.name, symbol.type,
                                     RationalValue{numeral(model, n), numeral(model, d)}});
        } else {
            const auto& text = symbol.type.degree;
            std::size_t degree{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), degree);
            if (error != std::errc{} || end != text.data() + text.size() || degree > max_printed_degree) {
                output.notes.push_back(symbol.name + ": модель полинома в виде массивов Z3, числители " +
                                       model.eval(n, true).to_string() + ", знаменатели abs(raw)+1, raw " +
                                       model.eval(d, true).to_string());
            } else {
                PolynomialValue poly;
                poly.coefficients.reserve(degree + 1);
                for (std::size_t k = 0; k <= degree; ++k) {
                    auto index = context_.int_val(static_cast<unsigned>(k));
                    poly.coefficients.push_back({numeral(model, z3::select(n, index)),
                                                 numeral(model, magnitude(z3::select(d, index)) + 1)});
                }
                output.values.push_back({id, symbol.name, symbol.type, std::move(poly)});
            }
        }
        if (!has_n || !has_d) {
            output.notes.push_back(symbol.name + ": Z3 дополнил модель для свободной компоненты.");
        }
    }
    std::sort(output.values.begin(), output.values.end(),
              [](const auto& a, const auto& b) { return a.symbol < b.symbol; });
    std::sort(output.notes.begin(), output.notes.end());
    return output;
}

} // namespace vfy::solver
