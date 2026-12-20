// The Web row (wasm32-emscripten): the executable named `<name>.js` beside its `.wasm`, staged and
// run, and `kind = "shared"` refused; a build program compiled by the host's compiler, also from a
// fresh home; the profile's level at the link and the wasm exception model; the longjmp model; a
// module with no program start; every program of a package packed with its module (formerly tests/e2e/650, 657, 981, 1079; 981b is mcpp#981, 1155 mcpp#1007). Each case needs an emsdk payload and skips without one.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

// An emsdk payload's `em++` in the shared home's registry or the user's xlings.
bool have_emsdk() {
    std::vector<fs::path> roots{s::shared_home() / "registry/data/xpkgs/xim-x-emsdk"};
    if (const auto home = s::env("HOME")) roots.push_back(fs::path(*home) / ".xlings/data/xpkgs/xim-x-emsdk");
    for (const auto& root : roots)
        for (const auto& d : s::glob(root, "*/emscripten")) {
            const auto em = d / "em++";
            std::error_code ec;
            if (fs::is_regular_file(em, ec) && (fs::status(em, ec).permissions() & fs::perms::owner_exec) != fs::perms::none) return true;
        }
    return false;
}

std::vector<std::string> split(std::string_view text, char sep) {
    std::vector<std::string> out;
    for (auto part : std::views::split(text, sep)) out.emplace_back(part.begin(), part.end());
    return out;
}

// The lines of a graph that start with `key` (`grep -E '^<key>'`).
std::string lines_starting(std::string_view text, std::string_view key) {
    std::string out;
    for (const auto& l : split(text, '\n'))
        if (l.starts_with(key)) out += l + "\n";
    return out;
}

const std::string build_program = R"(import mcpp;
#include <cstdio>
int main() {
    std::FILE* f = std::fopen("bp-env.txt", "w");
    if (!f) return 1;
    std::fprintf(f, "host=%s\ntarget=%s\n", mcpp::host(), mcpp::target());
    std::fclose(f);
    return 0;
}
)";

// `grep '^<key>=' bp-env.txt | cut -d= -f2`
std::string recorded(const s::project& p, std::string_view key) {
    const auto line = s::last_starting(p.read("bp-env.txt"), std::string(key) + "=");
    return line.empty() ? std::string() : line.substr(key.size() + 1);
}

E2E emscripten{"emscripten", s::home_fixture, [] {
    "650 wasm row names its launcher"_test[s::elf] = [] {
        // `kind = "shared"` is refused on the row before a toolchain is resolved, and an ordinary
        // bin is not; a program is bin/<name>.js with <name>.wasm, runs, is staged with both,
        // and `--no-entry` reaches its link as an ordinary ldflag.
        const auto tmp = s::case_dir();
        s::project shared(tmp / "shared", {{"mcpp.toml", "[package]\nname    = \"sh\"\nversion = \"0.1.0\"\n\n[targets.sh]\nkind = \"shared\"\nmain = \"src/lib.cpp\"\n"},
                                           {"src/lib.cpp", "extern \"C\" int foo() { return 1; }\n"}});
        auto r = shared.mcpp({"build", "--target", "wasm32-emscripten"}, {.env = {{"MCPP_NO_AUTO_INSTALL", "1"}}});
        expect(fatal(!r)) << "kind = shared built instead of being refused: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "[targets.sh] kind = \"shared\" is not supported on wasm32-emscripten: a side module needs -sSIDE_MODULE, which mcpp does not render")))
            << "the refusal does not carry the exact sentence: " << s::text(r);
        s::project notshared(tmp / "notshared", {{"mcpp.toml", "[package]\nname = \"ns\"\nversion = \"0.1.0\"\n\n[targets.ns]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
                                                 {"src/main.cpp", "import std;\nint main() { std::println(\"ok\"); return 0; }\n"}});
        if (!have_emsdk()) skip("650/2 -- no emsdk payload installed (looked under xim-x-emsdk/*/emscripten); part 1 passed");
        r = notshared.mcpp({"build", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "an ordinary bin on wasm32-emscripten was refused: " << s::text(r);
        expect(fatal(s::lacks(s::text(r), "kind = \"shared\" is not supported"))) << "the shared refusal fired on a bin target: " << s::text(r);
        // 650/2
        s::project app(tmp / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n[target.wasm32-emscripten]\nrunner = [\"node\"]\n"},
                                     {"src/main.cpp", "import std;\nint main() { std::println(\"1-2-3\"); return 0; }\n"}});
        r = app.mcpp({"build", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "mcpp build --target wasm32-emscripten failed: " << s::text(r);
        const auto js = s::find_file(app.at("target/wasm32-emscripten"), "app.js");
        expect(fatal(js.has_value())) << "no bin/app.js under target/wasm32-emscripten: " << s::text(r);
        const auto bindir = js->parent_path();
        expect(fatal(fs::is_regular_file(bindir / "app.wasm"))) << "bin/app.wasm is missing: " << s::text(r);
        expect(fatal(!fs::is_regular_file(bindir / "app"))) << "a bare bin/app (no extension) exists alongside app.js -- the fallback naming leaked";
        r = app.mcpp({"run", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "mcpp run --target wasm32-emscripten failed: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), "^1-2-3$"))) << "mcpp run did not print 1-2-3: " << s::text(r);
        r = app.mcpp({"pack", "--target", "wasm32-emscripten", "--pkg-format", "dir"});
        expect(fatal(e2e::succeeded(r))) << "mcpp pack --pkg-format dir failed: " << s::text(r);
        const auto staged = app.at("target/dist/app-0.1.0-wasm32-emscripten");
        expect(fatal(fs::is_directory(staged))) << "no staged directory under target/dist: " << s::text(r);
        expect(fatal(fs::is_regular_file(staged / "bin/app.js"))) << "the staged tree has no bin/app.js";
        expect(fatal(fs::is_regular_file(staged / "bin/app.wasm"))) << "the staged tree has no bin/app.wasm";
        const auto manifest = app.at("target/dist/app-0.1.0-wasm32-emscripten.stage-manifest");
        expect(fatal(fs::is_regular_file(manifest))) << "no .stage-manifest sibling of the staged tree";
        expect(fatal(e2e::contains(s::read_file(manifest), "bin/app.js"))) << "the stage manifest does not list bin/app.js";
        expect(fatal(e2e::contains(s::read_file(manifest), "bin/app.wasm"))) << "the stage manifest does not list bin/app.wasm";
        s::project noent(tmp / "noent", {{"mcpp.toml", "[package]\nname = \"noent\"\nversion = \"0.1.0\"\n\n[targets.noent]\nkind = \"bin\"\nmain = \"src/lib.cpp\"\n\n[target.'cfg(os = \"emscripten\")'.build]\nldflags = [\"--no-entry\"]\n"},
                                         {"src/lib.cpp", "extern \"C\" int mcpp_factory() { return 42; }\n"}});
        r = noent.mcpp({"build", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "a main()-less bin with --no-entry did not link: " << s::text(r);
        std::optional<fs::path> ninja;
        for (const auto& f : s::find_files(noent.at("target/wasm32-emscripten"), R"(build\.ninja)"))
            if (!f.generic_string().contains("/.build-mcpp/")) { ninja = f; break; }
        expect(fatal(ninja && e2e::contains(s::read_file(*ninja), "--no-entry"))) << "--no-entry did not reach build.ninja";
    };

    "657 a build program under the web row uses the host compiler"_test[s::elf] = [] {
        // A project with a build.mcpp builds for the Web row: its build program is compiled for
        // this machine (MCPP_HOST a native triple, MCPP_TARGET the row), also in a fresh home
        // whose first build names the row, and the same fresh home still builds natively.
        if (!have_emsdk()) skip("657 -- no emsdk payload installed (looked under xim-x-emsdk/*/emscripten)");
        const auto tmp = s::case_dir();
        const auto main_cpp = "#include <cstdio>\nint main() { std::puts(\"1-2-3\"); return 0; }\n";
        auto manifest = [](std::string_view name) {
            return std::format("[package]\nname = \"{0}\"\nversion = \"0.1.0\"\n\n[targets.{0}]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n[target.wasm32-emscripten]\nrunner = [\"node\"]\n", name);
        };
        // PHASE 1: the shared home
        s::project p(tmp / "p", {{"mcpp.toml", manifest("bp")}, {"src/main.cpp", main_cpp}, {"build.mcpp", build_program}});
        auto r = p.mcpp({"build", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "a project with a build.mcpp does not build for wasm32-emscripten (the host compiler for build.mcpp was the row's em++): " << s::text(r);
        expect(fatal(s::lacks(s::text(r), "AssertionError"))) << "emcc.py's assertion is in the log: " << s::text(r);
        expect(fatal(p.exists("bp-env.txt"))) << "the build program did not run: " << s::text(r);
        auto host = recorded(p, "host"), target = recorded(p, "target");
        expect(fatal(target == "wasm32-emscripten")) << "MCPP_TARGET was '" << target << "'";
        expect(fatal(!host.empty() && !host.starts_with("wasm32"))) << "MCPP_HOST was '" << host << "'";
        std::optional<fs::path> js;
        for (const auto& f : s::find_files(p.at("target/wasm32-emscripten"), R"(bp\.js)"))
            if (f.generic_string().ends_with("/bin/bp.js")) js = f;
        expect(fatal(js.has_value())) << "no bin/bp.js: " << s::text(r);
        r = p.mcpp({"run", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "mcpp run failed: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), "^1-2-3$"))) << "the program did not print 1-2-3: " << s::text(r);
        // PHASE 2: a fresh home whose first invocation is the cross build
        const s::options fresh{.where = s::home::fresh, .env = {{"MCPP_VERBOSE", "1"}}};
        const s::options fresh_quiet{.where = s::home::fresh};
        s::project q(tmp / "q", {{"mcpp.toml", manifest("bq")}, {"src/main.cpp", main_cpp}, {"build.mcpp", build_program}});
        r = q.mcpp({"build", "--target", "wasm32-emscripten"}, fresh);
        const auto log = s::text(r);
        expect(fatal(e2e::succeeded(r))) << "a fresh $MCPP_HOME's first build does not build for wasm32-emscripten (row-pin fallback picked the row's own compiler as the host toolchain again): " << log;
        expect(fatal(s::lacks(log, "AssertionError"))) << "emcc.py's assertion is in the fresh-home log: " << log;
        expect(fatal(s::lacks(log, "host toolchain for build.mcpp: clang"))) << "the fresh-home host toolchain for build.mcpp was the Web row's own clang: " << log;
        expect(fatal(!s::contains_nocase(log, "features.h"))) << "features.h was reported missing while compiling the mcpp module (host toolchain has no C library attached): " << log;
        expect(fatal(q.exists("bp-env.txt"))) << "the build program did not run in the fresh home: " << log;
        host = recorded(q, "host");
        target = recorded(q, "target");
        expect(fatal(target == "wasm32-emscripten")) << "fresh-home MCPP_TARGET was '" << target << "'";
        expect(fatal(!host.empty() && !host.starts_with("wasm32"))) << "fresh-home MCPP_HOST was '" << host << "'";
        js.reset();
        for (const auto& f : s::find_files(q.at("target/wasm32-emscripten"), R"(bq\.js)"))
            if (f.generic_string().ends_with("/bin/bq.js")) js = f;
        expect(fatal(js.has_value())) << "no bin/bq.js in the fresh home: " << log;
        r = q.mcpp({"run", "--target", "wasm32-emscripten"}, fresh_quiet);
        expect(fatal(e2e::succeeded(r))) << "mcpp run failed in the fresh home: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), "^1-2-3$"))) << "the program did not print 1-2-3 in the fresh home: " << s::text(r);
        // PHASE 3: the same fresh home's native path
        q.remove("target");
        r = q.mcpp({"build"}, fresh_quiet);
        expect(fatal(e2e::succeeded(r))) << "the native build in the same fresh home regressed: " << s::text(r);
        std::optional<fs::path> native;
        for (const auto& f : s::find_files(q.at("target"), "bq"))
            if (f.generic_string().ends_with("/bin/bq")) { native = f; break; }
        expect(fatal(native.has_value())) << "no native bin/bq in the same fresh home: " << s::text(r);
        const auto out = s::run(*native);
        auto printed = out.out;
        while (printed.ends_with('\n')) printed.pop_back();
        expect(fatal(printed == "1-2-3")) << "the native bin/bq in the same fresh home did not print 1-2-3";
    };

    "981 a web link has the profiles level and the wasm exception model"_test[s::elf] = [] {
        // The profile's level reaches the link (-O2 release, -O0 dev); `exceptions = "wasm"`
        // compiles and links -fwasm-exceptions and catches; `true` keeps the JavaScript model;
        // another value is refused naming the values.
        if (!have_emsdk()) skip("981 -- no emsdk payload installed");
        s::project app(s::case_dir() / "app", {{"src/main.cpp", "import std;\nint main() {\n    try { throw std::runtime_error(\"boom\"); }\n    catch (std::exception const& e) { std::println(\"caught: {}\", e.what()); }\n}\n"}});
        auto write = [&](std::string_view value) {
            std::string m = "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n[target.wasm32-emscripten]\nrunner = [\"node\"]\n";
            if (!value.empty()) m += std::format("\n[target.'cfg(os = \"emscripten\")'.abi]\nexceptions = {}\n", value);
            app.write("mcpp.toml", m);
        };
        // The newest build.ninja of the row (`ls -t | head -1`).
        auto ninja = [&] {
            std::optional<fs::path> newest;
            for (const auto& f : s::find_files(app.at("target/wasm32-emscripten"), R"(build\.ninja)"))
                if (!f.generic_string().contains("/.build-mcpp/") && (!newest || fs::last_write_time(f) > fs::last_write_time(*newest))) newest = f;
            expect(fatal(newest.has_value())) << "no build.ninja";
            return s::read_file(*newest);
        };
        // 1
        write("");
        auto r = app.mcpp({"build", "--release", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "release build failed: " << s::text(r);
        expect(fatal(s::has_line(lines_starting(ninja(), "ldflags"), "(^| )-O2( |$)"))) << "the release link carries no -O2";
        r = app.mcpp({"build", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "dev build failed: " << s::text(r);
        expect(fatal(s::has_line(lines_starting(ninja(), "ldflags"), "(^| )-O0( |$)"))) << "the dev link carries no -O0";
        // 2
        write("\"wasm\"");
        r = app.mcpp({"build", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "the wasm-model build failed: " << s::text(r);
        auto n = ninja();
        expect(fatal(e2e::contains(lines_starting(n, "cxxflags"), "-fwasm-exceptions"))) << "-fwasm-exceptions is not compiled with";
        expect(fatal(e2e::contains(lines_starting(n, "ldflags"), "-fwasm-exceptions"))) << "-fwasm-exceptions is not linked with";
        expect(fatal(s::no_line(lines_starting(n, "cxxflags"), "(^| )-fexceptions( |$)"))) << "the JS model is also selected";
        r = app.mcpp({"run", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "the wasm-model program did not run: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), "^caught: boom$"))) << "the wasm-model program did not catch: " << s::text(r);
        // 3
        write("true");
        r = app.mcpp({"build", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "the js-model build failed: " << s::text(r);
        n = ninja();
        expect(fatal(s::has_line(lines_starting(n, "cxxflags"), "(^| )-fexceptions( |$)"))) << "true no longer selects -fexceptions";
        expect(fatal(s::lacks(lines_starting(n, "cxxflags"), "-fwasm-exceptions"))) << "true selects the wasm model";
        // 4
        write("\"seh\"");
        r = app.mcpp({"build", "--target", "wasm32-emscripten"});
        expect(fatal(!r)) << "exceptions = \"seh\" was accepted: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "\"wasm\" or \"js\""))) << "the refusal does not name the values: " << s::text(r);
    };

    "1091 an emscripten build catches and packs without its module"_test[s::elf] = [] {
        // The row's exception model applies where the project states none: the program catches
        // (N26). A link with -sSINGLE_FILE=1 writes no module: the build and a clean pack succeed,
        // and the module an earlier link wrote is removed, not packed (N33).
        if (!have_emsdk() || !s::on_path("node")) skip("1091 -- no emsdk payload or node on this machine");
        s::project app(s::case_dir() / "app", {{"src/main.cpp", "import std;\nint main() {\n    try { throw std::runtime_error(\"boom\"); }\n    catch (std::exception const& e) { std::println(\"caught: {}\", e.what()); }\n}\n"}});
        const std::string base = "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n[target.wasm32-emscripten]\nrunner = [\"node\"]\n";
        app.write("mcpp.toml", base);
        auto r = app.mcpp({"run", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r) && s::has_line(s::text(r), "^caught: boom$"))) << "the row's model did not catch: " << s::text(r);
        const auto bin = s::find_file(app.at("target/wasm32-emscripten"), "app.js");
        expect(fatal(bin.has_value())) << "no launcher";
        const auto module = bin->parent_path() / "app.wasm";
        expect(fatal(fs::exists(module))) << "the ordinary link wrote no module";
        app.write("mcpp.toml", base + "\n[target.wasm32-emscripten.build]\nldflags = [\"-sSINGLE_FILE=1\"]\n");
        r = app.mcpp({"build", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "a single-file web link failed: " << s::text(r);
        expect(fatal(!fs::exists(module))) << "the earlier link's module is still beside the launcher";
        const auto linked = fs::last_write_time(*bin);
        r = app.mcpp({"build", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "the second build failed: " << s::text(r);
        expect(fatal(fs::last_write_time(*bin) == linked)) << "a link without its module is linked again";
        r = app.mcpp({"pack", "--target", "wasm32-emscripten", "--pkg-format", "dir"});
        expect(fatal(e2e::succeeded(r))) << "a single-file web link did not pack: " << s::text(r);
        expect(fatal(!s::find_file(app.at("target/dist"), "app.wasm").has_value())) << "a module was packed";
    };

    "1155 every program of a web package packs with its module"_test[s::elf] = [] {
        // mcpp#1007: `--all-programs` on the web row ships each program's launcher with the module
        // its link wrote, not the module of the program named after the package alone.
        if (!have_emsdk()) skip("1155 -- no emsdk payload installed (looked under xim-x-emsdk/*/emscripten)");
        s::project app(s::case_dir() / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n[targets.other]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
                                               {"src/main.cpp", "import std;\nint main() { std::println(\"ok\"); return 0; }\n"}});
        auto r = app.mcpp({"pack", "--target", "wasm32-emscripten", "--all-programs", "--pkg-format", "dir"});
        expect(fatal(e2e::succeeded(r))) << "the web package's programs did not pack: " << s::text(r);
        const auto staged = app.at("target/dist/app-0.1.0-wasm32-emscripten");
        for (const auto* f : {"bin/app.js", "bin/app.wasm", "bin/other.js", "bin/other.wasm"})
            expect(fatal(fs::is_regular_file(staged / f))) << "the staged tree has no " << f;
    };

    "981b a web module with no program start links without main"_test[s::elf] = [] {
        // mcpp#981: a program whose page calls its exported functions states `main = false` on the
        // Web row. 1 the link takes the row's `link-without-main` (`--no-entry`) and writes the
        // launcher and the module, with no beginning from the desktop file (it fails to compile
        // under __EMSCRIPTEN__); 2 the module exports the function and no `main`; 3 `mcpp run`
        // refuses it, naming the file the build writes; 4 the build record's artifact has
        // `"main": false` and no `launch`.
        if (!have_emsdk() || !s::on_path("node")) skip("981b -- no emsdk payload or node on this machine");
        s::project app(s::case_dir() / "app", {
            {"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"app\"\nmain = \"platform/desktop/main.cpp\"\n\n"
                          "[target.'cfg(os = \"emscripten\")'.targets.app]\nmain = false\n"},
            {"platform/desktop/main.cpp", "extern \"C\" int app_value();\nint main() { return app_value() == 7 ? 0 : 1; }\n"
                                          "#ifdef __EMSCRIPTEN__\n#error the desktop beginning reached the Web module\n#endif\n"},
            {"src/exports.cpp", "#ifdef __EMSCRIPTEN__\n#include <emscripten/emscripten.h>\n#define APP_EXPORT EMSCRIPTEN_KEEPALIVE\n#else\n#define APP_EXPORT\n#endif\n"
                                "extern \"C\" APP_EXPORT int app_value() { return 7; }\n"}});
        auto r = app.mcpp({"build", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "1: the Web build failed: " << s::text(r);
        const auto launcher = s::find_file(app.at("target/wasm32-emscripten"), "app.js");
        expect(fatal(launcher.has_value())) << "1: no app.js";
        const auto module = launcher->parent_path() / "app.wasm";
        expect(fatal(fs::exists(module))) << "1: no app.wasm beside app.js";
        const auto graph = s::newest_file(app.at("target/wasm32-emscripten"), "build.ninja");
        expect(fatal(graph.has_value() && e2e::contains(s::read_file(*graph), "--no-entry"))) << "1: the link does not take --no-entry";
        const auto js = std::format("const fs=require('fs');WebAssembly.compile(fs.readFileSync('{}')).then(m=>"
                                    "console.log('exports:'+WebAssembly.Module.exports(m).map(e=>e.name).join(',')))",
                                    module.generic_string());
        const auto exports = s::last_starting(s::text(s::run(*s::on_path("node"), {"-e", js})), "exports:");
        // Each name between commas, so that a name is matched whole and never as a part of a
        // longer export's name.
        const std::string names = "," + (exports.starts_with("exports:") ? exports.substr(8) : std::string{}) + ",";
        expect(fatal(e2e::contains(names, ",app_value,"))) << "2: the module does not export app_value: " << exports;
        expect(fatal(!e2e::contains(names, ",main,") && !e2e::contains(names, ",__main_argc_argv,")
                     && !e2e::contains(names, ",_start,")))
            << "2: the module has a program start: " << exports;
        r = app.mcpp({"run", "--target", "wasm32-emscripten"});
        expect(fatal(r.started && r.status != 0)) << "3: mcpp run started a module with no program start: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "has no program start on wasm32-emscripten"))) << "3: the refusal: " << s::text(r);
        const auto record = s::json_file(launcher->parent_path().parent_path() / "result.json")["data"];
        bool seen = false;
        for (const auto& a : record["artifacts"]) {
            if (a.value("name", "") != "app") continue;
            seen = true;
            expect(fatal(a.contains("entry") && a["entry"].contains("main") && a["entry"]["main"] == false)) << "4: " << a.dump();
            expect(fatal(!a.contains("launch"))) << "4: a module with no program start has a launch: " << a.dump();
        }
        expect(fatal(seen)) << "4: the record has no artifact 'app': " << record.dump();
    };

    "1101 a stated name keeps the web row's launcher suffix"_test[s::elf] = [] {
        // The row's `.js` is part of loading (`exe-suffix-fixed`, design 2026-11-16 N48): a build
        // program that names the program `{name}` gets `app.js` beside `app.wasm`, and one that
        // names it `{name}.js` gets the same file, not `app.js.js`.
        if (!have_emsdk() || !s::on_path("node")) skip("1101 -- no emsdk payload or node on this machine");
        for (std::string_view pattern : {"{name}", "{name}.js"}) {
            s::project app(s::case_dir() / (pattern == "{name}" ? "bare" : "js"),
                           {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n[target.wasm32-emscripten]\nrunner = [\"node\"]\n"},
                            {"src/main.cpp", "import std;\nint main() { std::println(\"named\"); }\n"},
                            {"build.mcpp", std::format("import mcpp;\nint main() {{ mcpp::artifact_name(\"exe\", \"{}\"); return 0; }}\n", pattern)}});
            auto r = app.mcpp({"run", "--target", "wasm32-emscripten"});
            expect(fatal(e2e::succeeded(r) && s::has_line(s::text(r), "^named$"))) << pattern << ": " << s::text(r);
            const auto js = s::find_file(app.at("target/wasm32-emscripten"), "app.js");
            expect(fatal(js.has_value())) << pattern << ": no app.js";
            expect(fatal(fs::is_regular_file(js->parent_path() / "app.wasm"))) << pattern << ": no app.wasm beside app.js";
            expect(fatal(!fs::exists(js->parent_path() / "app"))) << pattern << ": a launcher without its suffix";
            expect(fatal(!fs::exists(js->parent_path() / "app.js.js"))) << pattern << ": the suffix was doubled";
        }
    };

    "931 a JS library an option names is a link input"_test[s::elf] = [] {
        // mcpp#931, design 2026-11-19 §6.2 rule A: the file after `=` in `--js-library=<file>` is
        // read by emcc, not by the linker, and is an input of the link; a changed library relinks
        // the program, which then answers with the new text.
        if (!have_emsdk() || !s::on_path("node")) skip("931 -- no emsdk payload or node on this machine");
        const auto work = s::case_dir();
        auto library = [&](int value) {
            s::project{work / "js", {{"val.js", std::format(
                "mergeInto(LibraryManager.library, {{ js_val: function() {{ return {}; }} }});\n", value)}}};
        };
        library(41);
        s::project app(work / "app", {{"mcpp.toml", std::format(
            "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n"
            "[target.wasm32-emscripten]\nrunner = [\"node\"]\n\n"
            "[target.wasm32-emscripten.build]\nldflags = [\"--js-library={}\"]\n",
            (work / "js/val.js").generic_string())},
            {"src/main.cpp", "import std;\nextern \"C\" int js_val();\nint main() { std::println(\"val {}\", js_val()); }\n"}});
        auto r = app.mcpp({"run", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r) && s::has_line(s::text(r), "^val 41$"))) << "the first run\n" << s::text(r);
        library(42);
        r = app.mcpp({"run", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "the second run\n" << s::text(r);
        expect(s::has_line(s::text(r), "^val 42$")) << "a changed --js-library file did not relink the program\n" << s::text(r);
    };

    "1197 the web row scans its units and archives with the payload's archiver"_test[s::elf] = [] {
        // Design 2026-12-21 D5: emsdk's built-in entry states its tools by role, `scan-deps`
        // (emscripten/emscan-deps) and `ar` (bin/llvm-ar), since neither is beside em++. A: a unit
        // whose import stands in an `#ifdef` block builds for wasm32-emscripten, read by the scan;
        // B: the graph scans through emscan-deps and archives with the payload's llvm-ar.
        if (!have_emsdk()) skip("no emsdk payload");
        auto lib = s::project({{"lib/mcpp.toml", "[package]\nname    = \"wlib\"\nversion = \"0.1.0\"\n\n[targets.wlib]\nkind = \"lib\"\n"},
                               {"lib/src/wlib.cppm", "export module wlib;\nexport int wlib_value() { return 7; }\n"},
                               {"app/mcpp.toml", "[package]\nname    = \"wapp\"\nversion = \"0.1.0\"\n\n[dependencies]\nwlib = { path = \"../lib\" }\n\n[build]\ndefines = [\"USE_LIB\"]\n"},
                               {"app/src/main.cpp", "#ifdef USE_LIB\nimport wlib;\n#endif\nint main() {\n#ifdef USE_LIB\n    return wlib_value() == 7 ? 0 : 1;\n#else\n    return 0;\n#endif\n}\n"}});
        const auto app = lib.at("app");
        auto r = s::mcpp({"build", "--target", "wasm32-emscripten"}, app);
        expect(fatal(e2e::succeeded(r))) << "A: the web build of a conditional import failed\n" << s::text(r);
        const auto graph = s::find_file(app / "target", "build.ninja");
        expect(fatal(graph.has_value())) << "no build.ninja";
        const auto text = s::read_file(*graph);
        expect(fatal(e2e::contains(text, "emscan-deps"))) << "B: the graph does not scan through emscan-deps";
        expect(fatal(e2e::contains(text, "llvm-ar"))) << "B: the graph does not archive with the payload's llvm-ar";
    };

    "1079 an emscripten rows longjmp model round trips"_test[s::elf] = [] {
        // `longjmp = "wasm"` makes a non-local exit over two call levels round-trip; on a Linux
        // row it is refused naming that row's os.
        if (!have_emsdk() || !s::on_path("node")) skip("1079 -- no emsdk payload or node on this machine");
        s::project app(s::case_dir() / "app", {{"mcpp.toml", "[package]\nname    = \"lj\"\nversion = \"0.1.0\"\n\n[targets.lj]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n[target.wasm32-emscripten]\nrunner = [\"node\"]\n\n"
                                                             "[target.'cfg(os = \"emscripten\")'.abi]\nlongjmp = \"wasm\"\n\n[target.'cfg(os = \"emscripten\")'.build]\nldflags = [\"-sSTACK_SIZE=1048576\"]\n"},
                                               {"src/main.c", R"(/* Emscripten's libc declares the sigsetjmp/siglongjmp aliases behind the
   feature macros, like every libc; the fixture states the one it needs. */
#define _GNU_SOURCE 1
#include <setjmp.h>
#include <stdio.h>

static jmp_buf home;

static void level_two(void) {
    volatile int kept = 7;
    siglongjmp(home, 1);
    (void)kept;
}

static void level_one(void) { level_two(); }

int main(void) {
    volatile int marker = 0;
    if (sigsetjmp(home, 1) == 0) {
        marker = 1;
        level_one();
        printf("unreachable\n");
        return 1;
    }
    /* The volatile locals of the frames unwound by the non-local exit. */
    if (marker != 1) { printf("marker lost\n"); return 2; }
    printf("round-trip\n");
    return 0;
}
)"}});
        auto r = app.mcpp({"build", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "the wasm build with longjmp = \"wasm\" failed: " << s::text(r);
        r = app.mcpp({"run", "--target", "wasm32-emscripten"});
        expect(fatal(e2e::succeeded(r))) << "the run failed -- the non-local exit did not round-trip: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), "^round-trip$"))) << "the program did not reach its end: " << s::text(r);
        app.write("mcpp.toml", "[package]\nname    = \"lj\"\nversion = \"0.1.0\"\n\n[targets.lj]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n[target.'cfg(os = \"linux\")'.abi]\nlongjmp = \"wasm\"\n");
        r = app.mcpp({"build", "--target", "x86_64-linux-musl"});
        expect(fatal(!r)) << "longjmp = \"wasm\" on a Linux row was accepted: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "not an Emscripten row"))) << "the refusal does not name the row's own os: " << s::text(r);
    };

    "1029 the long jump follows the exception model in every package"_test[s::elf] = [] {
        // Design 2026-11-27 §3.2.2 (mcpp#1029), the seven variants of M3: a C unit that calls
        // `setjmp` in the root package or in a path dependency, under the row's default, under
        // `exceptions = "wasm"` alone, under both members stated, and under `exceptions = "js"`.
        // Every one links and runs: the root's ABI is rendered into every package's C units, and
        // an unstated long-jump model follows the exception model whoever stated it.
        if (!have_emsdk() || !s::on_path("node")) skip("1029 -- no emsdk payload or node on this machine");
        const std::string jumper = "#include <setjmp.h>\nstatic jmp_buf env;\n"
                                   "static void away(void) { longjmp(env, 1); }\n"
                                   "int jumps(void) { if (setjmp(env) == 0) { away(); return 0; } return 1; }\n";
        const std::string program = "extern \"C\" int jumps();\nint main() { return jumps() == 1 ? 0 : 1; }\n";
        struct Variant { std::string_view name; bool inDependency; std::string_view abi; };
        const std::vector<Variant> variants{
            {"root, row default", false, ""},
            {"root, both stated", false, "exceptions = \"wasm\"\nlongjmp = \"wasm\"\n"},
            {"root, exceptions alone", false, "exceptions = \"wasm\"\n"},
            {"dependency, row default", true, ""},
            {"dependency, exceptions alone", true, "exceptions = \"wasm\"\n"},
            {"dependency, both stated", true, "exceptions = \"wasm\"\nlongjmp = \"wasm\"\n"},
            {"dependency, js", true, "exceptions = \"js\"\n"},
        };
        for (const auto& v : variants) {
            const auto dir = s::case_dir() / std::format("v{}", &v - variants.data());
            std::string manifest = "[package]\nname    = \"lj\"\nversion = \"0.1.0\"\n\n[target.wasm32-emscripten]\nrunner = [\"node\"]\n";
            if (!v.abi.empty()) manifest += std::format("\n[target.'cfg(os = \"emscripten\")'.abi]\n{}", v.abi);
            s::project app(dir / "app", {{"src/main.cpp", program}});
            if (v.inDependency) {
                s::project dep(dir / "jumper", {{"mcpp.toml", "[package]\nname    = \"jumper\"\nversion = \"0.1.0\"\n\n[targets.jumper]\nkind = \"lib\"\n"},
                                                {"src/jumper.c", jumper}});
                manifest += "\n[dependencies]\njumper = { path = \"../jumper\" }\n";
            } else {
                app.write("src/jumper.c", jumper);
            }
            app.write("mcpp.toml", manifest);
            const auto r = app.mcpp({"run", "--target", "wasm32-emscripten"});
            expect(e2e::succeeded(r)) << v.name << ": " << s::text(r);
        }
    };
}};

}  // namespace
