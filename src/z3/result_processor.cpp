// Сводка и отчёт о контрпримерах по спецификации модуля Чечулина.
#include "vfy/z3/result_processor.hpp"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <system_error>
#include <unordered_map>
#include <unordered_set>

namespace vfy::solver {
namespace {

const char* kindName(verification::VCKind kind)
{
    using verification::VCKind;
    switch (kind) {
        case VCKind::Main: return "Main";
        case VCKind::LoopPreservation: return "LoopPreservation";
        case VCKind::LoopExit: return "LoopExit";
        case VCKind::LoopConditionSafety: return "LoopConditionSafety";
        case VCKind::PreconditionSafety: return "PreconditionSafety";
    }
    return "?";
}

const char* statusName(SolverStatus status)
{
    switch (status) {
        case SolverStatus::Unsat: return "UNSAT";
        case SolverStatus::Sat: return "SAT";
        case SolverStatus::Unknown: return "UNKNOWN";
    }
    return "?";
}

const char* verdictName(Verdict verdict)
{
    switch (verdict) {
        case Verdict::Proved: return "PROVED";
        case Verdict::Failed: return "FAILED";
        case Verdict::Unknown: return "UNKNOWN";
    }
    return "?";
}

std::string safeName(std::string name)
{
    for (auto& c : name) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_')) c = '_';
    }
    if (name.size() > 96) name.resize(96);
    return name.empty() ? "function" : name;
}

std::string timestamp()
{
    using namespace std::chrono;
    const auto seconds_now = floor<seconds>(system_clock::now());
    const auto day_now = floor<days>(seconds_now);
    const year_month_day date{day_now};
    const hh_mm_ss time{seconds_now - day_now};
    std::ostringstream out;
    out << static_cast<int>(date.year()) << std::setfill('0')
        << std::setw(2) << static_cast<unsigned>(date.month())
        << std::setw(2) << static_cast<unsigned>(date.day())
        << '_' << std::setw(2) << time.hours().count()
        << std::setw(2) << time.minutes().count()
        << std::setw(2) << time.seconds().count();
    return out.str();
}

std::filesystem::path saveReport(const std::filesystem::path& folder, const std::string& name,
                                 const std::string& contents)
{
    std::filesystem::create_directories(folder);
    const auto base = safeName(name) + "_" + timestamp();
    for (std::size_t sequence = 0;; ++sequence) {
        const auto suffix = sequence ? "_" + std::to_string(sequence) : "";
        const auto path = folder / (base + suffix + "_counterexamples.txt");
#ifdef _WIN32
        auto* file = _wfopen(path.c_str(), L"wbx");
#else
        auto* file = std::fopen(path.c_str(), "wbx");
#endif
        if (!file) {
            if (errno == EEXIST) continue;
            throw std::system_error(errno, std::generic_category(), path.string());
        }
        const auto written = std::fwrite(contents.data(), 1, contents.size(), file);
        const auto close_status = std::fclose(file);
        if (written != contents.size() || close_status != 0) {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
            throw std::runtime_error("Не удалось полностью записать " + path.string());
        }
        return path;
    }
}

std::ostream& printValue(std::ostream& out, const RationalValue& rational)
{
    return out << rational.numerator << '/' << rational.denominator;
}

std::string counterexampleReport(const VerificationRun& run, const VerificationResult& result)
{
    std::ostringstream out;
    out << "\nCOUNTEREXAMPLES\nFunction: " << run.function_name << "\nSource: " << run.source_file.string() << '\n';
    for (const auto& entry : result.conditions) {
        if (!entry.result.counterexample) continue;
        const auto& vc = entry.condition;
        const auto& model = *entry.result.counterexample;
        out << "\nVC #" << vc.id << " [" << kindName(vc.kind) << "]\n"
            << "Description: " << vc.description << "\nLocation: "
            << vc.location.line << ':' << vc.location.column << "\nCondition (Z3):\n"
            << model.condition << "\nModel of the negated VC:\n";
        if (model.values.empty() && model.notes.empty()) {
            out << "  В модели нет определённых свободных переменных.\n";
        }
        for (const auto& binding : model.values) {
            out << "  " << binding.name << " (SymbolId " << binding.symbol << ") = ";
            if (const auto* integer = std::get_if<IntegerValue>(&binding.value)) {
                out << integer->decimal;
            } else if (const auto* rational = std::get_if<RationalValue>(&binding.value)) {
                printValue(out, *rational);
            } else {
                const auto& coefficients = std::get<PolynomialValue>(binding.value).coefficients;
                out << '[';
                for (std::size_t i = 0; i < coefficients.size(); ++i) {
                    if (i) out << ", ";
                    printValue(out, coefficients[i]);
                }
                out << ']';
            }
            out << '\n';
        }
        for (const auto& note : model.notes) out << "  " << note << '\n';
        out << "----------------------------------------\n";
    }
    return out.str();
}

} // namespace

ResultProcessingOutcome ResultProcessor::process(const VerificationRun& run) const
{
    if (run.conditions.empty()) return ProcessingError{"Список условий пуст"};
    std::unordered_set<std::size_t> condition_ids;
    for (const auto& condition : run.conditions) {
        if (!condition_ids.insert(condition.id).second) {
            return ProcessingError{"Повторяющийся идентификатор VC #" + std::to_string(condition.id)};
        }
    }

    std::unordered_map<std::size_t, const SolverResult*> by_id;
    for (const auto& result : run.solver_results) {
        const auto id = std::to_string(result.vc_id);
        if (!condition_ids.contains(result.vc_id)) return ProcessingError{"Неизвестный VC #" + id};
        if (!by_id.emplace(result.vc_id, &result).second) return ProcessingError{"Повторный ответ для VC #" + id};
        if (result.status == SolverStatus::Sat) {
            if (!result.counterexample || result.counterexample->vc_id != result.vc_id) {
                return ProcessingError{"Нет согласованного контрпримера для VC #" + id};
            }
        } else if (result.counterexample) {
            return ProcessingError{"Неожиданный контрпример для VC #" + id};
        }
    }

    VerificationResult report{Verdict::Proved, {}, {}, std::nullopt, {}};
    std::size_t unsat = 0, sat = 0, unknown = 0;
    for (const auto& vc : run.conditions) {
        const auto entry = by_id.find(vc.id);
        if (entry == by_id.end()) return ProcessingError{"Нет ответа для VC #" + std::to_string(vc.id)};
        auto result = *entry->second;
        switch (result.status) {
            case SolverStatus::Unsat: ++unsat; break;
            case SolverStatus::Sat:
                ++sat;
                report.counterexamples.push_back(*result.counterexample);
                break;
            case SolverStatus::Unknown:
                ++unknown;
                if (result.reason.empty()) result.reason = "Причина не указана";
                break;
            default:
                return ProcessingError{"Неизвестный статус VC #" + std::to_string(vc.id)};
        }
        report.conditions.push_back({vc, std::move(result)});
    }
    if (sat) report.verdict = Verdict::Failed;
    else if (unknown) report.verdict = Verdict::Unknown;

    std::string counterexamples;
    if (sat) {
        counterexamples = counterexampleReport(run, report);
        try {
            report.counterexample_file = saveReport(config_.output_directory, run.function_name, counterexamples);
        } catch (const std::exception& error) {
            report.warnings.push_back("Не удалось сохранить контрпримеры: " + std::string(error.what()));
        }
    }
    output_ << "Function: " << run.function_name << "\nSource: " << run.source_file.string()
            << "\nVerdict: " << verdictName(report.verdict)
            << "\nVCs: " << report.conditions.size() << " (UNSAT " << unsat
            << ", SAT " << sat << ", UNKNOWN " << unknown << ")\n";
    for (const auto& entry : report.conditions) {
        output_ << "VC #" << entry.condition.id << " [" << kindName(entry.condition.kind)
                << "] " << statusName(entry.result.status);
        if (entry.result.status == SolverStatus::Unknown) output_ << " (" << entry.result.reason << ')';
        output_ << '\n';
        if (const auto& cross_check = entry.result.boolean_cross_check) {
            output_ << "  Булева кросс-проверка: ";
            if (cross_check->dpll && cross_check->z3) {
                output_ << "DPLL " << statusName(*cross_check->dpll)
                        << ", Z3 " << statusName(*cross_check->z3);
                if (!cross_check->reason.empty()) output_ << " (" << cross_check->reason << ')';
            } else {
                output_ << "пропущена (" << cross_check->reason << ')';
            }
            output_ << '\n';
        }
    }
    if (report.counterexample_file) {
        output_ << "Counterexample file: " << report.counterexample_file->string() << '\n';
    }
    for (const auto& warning : report.warnings) output_ << "Warning: " << warning << '\n';
    output_ << counterexamples;
    return report;
}

} // namespace vfy::solver
