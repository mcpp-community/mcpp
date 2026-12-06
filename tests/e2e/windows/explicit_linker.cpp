// mcpp#1053: a stated MSVC-ABI linker must run, including a name with spaces.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {
fs::path available_llvm() {
    std::vector<fs::path> roots;
    if (const auto toolchain = s::env("MCPP_TOOLCHAIN"); toolchain && toolchain->starts_with("path:"))
        roots.emplace_back(toolchain->substr(5));
    roots.push_back(s::payload_root("xim-x-llvm", s::llvm_version()));
    if (const auto driver = s::on_path("clang++"))
        roots.push_back(driver->parent_path().parent_path());
    for (const auto& root : roots)
        if (fs::is_regular_file(root / "bin" / "clang++.exe")) return fs::absolute(root);
    expect(fatal(false)) << "no supplied LLVM tree contains bin/clang++.exe";
    return {};
}

bool marker_linked(std::string_view output, std::string_view filename) {
    constexpr std::string_view prefix = "EXACT_LINKER_ARG_1053:";
    for (auto part : std::views::split(output, '\n')) {
        std::string_view line(part.begin(), part.end());
        if (line.ends_with('\r')) line.remove_suffix(1);
        if (!line.starts_with(prefix)) continue;
        line.remove_prefix(prefix.size());
        if (!line.starts_with("/out:") && !line.starts_with("-out:")) continue;
        if (fs::path(std::string(line.substr(5))).filename() == fs::path(filename)) return true;
    }
    return false;
}

E2E explicit_linker{"linker", s::home_fixture, [] {
    "1053 exact linker"_test[s::windows] = [] {
        s::own_home();
        const s::options options{.env = {{"MCPP_TOOLCHAIN", std::nullopt}}};
        const auto work = s::case_dir();
        const auto llvm = available_llvm();
        s::project marker(work / "marker", {
            {"mcpp.toml", "[package]\nname = \"linker_marker\"\nversion = \"0.1.0\"\n"},
            {"src/main.cpp", R"cpp(#include <stdio.h>
int main(int argc, char** argv) {
    puts("EXACT_LINKER_1053");
    for (int i = 1; i < argc; ++i) printf("EXACT_LINKER_ARG_1053:%s\n", argv[i]);
    return 37;
}
)cpp"},
        });
        auto built = marker.mcpp({"build", "--toolchain", "path:" + llvm.generic_string()}, options);
        expect(fatal(e2e::succeeded(built))) << s::text(built);
        const auto bins = s::glob(marker.at("target"), "*/*/bin/linker_marker.exe");
        expect(fatal(bins.size() == 1)) << s::text(built);
        const auto chosen = work / "chosen tree" / "custom linker.exe";
        fs::create_directories(chosen.parent_path());
        fs::copy_file(bins.front(), chosen);
        s::project app(work / "app", {
            {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n"
                "[toolchain]\ndefault = {{ path = \"{}\", tools = {{ ld = \"{}\" }} }}\n",
                llvm.generic_string(), chosen.generic_string())},
            {"src/main.cpp", "int main(){return 0;}\n"},
        });
        e2e::expect_diagnostic("linker command failed with exit code 37");
        e2e::expect_diagnostic("build failed in app");
        auto r = app.mcpp({"build"}, options);
        expect(!e2e::succeeded(r)) << "a marker linker returning 37 must fail the build";
        expect(e2e::contains(s::text(r), "EXACT_LINKER_1053")) << s::text(r);
        expect(e2e::contains(s::text(r), "exit code 37")) << s::text(r);
        expect(fatal(marker_linked(s::text(r), "app.exe"))) << s::text(r);
        // A build program is linked before the project. Observe the marker's
        // actual /out: argument, so a later project link cannot satisfy this case.
        app.write("build.mcpp", "int main(){return 0;}\n");
        e2e::expect_diagnostic("build.mcpp of");
        r = app.mcpp({"build"}, options);
        expect(!e2e::succeeded(r)) << "a build-program linker returning 37 must fail the build";
        expect(e2e::contains(s::text(r), "EXACT_LINKER_1053")) << s::text(r);
        expect(e2e::contains(s::text(r), "exit code 37")) << s::text(r);
        expect(fatal(marker_linked(s::text(r), "build-program.exe"))) << s::text(r);
        expect(!marker_linked(s::text(r), "app.exe")) << "the project link ran after its build-program link failed\n" << s::text(r);
        expect(e2e::contains(s::text(r), "build.mcpp of")
            && e2e::contains(s::text(r), "failed to compile")) << s::text(r);
        // A new planning pass refuses a missing override, rather than choosing the default linker.
        fs::remove(chosen);
        e2e::expect_diagnostic("which does not exist");
        r = app.mcpp({"build"}, options);
        expect(!e2e::succeeded(r)) << "a missing tools.ld was accepted";
        expect(e2e::contains(s::text(r), "tools.ld names")
            && e2e::contains(s::text(r), "which does not exist")) << s::text(r);
    };
}};
}  // namespace
