#include "vfy/verifier/verifier.hpp"

#include "vfy/integration/token_bridge.hpp"
#include "vfy/parser/parser.hpp"

#include <fstream>
#include <iterator>
#include <sstream>
#include <string_view>

namespace vfy {
namespace {

std::string position(SourceLocation location)
{
    return std::to_string(location.line) + ":" + std::to_string(location.column);
}

} // namespace

ApplicationOutcome Verifier::verify_file(const std::filesystem::path& path, bool boolean_cross_check)
{
    const std::string stage = "Чтение файла";
    try {
        if (!std::filesystem::is_regular_file(path)) {
            return ApplicationError{stage, "Обычный файл не найден: " + path.string()};
        }
        std::ifstream input(path, std::ios::binary);
        if (!input) return ApplicationError{stage, "Не удалось открыть " + path.string()};
        std::string source(std::istreambuf_iterator<char>{input}, {});
        if (input.bad()) return ApplicationError{stage, "Не удалось прочитать " + path.string()};

        return verify_source(source, path, {.boolean_cross_check = boolean_cross_check});
    } catch (const std::exception& error) {
        return ApplicationError{stage, error.what()};
    }
}

ApplicationOutcome Verifier::verify_source(const std::string& source, const std::filesystem::path& path,
                                           const solver::SolverOptions& options)
{
    std::string stage = "Лексический анализ";
    try {
        const auto tokens = tokenize(source);
        stage = "Синтаксический анализ";
        auto parsed = parser::Parser(tokens).parse();
        if (!parsed.ok()) {
            const auto& error = parsed.errors.front();
            std::ostringstream details;
            details << position(error.location) << ' ' << error.message
                    << " (получен " << tokenTypeName(error.actual);
            if (!error.expected.empty()) {
                details << ", ожидалось";
                for (auto type : error.expected) details << ' ' << tokenTypeName(type);
            }
            details << ')';
            return ApplicationError{stage, details.str(), error.location};
        }

        stage = "Семантический анализ";
        auto analyzed = semantic_.analyze(*parsed.program);
        if (!analyzed.ok()) {
            std::ostringstream details;
            for (const auto& diagnostic : analyzed.diagnostics) {
                details << '\n' << position(diagnostic.span.begin) << " ["
                        << semantic::to_string(diagnostic.code) << "] " << diagnostic.message;
            }
            return ApplicationError{stage, details.str(), analyzed.diagnostics.front().span.begin};
        }

        stage = "Генерация условий корректности";
        auto generated = generator_.generate(*analyzed.analyzed_program, wp_);
        stage = "Проверка Z3";
        const solver::Z3Adapter adapter(options);
        auto checked = adapter.check(generated.conditions);
        if (const auto* error = std::get_if<solver::AdapterError>(&checked)) {
            const auto context = error->vc_id ? "VC #" + std::to_string(*error->vc_id) + " — " : "";
            const char* category = "решатель";
            if (error->category == solver::AdapterErrorKind::Translation) category = "трансляция";
            if (error->category == solver::AdapterErrorKind::Model) category = "модель";
            std::optional<SourceLocation> location;
            for (const auto& vc : generated.conditions) {
                if (vc.id == error->vc_id) {
                    location = vc.location;
                    break;
                }
            }
            return ApplicationError{stage, context + category + ": " + error->message, location};
        }

        stage = "Обработка результатов";
        auto processed = processor_.process({
            analyzed.analyzed_program->program.name, path, std::move(generated.conditions),
            std::get<std::vector<solver::SolverResult>>(std::move(checked))
        });
        if (const auto* error = std::get_if<solver::ProcessingError>(&processed)) {
            return ApplicationError{stage, error->message};
        }
        return std::get<solver::VerificationResult>(std::move(processed));
    } catch (const LexingError& error) {
        return ApplicationError{stage, error.what(), error.location};
    } catch (const std::exception& error) {
        return ApplicationError{stage, error.what()};
    }
}

int Verifier::run(int argc, char* argv[])
{
    const bool boolean_cross_check = argc > 1 && std::string_view(argv[1]) == "--cross-check";
    const int path_index = boolean_cross_check ? 2 : 1;
    if (argc > path_index + 1) {
        std::cerr << "Использование: vfy [--cross-check] [путь к файлу .vfy]\n";
        return 2;
    }
    std::string path;
    if (argc > path_index) {
        path = argv[path_index];
    } else {
        std::cout << "Введите путь к файлу .vfy для проверки:\n" << std::flush;
        if (!std::getline(std::cin, path) || path.empty()) {
            std::cerr << "Чтение файла: путь не указан\n";
            return 2;
        }
    }
    const auto outcome = verify_file(path, boolean_cross_check);
    if (const auto* error = std::get_if<ApplicationError>(&outcome)) {
        std::cerr << error->stage << ": " << error->message << '\n';
        return 2;
    }
    return 0;
}

} // namespace vfy
