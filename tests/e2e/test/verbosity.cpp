// `mcpp test --verbose` prints the commands of the builds it runs, as `mcpp build --verbose` and
// `mcpp pack --verbose` do (design 2026-12-07 §4.6): every build a command runs follows the
// command's verbosity. The run is cold, in a home of the case's own, so the test program's compile
// is one the run performs rather than one a cache answers.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;

namespace {

void cold_test(bool verbose) {
    s::own_home();
    const std::string source = "test_verbose_translation.cpp";
    s::project p{s::files{
        {"mcpp.toml", "[package]\nname    = \"testverbosity\"\nversion = \"0.1.0\"\n"},
        {"src/main.cpp", "int main() { return 0; }\n"},
        {"tests/" + source, "int main() { return 0; }\n"}}};
    std::vector<std::string> args{"test"};
    if (verbose) args.emplace_back("--verbose");
    const auto r = p.mcpp(std::move(args));
    expect(fatal(e2e::succeeded(r))) << s::text(r);
    expect(eq(s::shows_compile(s::text(r), source), verbose)) << s::text(r);
}

E2E verbosity{"verbosity", s::home_fixture, [] {
    "a test run under --verbose prints its compile commands"_test = [] { cold_test(true); };
    "a test run prints no compile command by default"_test = [] { cold_test(false); };
}};

} // namespace
