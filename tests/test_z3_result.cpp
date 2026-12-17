// Проверки Чечулина перенесены на VerificationCondition и VerificationRun.
#include "vfy/integration/token_bridge.hpp"
#include "vfy/parser/parser.hpp"
#include "vfy/wp/wp_calculator.hpp"
#include "vfy/z3/result_processor.hpp"
#include "vfy/z3/z3_adapter.hpp"

#include <cassert>
#include <fstream>
#include <sstream>

using namespace vfy;
using namespace vfy::solver;
using namespace vfy::verification;

namespace {

VerificationRun runChecks(const std::string& source)
{
    auto parse = parser::Parser(tokenize(source)).parse();
    assert(parse.ok());
    auto semantic = semantic::SemanticAnalyzer{}.analyze(*parse.program);
    assert(semantic.ok());
    wp::VfyWpCalculator wp;
    auto vcs = VCGenerator{}.generate(*semantic.analyzed_program, wp);
    auto checked = Z3Adapter{}.check(vcs.conditions);
    return {parse.program->name, "input.vfy", std::move(vcs.conditions),
            std::get<std::vector<SolverResult>>(std::move(checked))};
}

} // namespace

int main()
{
    const std::filesystem::path folder = "test_z3_counterexamples";
    std::ostringstream console;
    ResultProcessor processor({folder}, console);

    const auto good = runChecks(R"(
        function math(r: rat) -> int
        requires den(r) > 0;
        ensures result = -4 && -7 % 2 = 1
            && (2 + 2) * rat(1, 2) = rat(2, 1) && r * 1 = r
            && rat(1, -2) = rat(-1, 2)
            && (forall (x: int). (forall (x: int). x = x));
        { return (-7) div 2; }
    )");
    assert(std::get<VerificationResult>(processor.process(good)).verdict == Verdict::Proved);

    auto failed = runChecks(R"(
        function collision(p: poly[2], x: rat, x_num: int) -> int
        requires den(x) > 0 && x_num = 9 && num(x) = 2 && coeff(p, 1) = rat(5, 2);
        ensures result = 0;
        { return x_num + num(x) + num(coeff(p, 1)); }
    )");
    const auto outcome = std::get<VerificationResult>(processor.process(failed));
    assert(outcome.verdict == Verdict::Failed && outcome.counterexample_file);
    std::ifstream file(*outcome.counterexample_file);
    std::ostringstream contents;
    contents << file.rdbuf();
    assert(!contents.str().empty() && console.str().find(contents.str()) != std::string::npos);
    const auto& values = outcome.counterexamples.at(0).values;
    assert(std::get<PolynomialValue>(values.at(0).value).coefficients.size() == 3);
    assert(std::get<RationalValue>(values.at(1).value).numerator == "2");
    assert(std::get<IntegerValue>(values.at(2).value).decimal == "9");

    const auto unsafe = runChecks(R"(
        function unsafe(a: int) -> int
        requires a > 0 -> 1 div a = 1;
        ensures true;
        { return 0; }
    )");
    assert(unsafe.conditions.at(1).kind == VCKind::PreconditionSafety);
    assert(unsafe.solver_results.at(1).status == SolverStatus::Sat);

    const auto unsafe_quantifier = runChecks(R"(
        function unsafe_quantifier(a: int) -> int
        requires a = 1;
        ensures forall (k: int). (k > 0 -> a % k >= 0);
        { return 0; }
    )");
    assert(unsafe_quantifier.solver_results.at(0).status == SolverStatus::Sat);
    assert(unsafe_quantifier.solver_results.at(0).counterexample.has_value());

    const auto capture = runChecks(R"(
        function capture(x: int) -> int
        requires true; ensures forall (x: int). result = x; { return x; }
    )");
    assert(capture.solver_results.at(0).status == SolverStatus::Sat);

    auto unknown = good;
    unknown.solver_results.at(0) = {good.conditions.at(0).id, SolverStatus::Unknown, std::nullopt, {}};
    assert(std::get<VerificationResult>(processor.process(unknown)).verdict == Verdict::Unknown);
    assert(console.str().find("Причина не указана") != std::string::npos);
    assert(std::holds_alternative<ProcessingError>(processor.process({})));
    failed.solver_results.front().counterexample.reset();
    assert(std::holds_alternative<ProcessingError>(processor.process(failed)));
    auto missing = good;
    missing.solver_results.pop_back();
    assert(std::holds_alternative<ProcessingError>(processor.process(missing)));
    auto duplicate = good;
    duplicate.solver_results.push_back(duplicate.solver_results.front());
    assert(std::holds_alternative<ProcessingError>(processor.process(duplicate)));

    auto invalid = good.conditions;
    invalid.push_back({99, nullptr, VCKind::Main, {}, {}});
    const auto error = std::get<AdapterError>(Z3Adapter{}.check(invalid));
    assert(error.category == AdapterErrorKind::Translation && error.vc_id == 99);
    std::filesystem::remove(*outcome.counterexample_file);
}
