#include "vfy/verifier/verifier.hpp"

#include <emscripten/bind.h>
#include <fstream>
#include <sstream>

namespace {

using emscripten::val;
using namespace vfy::solver;

const char* status_name(SolverStatus status)
{
    switch (status) {
        case SolverStatus::Unsat: return "UNSAT";
        case SolverStatus::Sat: return "SAT";
        case SolverStatus::Unknown: return "UNKNOWN";
    }
    throw std::logic_error("Неизвестный ответ решателя");
}

const char* verdict_name(Verdict verdict)
{
    switch (verdict) {
        case Verdict::Proved: return "PROVED";
        case Verdict::Failed: return "FAILED";
        case Verdict::Unknown: return "UNKNOWN";
    }
    throw std::logic_error("Неизвестный вердикт");
}

const char* kind_name(vfy::verification::VCKind kind)
{
    using vfy::verification::VCKind;
    switch (kind) {
        case VCKind::Main: return "Main";
        case VCKind::LoopPreservation: return "LoopPreservation";
        case VCKind::LoopExit: return "LoopExit";
        case VCKind::LoopConditionSafety: return "LoopConditionSafety";
        case VCKind::PreconditionSafety: return "PreconditionSafety";
    }
    throw std::logic_error("Неизвестный вид условия");
}

std::string ratio(const RationalValue& value)
{
    return value.numerator + "/" + value.denominator;
}

std::string model_text(const Value& value)
{
    if (const auto* integer = std::get_if<IntegerValue>(&value)) return integer->decimal;
    if (const auto* rational = std::get_if<RationalValue>(&value)) return ratio(*rational);
    const auto& coefficients = std::get<PolynomialValue>(value).coefficients;
    std::string result = "[";
    for (std::size_t i = 0; i < coefficients.size(); ++i) {
        if (i) result += ", ";
        result += ratio(coefficients[i]);
    }
    return result + "]";
}

std::string type_name(const vfy::ast::Type& type)
{
    switch (type.kind) {
        case vfy::ast::TypeKind::Int: return "int";
        case vfy::ast::TypeKind::Rat: return "rat";
        case vfy::ast::TypeKind::Poly: return "poly[" + type.degree + "]";
    }
    throw std::logic_error("Неизвестный VFY-тип");
}

val strings(const std::vector<std::string>& items)
{
    auto array = val::array();
    for (const auto& item : items) array.call<void>("push", item);
    return array;
}

val serialize_condition(const VCReportEntry& entry)
{
    const auto& condition = entry.condition;
    const auto& result = entry.result;
    auto item = val::object();
    item.set("id", condition.id);
    item.set("kind", std::string(kind_name(condition.kind)));
    item.set("line", condition.location.line);
    item.set("column", condition.location.column);
    item.set("status", std::string(status_name(result.status)));
    item.set("reason", result.reason);

    if (const auto& model = result.counterexample) {
        auto values = val::array();
        for (const auto& binding : model->values) {
            auto value = val::object();
            value.set("name", binding.name);
            value.set("type", type_name(binding.type));
            value.set("value", model_text(binding.value));
            values.call<void>("push", value);
        }
        item.set("values", values);
        item.set("notes", strings(model->notes));
        item.set("formula", model->condition);
    }
    if (const auto& check = result.boolean_cross_check) {
        auto cross_check = val::object();
        if (check->dpll) cross_check.set("dpll", std::string(status_name(*check->dpll)));
        if (check->z3) cross_check.set("z3", std::string(status_name(*check->z3)));
        cross_check.set("reason", check->reason);
        item.set("crossCheck", cross_check);
    }
    return item;
}

val serialize(const vfy::ApplicationError& error)
{
    auto details = val::object();
    details.set("stage", error.stage);
    details.set("message", error.message);
    if (error.location) {
        details.set("line", error.location->line);
        details.set("column", error.location->column);
    }
    auto result = val::object();
    result.set("error", details);
    return result;
}

val verify(const std::string& source, const std::string& filename, bool cross_check)
{
    std::ostringstream console;
    vfy::Verifier verifier(console);
    // The browser build is single-threaded. Z3's rlimit and the worker's
    // stop button bound work without requiring Z3's native timer threads.
    const auto outcome = verifier.verify_source(source, filename, {
        .timeout_ms = 0, .boolean_cross_check = cross_check,
    });
    if (const auto* error = std::get_if<vfy::ApplicationError>(&outcome)) return serialize(*error);

    const auto& verified = std::get<VerificationResult>(outcome);
    auto result = val::object();
    result.set("verdict", std::string(verdict_name(verified.verdict)));
    auto conditions = val::array();
    for (const auto& entry : verified.conditions) {
        conditions.call<void>("push", serialize_condition(entry));
    }
    result.set("conditions", conditions);
    result.set("warnings", strings(verified.warnings));
    if (verified.counterexample_file) {
        const auto& path = *verified.counterexample_file;
        std::ifstream report(path, std::ios::binary);
        if (report) {
            std::ostringstream text;
            text << report.rdbuf();
            result.set("report", text.str());
            result.set("reportName", path.filename().string());
        }
        report.close();
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }
    return result;
}

} // namespace

EMSCRIPTEN_BINDINGS(vfy_web)
{
    emscripten::function("verify", &verify);
}
