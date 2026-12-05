// A test program and an executable target that would write one file (mcpp#1028, design 2026-11-27
// §3.2.3): `mcpp test` refuses while planning, with `[test-output-collision]`, naming the test's file
// and an example name; the program `mcpp build` wrote is left as it was; after the rename the tests
// run. The same holds for a workspace member.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

constexpr std::string_view kProgram = "import std;\nint main() { std::println(\"the program\"); }\n";
constexpr std::string_view kTest = "int main() { return 0; }\n";

// The one program `name` (`name.exe` on Windows) below a `bin/` directory of the project's target
// directory (a member's programs are in `bin/<member>/`), outside the build programs'.
std::optional<fs::path> program(const s::project& p, std::string_view name) {
    for (const auto& f : s::find_files(p.at("target"), std::format(R"(^{}(\.exe)?$)", name)))
        if (!f.generic_string().contains("/.build-mcpp/") && f.generic_string().contains("/bin/")
            && fs::is_regular_file(f))
            return f;
    return std::nullopt;
}

// Build, then test: refused naming `testFile` (as its package names it), the built program
// unchanged; renamed, the tests run. `memberDir` is the package's directory in the project.
void refuse_then_rename(s::project& p, std::string_view program_name, std::string_view package,
                        const std::string& testFile, const fs::path& memberDir,
                        std::vector<std::string> selection) {
    auto build = selection;
    build.insert(build.begin(), "build");
    expect(fatal(e2e::succeeded(p.mcpp(build)))) << "the build failed";
    const auto built = program(p, program_name);
    expect(fatal(built.has_value())) << "no program " << program_name;
    const auto before = s::read_file(*built);

    auto test = selection;
    test.insert(test.begin(), "test");
    e2e::expect_diagnostic("\\[test-output-collision\\]");
    const auto refused = p.mcpp(test);
    expect(fatal(!e2e::succeeded(refused))) << "the colliding test ran: " << s::text(refused);
    const auto text = s::text(refused);
    expect(e2e::contains(text, std::format("package '{}'", package))) << text;
    const auto renamed = fs::path(testFile).parent_path() / (fs::path(testFile).stem().string() + "_test.cpp");
    expect(e2e::contains(text, std::format("rename the test's file {}, e.g. to {}", testFile, renamed.generic_string())))
        << text;
    expect(s::read_file(*built) == before) << "the refused test overwrote the program";

    fs::rename(p.at((memberDir / testFile).generic_string()), p.at((memberDir / renamed).generic_string()));
    const auto ran = p.mcpp(test);
    expect(e2e::succeeded(ran)) << "the renamed test did not run: " << s::text(ran);
    expect(s::read_file(*built) == before) << "the renamed test overwrote the program";
}

E2E collision{"test-output-collision", [] {
    "a test named as the package's program is refused, and runs once renamed"_test = [] {
        s::project app(s::case_dir() / "app", {
            {"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n"},
            {"src/main.cpp", std::string(kProgram)},
            {"tests/app.cpp", std::string(kTest)},
        });
        refuse_then_rename(app, "app", "app", "tests/app.cpp", "", {});
    };

    "a member's test named as the member's program is refused, and runs once renamed"_test = [] {
        s::project ws(s::case_dir() / "ws", {
            {"mcpp.toml", "[workspace]\nmembers = [\"tool\"]\n"},
            {"tool/mcpp.toml", "[package]\nname    = \"tool\"\nversion = \"0.1.0\"\n"},
            {"tool/src/main.cpp", std::string(kProgram)},
            {"tool/tests/tool.cpp", std::string(kTest)},
        });
        refuse_then_rename(ws, "tool", "tool", "tests/tool.cpp", "tool", {"-p", "tool"});
    };
}};

} // namespace
