// What the module scanner reads: the walk pruned at `.mcpp`, defines that reach the scan, a
// private module fragment, a byte-order mark, an implementation unit in a module file, comments
// and raw strings, scan overrides of files a build excludes, a source named by a path that is
// not there, more include directories than a command line holds (formerly tests/e2e/113, 167, 634,
// 635, 636, 639, 1064; 1096, 1097, 1131).
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

bool failed(const e2e::outcome& r) { return r.started && r.status != 0; }

std::optional<fs::path> graph_of(const fs::path& root) {
    auto all = s::find_files(root / "target", R"(build\.ninja)");
    std::ranges::sort(all);
    for (const auto& f : all)
        if (!f.generic_string().contains("/.build-mcpp/")) return f;
    return std::nullopt;
}

// The first executable regular file under target named `name` (`find -type f -name <name> -perm -u+x`).
std::optional<fs::path> program(const s::project& p, std::string_view name) {
    auto all = s::find_files(p.at("target"), std::string(name));
    std::ranges::sort(all);
    for (const auto& f : all)
        if ((fs::status(f).permissions() & fs::perms::owner_exec) != fs::perms::none) return f;
    return std::nullopt;
}

// A program whose import stands inside `#ifdef USE_LIB`, built and run, its module edited and
// built again (e2e 1197): the importer follows the edit. `extra` are words of `mcpp build`;
// `program` says the row scans through a program driver (clang-scan-deps' command line).
void conditional_import_rebuilds(std::vector<std::string> extra, bool program) {
    s::project p({{"src/main.cpp", "#include <cstdio>\n#ifdef USE_LIB\nimport lib;\n#endif\nint main() {\n#ifdef USE_LIB\n    std::printf(\"lib %d\\n\", lib_value());\n#endif\n    return 0;\n}\n"},
                  {"src/lib.cppm", "export module lib;\nexport int lib_value() { return 42; }\n"},
                  {"mcpp.toml", "[package]\nname    = \"condscan\"\nversion = \"0.1.0\"\n\n[build]\nsources = [\"src/*.cpp\", \"src/*.cppm\"]\n"
                                "defines = [\"USE_LIB\"]\n\n[targets.condscan]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}});
    auto args = std::vector<std::string>{"run"};
    args.insert(args.end(), extra.begin(), extra.end());
    auto r = p.mcpp(args);
    expect(fatal(e2e::succeeded(r) && e2e::contains(s::text(r), "lib 42"))) << "A: the conditional import did not build and run\n" << s::text(r);
    const auto graph = s::find_file(p.at("target"), "build.ninja");
    expect(fatal(graph.has_value())) << "no build.ninja";
    const auto text = s::read_file(*graph);
    if (program)
        expect(fatal(e2e::contains(text, "--stdout-record -- $scan_deps -format=p1689 --")))
            << "B: the program driver's record is not taken from its standard output\n" << text;
    p.write("src/lib.cppm", "export module lib;\nexport int lib_value() { return 43; }\n");
    r = p.mcpp(args);
    expect(fatal(e2e::succeeded(r) && e2e::contains(s::text(r), "lib 43"))) << "C: the edit did not reach the importer\n" << s::text(r);
}

E2E scanner{"scanner", s::home_fixture, [] {
    "113 scanner mcpp dir prune"_test[s::gcc] = [] {
        // `.mcpp` is pruned from a glob walk: a file reachable only through its index link is not
        // compiled; a file whose name has no narrow spelling does not abort the build.
        s::project root({{"outside/sub/extra.cpp", "int main() { return 9; }   // double-defines main if the walk escapes\n"},
                         {"outside/sub/问题反馈.cpp", "int cjk_never_compiled() { return 2; }\n"},
                         {"proj/src/main.cpp", "int main() { return 0; }\n"},
                         {"proj/mcpp.toml", "[package]\nname = \"prunetest\"\nversion = \"0.1.0\"\n[build]\nsources = [\"**/*.cpp\"]\n"}});
        fs::create_directories(root.at("proj/.mcpp/.xlings/data"));
        fs::create_directory_symlink(root.at("outside"), root.at("proj/.mcpp/.xlings/data/compat"));
        auto r = root.mcpp_in("proj", {"build"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        r = root.mcpp_in("proj", {"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
    };

    "167 build defines module scan"_test = [] {
        // [build].defines reach the scan and the compile of module and ordinary units (a value,
        // a value with a space), a cfg section adds to them, a dependency keeps its own, and an
        // unknown [build] key warns (and is refused under --strict).
        s::project root({{"scan/src/lib.cppm", "export module lib;\nexport int lib_value() { return 42; }\n"},
                         {"scan/src/mid.cppm", "export module mid;\n#ifdef USE_LIB\nimport lib;\n#else\n#error \"[build].defines did not reach the module interface unit mid.cppm\"\n#endif\nexport int mid_value() { return lib_value(); }\n"},
                         {"scan/src/main.cpp", R"(import mid;
// The same macro must reach an ordinary TU, and must carry a value and a
// value CONTAINING A SPACE (the -D quoting path, where the space is part of
// one argv token rather than a token boundary — mcpp#234).
#ifndef USE_LIB
#error "[build].defines did not reach main.cpp"
#endif
#if LEVEL != 3
#error "[build].defines dropped or mangled a NAME=value entry"
#endif
BIGINT wide = 1;
int main() { return (mid_value() == 42 && wide == 1) ? 0 : 1; }
)"},
                         {"scan/mcpp.toml", R"([package]
name    = "scan"
version = "0.1.0"
[build]
defines = ["USE_LIB", "LEVEL=3", "BIGINT=long long"]
[scan_overrides."src/lib.cppm"]
provides = ["lib"]
[scan_overrides."src/mid.cppm"]
provides = ["mid"]
imports  = ["lib"]
[scan_overrides."src/main.cpp"]
imports  = ["mid"]
)"},
                         {"cond/src/main.cpp", R"(#if (defined(COND_LINUX) + defined(COND_MACOS) + defined(COND_WIN)) != 1
#error "exactly one conditional [build].defines entry must apply on any host"
#endif
#ifndef BASE_DEFINE
#error "the unconditional [build].defines entry was lost when a cfg section merged"
#endif
int main() { return 0; }
)"},
                         {"cond/mcpp.toml", R"([package]
name    = "cond"
version = "0.1.0"
[build]
defines = ["BASE_DEFINE"]
[target.'cfg(linux)'.build]
defines = ["COND_LINUX"]
[target.'cfg(macos)'.build]
defines = ["COND_MACOS"]
[target.'cfg(windows)'.build]
defines = ["COND_WIN"]
)"},
                         {"dep/src/dep.cppm", "export module dep;\n#ifndef DEP_OWN_DEFINE\n#error \"the dependency's own [build].defines did not reach its module unit\"\n#endif\nexport int dep_value() { return 7; }\n"},
                         {"dep/mcpp.toml", "[package]\nname    = \"dep\"\nversion = \"0.1.0\"\n[build]\ndefines = [\"DEP_OWN_DEFINE\"]\n[targets.dep]\nkind = \"lib\"\n"},
                         {"app/src/main.cpp", "import dep;\n// A dependency's defines are PRIVATE build inputs — they must not leak into\n// the consumer (propagating macros is what feature `defines` are for).\n#ifdef DEP_OWN_DEFINE\n#error \"a dependency's [build].defines leaked into the consumer\"\n#endif\nint main() { return dep_value() == 7 ? 0 : 1; }\n"},
                         {"app/mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n[dependencies]\ndep = { path = \"../dep\" }\n"},
                         {"unknown/src/main.cpp", "int main() { return 0; }\n"},
                         {"unknown/mcpp.toml", "[package]\nname    = \"unknown\"\nversion = \"0.1.0\"\n[build]\ndefnes = [\"TYPO\"]\n"}});
        auto r = root.mcpp_in("scan", {"build"});
        expect(fatal(e2e::succeeded(r))) << "[build].defines did not reach the scan and/or the compile\n" << s::text(r);
        r = root.mcpp_in("scan", {"run"});
        expect(fatal(e2e::succeeded(r))) << "built binary did not run\n" << s::text(r);
        r = root.mcpp_in("cond", {"build"});
        expect(fatal(e2e::succeeded(r))) << "conditional [build].defines did not reach the TU\n" << s::text(r);
        r = root.mcpp_in("app", {"build"});
        expect(fatal(e2e::succeeded(r))) << "a dependency's [build].defines did not reach its own TUs\n" << s::text(r);
        // MCPP_VERIFY_MODGRAPH=1 audits every unit's planned imports against its scan, not only
        // those an override states: a unit that imports nothing is held to that (docs/04 §2.8).
        fs::remove_all(root.at("cond/target"));
        r = root.mcpp_in("cond", {"build"}, {.env = {{"MCPP_VERIFY_MODGRAPH", "1"}}});
        expect(fatal(e2e::succeeded(r))) << "a unit whose plan its scan confirms failed the audit\n" << s::text(r);
        const auto graphs = s::find_files(root.at("cond/target"), R"(build\.ninja)");
        expect(fatal(!graphs.empty() && e2e::contains(s::read_file(graphs.front()), "--expect-none")))
            << "the unit that imports nothing was not audited";
        r = root.mcpp_in("unknown", {"build"});
        expect(fatal(e2e::succeeded(r))) << "an unknown [build] key must warn, not fail the build\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "defnes"))) << "unknown [build] key 'defnes' was dropped in silence\n" << s::text(r);
        r = root.mcpp_in("unknown", {"build", "--strict"});
        expect(fatal(failed(r))) << "--strict must reject an unknown [build] key\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "defnes"))) << "--strict rejection did not name the offending key\n" << s::text(r);
    };

    "634 a private module fragment is not a partition"_test[s::gcc] = [] {
        // `module : private;` and `module :private;` are scanned as a fragment: no partition, no
        // malformed name, a module edge; the program runs, or the compiler declines at line 4.
        int k = 0;
        for (std::string_view spelling : {"module : private;", "module :private;"}) {
            s::project p(s::case_dir() / std::format("proj{}", k++),
                         {{"src/main.cpp", "import pf;\nint main() { return pf() == 42 ? 0 : 1; }\n"},
                          {"mcpp.toml", "[package]\nname    = \"pf\"\nversion = \"0.1.0\"\n"}});
            p.write("src/pf.cppm", std::format("export module pf;\nexport int pf();\n\n{}\n\nint pf() {{ return 42; }}\n", spelling));
            auto r = p.mcpp({"build"});
            const auto log = s::text(r);
            expect(fatal(s::lacks(log, "cannot also provide"))) << "[" << spelling << "]: the private module fragment was read as a partition\n" << log;
            expect(fatal(s::lacks(log, "is not a module name"))) << "[" << spelling << "]: the fragment was rejected as a malformed identity\n" << log;
            const auto graph = graph_of(p.dir());
            expect(fatal(graph.has_value())) << "[" << spelling << "]: no build graph was written\n" << log;
            expect(fatal(s::has_line(s::read_file(*graph), R"(cxx_module .*pf\.cppm)"))) << "[" << spelling << "]: no module edge for pf.cppm";
            if (r.status == 0) {
                const auto bin = program(p, "pf");
                expect(fatal(bin.has_value())) << "[" << spelling << "]: build succeeded with no binary";
                expect(fatal(e2e::succeeded(s::run(*bin)))) << "[" << spelling << "]: the program did not return 42";
            } else {
                expect(fatal(e2e::contains(log, "pf.cppm:4"))) << "[" << spelling << "]: build failed, but not at the fragment\n" << log;
                expect(fatal(s::lacks(log, "scanner errors"))) << "[" << spelling << "]: mcpp's own scan refused the file\n" << log;
            }
        }
    };

    "635 a byte order mark does not hide a module"_test[s::gcc] = [] {
        // A module interface and a manifest that begin with a UTF-8 byte-order mark are read.
        const std::string bom = "\xEF\xBB\xBF";
        s::project p({{"src/main.cpp", "import bom;\nint main() { return bom() == 42 ? 0 : 1; }\n"},
                      {"mcpp.toml", "[package]\nname    = \"bomtest\"\nversion = \"0.1.0\"\n"}});
        p.write("src/bom.cppm", bom + "export module bom;\nexport int bom() { return 42; }\n");
        expect(fatal(p.read("src/bom.cppm").starts_with(bom))) << "the fixture lost its byte-order mark; this test would pass vacuously";
        auto r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "a BOM'd module interface did not build\n" << s::text(r);
        expect(fatal(s::lacks(s::text(r), "imported but not provided"))) << "the module declaration behind the BOM was not seen";
        const auto bin = program(p, "bomtest");
        expect(fatal(bin.has_value())) << "no binary";
        expect(fatal(e2e::succeeded(s::run(*bin)))) << "the program did not return 42";
        p.write("mcpp.toml", bom + "[package]\nname    = \"bomtest\"\nversion = \"0.1.0\"\n");
        p.remove("target");
        r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "a BOM'd mcpp.toml was not read\n" << s::text(r);
    };

    "636 a module extension file need not provide a module"_test[s::gcc] = [] {
        // An implementation unit in a .cppm builds; every module edge states its language; no
        // empty -fmodule-output= reaches the graph.
        s::project p({{"src/foo.cppm", "export module foo;\nexport int foo();\n"},
                      {"src/foo_impl.cppm", "module foo;\nint foo() { return 5; }\n"},
                      {"src/main.cpp", "import foo;\nint main() { return foo() == 5 ? 0 : 1; }\n"},
                      {"mcpp.toml", "[package]\nname    = \"implunit\"\nversion = \"0.1.0\"\n"}});
        auto r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "an implementation unit in a .cppm did not build\n" << s::text(r);
        const auto bin = program(p, "implunit");
        expect(fatal(bin.has_value())) << "no binary";
        expect(fatal(e2e::succeeded(s::run(*bin)))) << "the program did not return 5";
        const auto graph = graph_of(p.dir());
        expect(fatal(graph.has_value())) << "no build graph";
        const auto text = s::read_file(*graph);
        const auto edges = s::count_lines(text, " : cxx_module ");
        const auto langs = s::count_matching(text, "^  module_lang =");
        expect(fatal(edges >= 2u)) << "expected at least 2 module edges, found " << edges;
        expect(fatal(edges == langs)) << edges << " module edges but " << langs << " stated a language";
        expect(fatal(s::no_line(text, R"(-fmodule-output=(\s|$))"))) << "an empty -fmodule-output= reached the graph";
    };

    "639 the scanner does not read inside a comment"_test[s::gcc] = [] {
        // A comment's body is neither a module declaration nor an import, a comment opens no raw
        // string, code after a closed comment is code, a raw string's body is not code, and no
        // BMI edge exists for a module named only in a comment.
        int n = 0;
        const auto sees_import = [&](std::string_view source) {
            s::project p(s::case_dir() / std::format("s{}", n++),
                         {{"mcpp.toml", "[package]\nname = \"s\"\nversion = \"0.1.0\"\n"}, {"src/main.cpp", source}});
            return s::text(p.mcpp({"build"})).contains("imported but not provided");
        };
        s::project refusal(s::case_dir() / "refusal",
                           {{"mcpp.toml", "[package]\nname = \"r\"\nversion = \"0.1.0\"\n"}, {"src/main.cpp", "/*\n  module (exe)\n*/\nint main() { return 0; }\n"}});
        auto r = refusal.mcpp({"build"});
        expect(e2e::succeeded(r) && s::lacks(s::text(r), "scanner errors")) << "the four-line file from the issue was refused:\n" << s::text(r);
        expect(!sees_import("/*\n  import x;\n*/\nint main() { return 0; }\n")) << "a block comment's body is not an import — the scanner recorded an import that is not code";
        expect(sees_import("// R\"(\nimport x;\nint main() { return 0; }\n")) << "a // comment does not open a raw string — the scanner did not record the import";
        expect(sees_import("/*\n  R\"(\n*/\nimport x;\nint main() { return 0; }\n")) << "a block comment does not open a raw string — the scanner did not record the import";
        expect(sees_import("/* */ import x;\nint main() { return 0; }\n")) << "code after a closed block comment is still code — the scanner did not record the import";
        expect(sees_import("const char* s = \"a /* b\";\nimport x;\nint main() { return 0; }\n")) << "a /* inside a string literal opens nothing — the scanner did not record the import";
        expect(!sees_import("const char* s = R\"(\nimport x;\n)\";\nint main() { return 0; }\n")) << "a raw-string body is still not code — the scanner recorded an import that is not code";
        s::project g(s::case_dir() / "graph",
                     {{"mcpp.toml", "[package]\nname = \"g\"\nversion = \"0.1.0\"\n"}, {"src/main.cpp", "/*\n  export module y;\n*/\nint main() { return 0; }\n"}});
        (void)g.mcpp({"build"});
        const auto graphs = s::find_files(g.at("target"), R"(build\.ninja)");
        expect(fatal(!graphs.empty())) << "no build.ninja was generated";
        auto first = graphs;
        std::ranges::sort(first);
        expect(s::no_line(s::read_file(first.front()), R"(y\.gcm|y\.pcm|y\.ifc)")) << "the graph names a BMI for 'y', which only a comment mentions";
    };

    "1064 a scan override of a file this build excludes is kept"_test[s::llvm] = [] {
        // Overrides of a file a feature leaves out and of one a target rule removes are kept;
        // with the feature on the overridden unit builds; a glob naming no file is refused.
        const auto tc = "llvm@" + s::llvm_version();
        s::project p({{"mcpp.toml", R"([package]
name    = "sorepro"
version = "0.1.0"
[build]
sources = ["src/core.cppm", "src/extra.cppm", "src/only_elsewhere.cppm"]
[features]
default = []
[features.extra]
sources = ["src/extra.cppm"]
[target.'cfg(unix)'.build]
sources = ["!src/only_elsewhere.cppm"]
[scan_overrides."src/extra.cppm"]
provides = ["sorepro.extra"]
imports  = []
[scan_overrides."src/only_elsewhere.cppm"]
provides = ["sorepro.elsewhere"]
imports  = []
[lib]
path = "src/core.cppm"
)"},
                      {"src/core.cppm", "export module sorepro; export int core() { return 1; }\n"},
                      {"src/extra.cppm", "module;\n#ifdef SOREPRO_USE_STD_MODULE\nimport std;\n#endif\nexport module sorepro.extra;\nexport int extra() { return 2; }\n"},
                      {"src/only_elsewhere.cppm", "module;\n#ifdef SOREPRO_USE_STD_MODULE\nimport std;\n#endif\nexport module sorepro.elsewhere;\nexport int elsewhere() { return 3; }\n"}});
        auto r = p.mcpp({"build", "--toolchain", tc});
        expect(fatal(e2e::succeeded(r))) << "the build with the feature off failed\n" << s::text(r);
        r = p.mcpp({"build", "--toolchain", tc, "--features", "extra"});
        expect(fatal(e2e::succeeded(r))) << "the build with the feature on failed\n" << s::text(r);
        p.write("mcpp.toml", p.read("mcpp.toml") + "[scan_overrides.\"src/nowhere.cppm\"]\nprovides = [\"sorepro.nowhere\"]\nimports  = []\n");
        r = p.mcpp({"build", "--toolchain", tc});
        expect(fatal(failed(r))) << "a glob naming no file was accepted\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "scan_overrides glob 'src/nowhere.cppm' matches no file of the package"))) << "the refusal does not name the glob\n" << s::text(r);
    };

    "1096 a source named by its path that is not there is refused"_test[s::gcc] = [] {
        // #938: an entry without a pattern names one file; a missing one is refused with the table
        // that states it, before an importer fails. A pattern that matches nothing is not.
        s::project p({{"mcpp.toml", R"([package]
name    = "s1096"
version = "0.1.0"
[targets.s1096]
kind = "lib"
[build]
sources = ["src/*/*.cppm", "src/none/*.cppm"]
[target.'cfg(unix)'.build]
sources = ["src/target/unix/target.cppm"]
)"},
                      {"src/core/s1096.cppm", "export module s1096;\nexport import s1096.target;\n"}});
        auto r = p.mcpp({"build"});
        expect(fatal(failed(r))) << "a missing file named by its path was accepted\n" << s::text(r);
        expect(e2e::contains(s::text(r), R"([target.'cfg(unix)'.build] sources: "src/target/unix/target.cppm" names no file)"))
            << "the refusal does not name the table and the path\n" << s::text(r);
        expect(!e2e::contains(s::text(r), "src/none/")) << "a pattern that matches nothing was refused";
        expect(!e2e::contains(s::text(r), "failed to read compiled module")) << "the build reached an importer";
        p.write("src/target/unix/target.cppm", "export module s1096.target;\nexport int t() { return 1; }\n");
        r = p.mcpp({"build"});
        expect(e2e::succeeded(r)) << "the build with the file in place failed\n" << s::text(r);
    };

    "1097 a fetched package's source named by its path that is not there is a warning"_test[s::gcc][s::fresh_sandbox] = [] {
        // #938, the other side: the entry is in a package fetched into a store, which its consumer
        // cannot change. The build is not refused; a warning names the entry.
        s::project p({{"local-index/pkgs/a/acme.gone.lua", R"(package = {
    spec = "1", namespace = "acme", name = "acme.gone",
    description = "fixture", licenses = {"MIT"}, type = "package",
    xpm = {
        linux   = { ["1.0.0"] = { url = "u", sha256 = "0" } },
        macosx  = { ["1.0.0"] = { url = "u", sha256 = "0" } },
        windows = { ["1.0.0"] = { url = "u", sha256 = "0" } },
    },
    mcpp = { language = "c++23", import_std = false, sources = { "src/gone.cppm", "src/absent.cpp" },
             targets = { ["gone"] = { kind = "lib" } }, deps = {} },
}
)"},
                      {".mcpp/.xlings/data/xpkgs/acme.gone/1.0.0/src/gone.cppm", "export module gone;\nexport int gone_value() { return 3; }\n"},
                      {"src/main.cpp", "import gone;\nint main() { return gone_value() == 3 ? 0 : 1; }\n"},
                      {"mcpp.toml", "[package]\nname    = \"s1097\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { path = \"local-index\" }\n\n[dependencies.acme]\ngone = \"1.0.0\"\n\n[targets.s1097]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}});
        auto r = p.mcpp({"build"}, {.where = s::home::inherited});
        expect(fatal(e2e::succeeded(r))) << "a fetched package's missing file refused the build\n" << s::text(r);
        expect(e2e::contains(s::text(r), R"("src/absent.cpp" names no file)"))
            << "no warning names the entry\n" << s::text(r);
    };

    "1172 a conditional import follows its condition"_test[s::gcc] = [] {
        // mcpp#1026 (docs/04, docs/20): a unit whose `import` stands in an `#ifdef` block takes its
        // imports from the compiler's scan with its own compile words. The macro undefined, the
        // module is not imported and need not exist; defined, it is imported and the program uses
        // it. A header unit in such a block is still refused.
        s::project p({{"src/main.cpp", "#ifdef USE_LIB\nimport lib;\n#endif\nint main() {\n#ifdef USE_LIB\n    return lib_value() == 42 ? 0 : 1;\n#else\n    return 0;\n#endif\n}\n"}});
        auto manifest = [&](std::string_view build) {
            p.write("mcpp.toml", std::format("[package]\nname    = \"condimp\"\nversion = \"0.1.0\"\n\n[build]\n{}\n\n[targets.condimp]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", build));
        };
        manifest("sources = [\"src/*.cpp\"]");
        auto r = p.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << "the build with the macro undefined failed\n" << s::text(r);
        p.write("src/lib.cppm", "export module lib;\nexport int lib_value() { return 42; }\n");
        manifest("sources = [\"src/*.cpp\", \"src/*.cppm\"]\ndefines = [\"USE_LIB\"]");
        r = p.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << "the build with the macro defined failed\n" << s::text(r);
        p.write("src/h.hpp", "#pragma once\n");
        p.write("src/main.cpp", "#ifdef USE_LIB\nimport \"h.hpp\";\n#endif\nint main() { return 0; }\n");
        r = p.mcpp({"build"});
        expect(fatal(!e2e::succeeded(r))) << "a header unit in a conditional block was accepted";
        expect(e2e::contains(s::text(r), "header units")) << s::text(r);
    };

    "a conditional import beside a private module fragment is read of the units the source is compiled as"_test[s::gcc] = [] {
        // mcpp#1151 (SPEC-019 §5). GCC refuses a source with `module :private;`, which the build
        // compiles as two units; the compiler's scan of a conditional import was given the source as
        // written. A: a condition above the fragment, and one inside it, each true and each false;
        // B: a description, which keeps the source, names the imports of the interface alone as its own.
        s::project p({{"src/zz.cppm", "export module zz;\nexport int zz() { return 40; }\n"},
                      {"src/yy.cppm", "export module yy;\nexport int yy() { return 2; }\n"},
                      {"src/main.cpp", "import a;\nint main() { return a() == WANT ? 0 : 1; }\n"},
                      {"src/a.cppm", "export module a;\n#if defined(ABOVE)\nimport zz;\n#endif\nexport int a();\nmodule :private;\n"
                                     "#if defined(INSIDE)\nimport yy;\n#endif\nint a() {\n    int n = 0;\n#if defined(ABOVE)\n    n += zz();\n#endif\n"
                                     "#if defined(INSIDE)\n    n += yy();\n#endif\n    return n;\n}\n"}});
        for (const auto& [defines, want] : std::vector<std::pair<std::string, int>>{
                 {"", 0}, {", \"ABOVE\"", 40}, {", \"INSIDE\"", 2}, {", \"ABOVE\", \"INSIDE\"", 42}}) {
            p.write("mcpp.toml", std::format("[package]\nname    = \"fragment\"\nversion = \"0.1.0\"\n\n[build]\ndefines = [\"WANT={}\"{}]\n", want, defines));
            const auto r = p.mcpp({"run"});
            expect(e2e::succeeded(r)) << "A: defines" << defines << "\n" << s::text(r);
        }
        const auto r = p.mcpp({"emit", "build-database"});
        expect(fatal(e2e::succeeded(r))) << "B: " << s::text(r);
        expect(e2e::contains(r.out, "zz")) << "B: the interface's import is not in the description";
    };

    "1197 a conditional import is read by the row's scan and an edit rebuilds it"_test[s::llvm] = [] {
        // Design 2026-12-21 D5: one P1689 backend, three drivers from one assembler, used at plan
        // time and on the scan edges. On a clang row the program driver's record is its standard
        // output, published by the compiler executor (no `-o` in the scan command). A: a unit
        // whose import stands in an `#ifdef` block builds and runs; B: the scan rule takes the
        // record from standard output; C: an edit of the imported module rebuilds its importer.
        conditional_import_rebuilds({"--toolchain", "llvm@" + s::llvm_version()}, true);
    };

    "1197 a conditional import is read by cl.exe's scan at plan time"_test[s::msvc] = [] {
        // The same on the MSVC row: `/scanDependencies` from the same assembler, with the
        // toolchain's environment, where the plan refused such a unit before.
        conditional_import_rebuilds({"--toolchain", "msvc"}, false);
    };

    "1131 a conditional import is scanned where the include directories exceed a Windows command line"_test[s::llvm] = [] {
        // The plan's scan of a unit whose import stands in an `#ifdef` block takes the unit's own
        // words. 500 include directories are more than the 32 767 characters Windows starts a
        // program with; the scan names them in a file there, as the compiles do.
        s::project p({{"src/main.cpp", "#ifdef USE_LIB\nimport lib;\n#endif\n#include \"last.h\"\nint main() { return lib_value() == LAST ? 0 : 1; }\n"},
                      {"src/lib.cppm", "export module lib;\nexport int lib_value() { return 42; }\n"}});
        std::string directories;
        std::string last;
        for (int i = 0; i < 500; ++i) {
            last = std::format("include/{:03}_a_directory_of_headers_whose_name_is_as_long_as_a_path_often_is", i);
            fs::create_directories(p.at(last));
            directories += std::format("\"{}\", ", last);
        }
        p.write(last + "/last.h", "#define LAST 42\n");
        p.write("mcpp.toml", std::format("[package]\nname    = \"wide\"\nversion = \"0.1.0\"\n\n[build]\nsources = [\"src/*.cpp\", \"src/*.cppm\"]\n"
                                         "defines = [\"USE_LIB\"]\ninclude_dirs = [{}]\n\n[targets.wide]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", directories));
        const auto r = p.mcpp({"run"});
        expect(e2e::succeeded(r)) << s::text(r).substr(0, 4000);
    };
    "1103 a conditional import is scanned for the target it is built for"_test[s::llvm] = [] {
        // The compiler's scan of a unit whose import stands in an `#ifdef` block (mcpp#1026) is the
        // compile's, target included: aarch64-openkal's words (`-ffixed-x18`) were read for the
        // host's target and refused, which stopped xlings' aarch64 image at the mwrap collection's
        // umbrella module.
        s::project p({{"src/main.cpp", "#ifdef USE_LIB\nimport lib;\n#endif\nint main() {\n#ifdef USE_LIB\n    return lib_value() == 42 ? 0 : 1;\n#else\n    return 0;\n#endif\n}\n"},
                      {"src/lib.cppm", "export module lib;\nexport int lib_value() { return 42; }\n"},
                      {"mcpp.toml", "[package]\nname    = \"condimp\"\nversion = \"0.1.0\"\n\n[build]\nsources = [\"src/*.cpp\", \"src/*.cppm\"]\n"
                                    "defines = [\"USE_LIB\"]\n\n[targets.condimp]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}});
        auto r = p.mcpp({"build", "--target", "aarch64-openkal"});
        if (!e2e::succeeded(r) && e2e::contains(s::text(r), "not reachable")) skip("the openkal packages are not reachable from here");
        expect(fatal(e2e::succeeded(r))) << "the aarch64 build of a conditional import failed\n" << s::text(r);
        expect(!e2e::contains(s::text(r), "for target 'x86_64")) << s::text(r);
    };
}};

}  // namespace
