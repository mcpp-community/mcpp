// A path given through an alias is kept as it is given (SPEC-020 §2, design 2026-12-07 §7): a home
// initialized and named through a link is named so in the graph and the compile database of a
// build, a test run and a pack, never by its physical spelling; a path dependency named by two
// spellings of one directory is one package.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

// The graph and the compile database of every build under `target`.
std::string graphs_of(const s::project& p) {
    std::string text;
    for (const auto& n : s::glob(p.at("target"), ".build/*/build.ninja")) text += s::read_file(n);
    for (const auto& n : s::find_files(p.at("target"), "compile_commands\\.json")) text += s::read_file(n);
    return text;
}

E2E alias{"alias", s::home_fixture, [] {
    "a home given through an alias is named by the alias"_test[s::symlink] = [] {
        const auto [via, home] = s::aliased_home();
        const s::options o{.env = {{"MCPP_HOME", via.string()}}};
        s::project p{{"mcpp.toml", "[package]\nname    = \"aliased\"\nversion = \"0.1.0\"\n"},
                     {"src/main.cpp", "int main() { return 0; }\n"},
                     {"tests/t_aliased.cpp", "int main() { return 0; }\n"}};
        for (std::vector<std::string> args : {std::vector<std::string>{"build"}, {"test"}, {"pack", "--mode", "system"}}) {
            const auto r = p.mcpp(args, o);
            expect(fatal(e2e::succeeded(r))) << args.front() << ": " << s::text(r);
        }
        const auto text = graphs_of(p);
        expect(e2e::contains(text, via.generic_string() + "/")) << "the graph does not name the home as it was given";
        expect(s::lacks(text, s::physical(home) + "/")) << "the graph names the home by its physical spelling";
    };

    "a path dependency named by two spellings is one package"_test[s::symlink] = [] {
        const auto work = s::case_dir();
        s::project lib(work / "lib", {
            {"mcpp.toml", "[package]\nname    = \"twolib\"\nversion = \"0.1.0\"\n\n[targets.twolib]\nkind = \"lib\"\n"},
            {"src/twolib.cppm", "export module twolib;\nexport int two() { return 2; }\n"}});
        const auto via = s::alias_of(work / "lib");
        s::project mid(work / "mid", {
            {"mcpp.toml", std::format("[package]\nname    = \"mid\"\nversion = \"0.1.0\"\n\n[targets.mid]\nkind = \"lib\"\n\n"
                                      "[dependencies]\ntwolib = {{ path = \"{}\" }}\n", (work / "lib").generic_string())},
            {"src/mid.cppm", "export module mid;\nimport twolib;\nexport int mid() { return two() + 1; }\n"}});
        s::project app(work / "app", {
            {"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[dependencies]\n"
                                      "mid = {{ path = \"{}\" }}\ntwolib = {{ path = \"{}\" }}\n",
                                      (work / "mid").generic_string(), via.generic_string())},
            {"src/main.cpp", "import mid;\nimport twolib;\nint main() { return mid() + two() == 5 ? 0 : 1; }\n"}});
        const auto r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto bins = s::glob(app.at("target"), "*/*/bin/app");
        expect(fatal(!bins.empty())) << "no app";
        expect(eq(s::run(bins.front()).status, 0)) << "the program did not run";
    };
}};

} // namespace
