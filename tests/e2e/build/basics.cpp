// The build basics: a new project built and run, incremental rebuilds, static and shared
// libraries, convention mode, C sources, profiles, serial and concurrent plans, parent-directory
// glob inputs, a workspace root's profile by position, release path trimming and NDEBUG, one
// variant per program (formerly tests/e2e/02, 04, 07, 08, 25, 26, 68, 87, 861, 882, 894, 929,
// 1003).
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

// SPEC-019 §9: the tip of a failure at a source built as two units. `toolchain` is the arguments
// that choose the compiler; `check` is the value of `private_fragment` that checks the entry there
// (GCC cannot build a fragment as written, so its check is the rule before the conditions).
void fragment_tip(const std::vector<std::string>& toolchain, std::string_view check, bool gcc) {
    auto p = s::project::scaffold("tipfrag");
    const auto args = [&](std::vector<std::string> a) {
        a.insert(a.end(), toolchain.begin(), toolchain.end());
        return a;
    };
    // A condition before the fragment: only the rule before the conditions refuses it.
    const auto unit = [](std::string_view fragment) {
        return std::format("export module c;\n#ifndef NEVER_DEFINED\nexport int c_val();\n#endif\nmodule :private;\n{}\n", fragment);
    };
    p.write("src/c.cppm", unit("int c_val() { return 1; }"));
    p.write("src/b.cppm", "export module b;\nimport c;\nexport inline int b_inl() { return c_val(); }\n");
    p.write("src/main.cpp", "import std;\nimport b;\nint main() { std::println(\"value {}\", b_inl()); }\n");
    auto r = p.mcpp(args({"build"}));
    expect(fatal(e2e::succeeded(r))) << "A: " << s::text(r);
    expect(s::lacks(s::text(r), "was built as two units")) << "A: a build that succeeded gave a tip: " << s::text(r);

    p.write("src/c.cppm", unit("int c_val() { return undeclared_name; }"));
    r = p.mcpp(args({"build"}));
    expect(fatal(!e2e::succeeded(r))) << "B: a fragment that does not compile built";
    const auto text = s::text(r);
    expect(e2e::contains(text, "c.cppm was built as two units (private-fragment), and one of them failed")) << "B: the failure gives no tip: " << text;
    expect(e2e::contains(text, std::format("MCPP_PRIVATE_FRAGMENT={} mcpp build", check))) << "B: the tip does not give the check: " << text;
    expect(e2e::contains(text, std::format("[build] private_fragment = \"{}\" keeps it", check))) << "B: " << text;
    expect(e2e::contains(text, "MCPP_BUILDOPT=off turns every optimization off for one run")) << "B: " << text;
    r = p.mcpp(args({"build", "--quiet"}));
    expect(s::lacks(s::text(r), "was built as two units")) << "C: --quiet gave a tip: " << s::text(r);

    // The invocation the tip gives turns that entry off, and nothing else: the units are the
    // source as written (clang), or the source under the rule before the conditions (GCC, which
    // cannot build a fragment as written and says so).
    p.write("src/c.cppm", unit("int c_val() { return 1; }"));
    r = p.mcpp(args({"build", "--verbose"}), s::options{.env = {{"MCPP_PRIVATE_FRAGMENT", std::string(check)}}});
    if (gcc) {
        expect(e2e::contains(s::text(r), "this compiler does not build one as written")) << "D: " << s::text(r);
        expect(e2e::contains(s::text(r), "built as written (line 2: a preprocessor directive")) << "D: " << s::text(r);
    } else {
        expect(fatal(e2e::succeeded(r))) << "D: " << s::text(r);
        expect(s::lacks(s::text(r), "c.private")) << "D: the check left the fragment a unit of its own: " << s::text(r);
    }
    // The check is one invocation: the build after it, with no edit, is the one before it,
    // whether the check built or failed. (A graph written by a build that failed was replayed
    // under the record of the build before it, and failed the same way.)
    r = p.mcpp(args({"build", "--verbose"}));
    expect(fatal(e2e::succeeded(r))) << "D: the build after the check is not the one before it: " << s::text(r);
    expect(e2e::contains(s::text(r), "c.private")) << "D: the build after the check left the source as the check built it: " << s::text(r);

    // An error of a file the entry did not act on says nothing of it.
    p.write("src/c.cppm", unit("int c_val() { return 1; }"));
    p.write("src/extra.cpp", "int broken( { }\n");
    r = p.mcpp(args({"build"}));
    expect(fatal(!e2e::succeeded(r))) << "E: " << s::text(r);
    expect(s::lacks(s::text(r), "was built as two units") && s::lacks(s::text(r), "MCPP_PRIVATE_FRAGMENT")) << "E: an unrelated failure gave the tip: " << s::text(r);
    p.remove("src/extra.cpp");

    // A link says so weakly: it cannot say which unit.
    p.write("src/c.cppm", "export module c;\nexport int c_val();\nexport int missing();\nmodule :private;\nint c_val() { return 1; }\n");
    p.write("src/b.cppm", "export module b;\nimport c;\nexport inline int b_inl() { return c_val() + missing(); }\n");
    r = p.mcpp(args({"build"}));
    expect(fatal(!e2e::succeeded(r))) << "F: " << s::text(r);
    expect(e2e::contains(s::text(r), "the link failed, and 1 source(s) of this build are built as two units (private-fragment)")) << "F: " << s::text(r);
}

bool failed(const e2e::outcome& r) { return r.started && r.status != 0; }

// The first build.ninja of the project's target, outside the build program's tree.
std::optional<fs::path> graph_of(const s::project& p) {
    for (const auto& f : s::find_files(p.at("target"), R"(build\.ninja)"))
        if (f.generic_string().find("/.build-mcpp/") == std::string::npos) return f;
    return std::nullopt;
}

// The text of the project's build.ninja (the case fails when there is none).
std::string graph_text(const s::project& p) {
    const auto g = graph_of(p);
    expect(fatal(g.has_value())) << "no build.ninja generated";
    return s::read_file(*g);
}

// The entries of `dir`, sorted (`ls -d <dir>/*`).
std::vector<fs::path> entries(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    if (fs::is_directory(dir, ec))
        for (const auto& e : fs::directory_iterator(dir)) out.push_back(e.path());
    std::ranges::sort(out);
    return out;
}

// `[ -x file ]`.
bool executable(const fs::path& f) {
    std::error_code ec;
    return fs::is_regular_file(f, ec) && (fs::status(f, ec).permissions() & fs::perms::owner_exec) != fs::perms::none;
}

// A program's standard output without its trailing newline (`$(program)`).
std::string output_of(const fs::path& program) {
    auto out = s::run(program).out;
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

// The lines of `text` (`while read line`).
std::vector<std::string> lines_of(std::string_view text) {
    std::vector<std::string> out;
    std::istringstream in{std::string(text)};
    for (std::string l; std::getline(in, l);) out.push_back(l);
    return out;
}

using s::touch;

// The first file under `root` whose path ends with `tail` (`find <root> -path '*<tail>'`).
std::optional<fs::path> path_ending(const fs::path& root, std::string_view tail) {
    for (const auto& f : s::find_files(root, ".*"))
        if (f.generic_string().ends_with(tail)) return f;
    return std::nullopt;
}

E2E basics{"basics", s::home_fixture, [] {
    "02 new build run"_test[s::fresh_sandbox] = [] {
        // `mcpp new` writes a project that builds into target/ and runs, passing its arguments.
        auto p = s::project::scaffold("hello");
        for (std::string_view f : {"mcpp.toml", "src/main.cpp", ".gitignore"})
            expect(fatal(p.exists(f))) << "missing " << f;
        expect(fatal(e2e::contains(p.read("src/main.cpp"), "import std"))) << "main.cpp missing 'import std'";
        expect(fatal(e2e::contains(p.read("src/main.cpp"), "std::println"))) << "main.cpp missing 'std::println'";
        auto r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "build failed\n" << s::text(r);
        expect(fatal(p.exists("target"))) << "no target/ dir";
        const auto binary = s::find_file(p.at("target"), s::exe("hello"));
        expect(fatal(binary.has_value())) << "binary not produced";
        expect(fatal(executable(*binary))) << "binary not executable";
        r = p.mcpp({"run"});
        expect(fatal(e2e::contains(s::text(r), "Hello from hello"))) << "unexpected run output: " << s::text(r);
        r = p.mcpp({"run", "--", "foo", "bar"});
        expect(e2e::contains(s::text(r), "foo") && e2e::contains(s::text(r), "bar")) << "args passthrough failed: " << s::text(r);
    };

    "04 incremental"_test = [] {
        // A rebuild finishes; a touched main.cpp is rebuilt and the std module is not.
        auto p = s::project::scaffold("inc");
        expect(fatal(e2e::succeeded(p.mcpp({"build"})))) << "build failed";
        auto r = p.mcpp({"build"});
        expect(fatal(e2e::contains(s::text(r), "Finished") || e2e::contains(s::text(r), "Build OK"))) << "rebuild failed: " << s::text(r);
        touch(p.at("src/main.cpp"));
        r = p.mcpp({"build", "--verbose"});
        expect(fatal(e2e::contains(s::text(r), "main.cpp"))) << "main.cpp not rebuilt: " << s::text(r);
        expect(s::lacks(s::text(r), "std.cc")) << "std module re-built when it shouldn't be";
    };

    "1110 an importer follows a gcc interface, not its clock or its line maps"_test[s::gcc] = [] {
        // mcpp#946 O1, O2, O6. Outside UTC a touched interface compiles no importer (the
        // stamp is masked with any zone). A line inserted below the declarations moves the
        // line maps alone: the BMI is kept, the run says so, and the importer is not compiled.
        // `bmi_cutoff = exact` (here the environment's) compiles it, and the program is the
        // same. A changed exported body compiles the importer under either cutoff.
        auto p = s::project::scaffold("casc");
        p.write("src/c.cppm", "export module c;\nexport int c_val();\nexport inline int c_inl() { return 10; }\n"
                              "int c_val() {\n    int x = 1;\n    return x;\n}\nint c_other() { return 7; }\n");
        p.write("src/b.cppm", "export module b;\nimport c;\nexport inline int b_inl() { return c_inl() + c_val(); }\n");
        p.write("src/main.cpp", "import std;\nimport b;\nint main() { std::println(\"value {}\", b_inl()); }\n");
        const s::options zone{.env = {{"TZ", "Asia/Shanghai"}}};
        auto r = p.mcpp({"build"}, zone);
        expect(fatal(e2e::succeeded(r))) << "the first build failed: " << s::text(r);
        touch(p.at("src/c.cppm"));
        r = p.mcpp({"build", "--verbose"}, zone);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::lacks(s::text(r), "b.cppm")) << "A: a touched interface compiled its importer outside UTC: " << s::text(r);

        p.write("src/c.cppm", "export module c;\nexport int c_val();\nexport inline int c_inl() { return 10; }\n"
                              "int c_val() {\n    int x = 1;\n    // a line\n    return x;\n}\nint c_other() { return 7; }\n");
        r = p.mcpp({"build", "--verbose"}, zone);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::lacks(s::text(r), "b.cppm")) << "B: line maps alone compiled the importer: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "c.gcm changed in locations only and is kept"))) << "B: the run does not say what it kept: " << s::text(r);

        r = p.mcpp({"build", "--verbose"}, s::options{.env = {{"TZ", "Asia/Shanghai"}, {"MCPP_BMI_CUTOFF", "exact"}}});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "b.cppm"))) << "C: the exact cutoff did not compile the importer of a kept BMI: " << s::text(r);
        r = p.mcpp({"run"}, zone);
        expect(fatal(e2e::contains(s::text(r), "value 11"))) << "C: the program changed: " << s::text(r);

        p.write("src/c.cppm", "export module c;\nexport int c_val();\nexport inline int c_inl() { return 20; }\n"
                              "int c_val() {\n    int x = 1;\n    // a line\n    return x;\n}\nint c_other() { return 7; }\n");
        r = p.mcpp({"run", "--verbose"}, zone);
        expect(fatal(e2e::contains(s::text(r), "value 21"))) << "D: a changed exported body did not reach the importer: " << s::text(r);
        expect(e2e::contains(s::text(r), "c.gcm") && e2e::contains(s::text(r), "importers were compiled again")) << "D: the run does not name the changed BMI: " << s::text(r);
    };

    "1111 a touched interface compiles no importer, whatever the host and the compiler"_test = [] {
        // mcpp#946 O7. The previous BMI is held by the executor of the compile edge, not by a
        // shell fragment of the generated command, so a host without a POSIX shell ends the
        // rebuild at the interface as every other does. A changed interface still reaches the
        // importer.
        auto p = s::project::scaffold("held");
        p.write("src/c.cppm", "export module c;\nexport inline int c_inl() { return 10; }\n");
        p.write("src/b.cppm", "export module b;\nimport c;\nexport inline int b_inl() { return c_inl() + 1; }\n");
        p.write("src/main.cpp", "import std;\nimport b;\nint main() { std::println(\"value {}\", b_inl()); }\n");
        auto r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "the first build failed: " << s::text(r);
        expect(s::lacks(graph_text(p), ".bak")) << "the generated command still keeps the BMI itself";
        touch(p.at("src/c.cppm"));
        r = p.mcpp({"build", "--verbose"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "c.cppm"))) << "the touched interface was not compiled: " << s::text(r);
        expect(s::lacks(s::text(r), "b.cppm")) << "a touched interface compiled its importer: " << s::text(r);
        p.write("src/c.cppm", "export module c;\nexport inline int c_inl() { return 20; }\n");
        r = p.mcpp({"run", "--verbose"});
        expect(fatal(e2e::contains(s::text(r), "value 21"))) << "a changed interface did not reach the importer: " << s::text(r);
    };

    "1112 a private module fragment is a unit of its own"_test = [] {
        // SPEC-019 §5. The fragment of a one-file module is built as an implementation unit:
        // an edit of it compiles that unit and no importer, on a compiler that builds a
        // fragment as written (and replaces the BMI with any byte of it) and on one that does
        // not build one at all. A diagnostic names the source as written; the interface part
        // still reaches the importers; `as-written` hands the source to the compiler.
        // Descriptions include the tests of a scaffold and would resolve mtest's
        // build programs. This fixture needs only its three source units.
        s::project p{{"mcpp.toml", "[package]\nname = \"frag\"\nversion = \"0.1.0\"\n"}};
        const auto unit = [](std::string_view inlined, std::string_view fragment) {
            return std::format("module;\n#include \"local.h\"\nexport module c;\nexport int c_val();\n"
                               "export inline int c_inl() {{ return {}; }}\nmodule :private;\n{}\n", inlined, fragment);
        };
        p.write("src/local.h", "#pragma once\ninline int from_header() { return 100; }\n");
        p.write("src/c.cppm", unit("10", "int c_val() { return 1 + from_header() - 100; }"));
        p.write("src/b.cppm", "export module b;\nimport c;\nexport inline int b_inl() { return c_inl() + c_val(); }\n");
        p.write("src/main.cpp", "import std;\nimport b;\nint main() { std::println(\"value {}\", b_inl()); }\n");
        auto r = p.mcpp({"run"});
        expect(fatal(e2e::contains(s::text(r), "value 11"))) << "A: a module with a private fragment did not build and run: " << s::text(r);
        // The compile database answers for the file a person opens, not only for the units
        // built for it.
        {
            std::string db;
            for (const auto& f : s::glob(p.at("target"), ".build/*/compile_commands.json")) db = s::read_file(f);
            expect(fatal(e2e::contains(db, "c.private.cpp"))) << "A: the fragment's unit is not in the compile database";
            // JSON writes a Windows separator as two backslashes.
            std::string generic;
            for (std::size_t i = 0; i < db.size(); ++i) {
                if (db[i] == '\\') { generic += '/'; if (i + 1 < db.size() && db[i + 1] == '\\') ++i; }
                else generic += db[i];
            }
            expect(std::regex_search(generic, std::regex(R"re("file":\s*"[^"]*/src/c\.cppm")re")))
                << "A: the source as written has no entry in the compile database: " << db;
        }

        // #1146. The build above really split c. An editor asking for either
        // description of the same tree sees just the source it can edit.
        for (const std::string spec : {"s1", "compile-commands"}) {
            const auto described = p.mcpp({"emit", "build-database", "--spec", spec, "-o", "editor.json"});
            expect(fatal(e2e::succeeded(described))) << spec << ": " << s::text(described);
            const auto db = s::read_file(p.at("editor.json"));
            expect(e2e::contains(db, "c.cppm")) << spec << ": the source is missing";
            expect(s::lacks(db, ".buildopt")) << spec << ": a generated unit shadows the source";
            expect(s::lacks(db, "c.private.cpp")) << spec << ": the fragment is a second editor source";
        }

        p.write("src/c.cppm", unit("10", "// a line\nint c_val() { return 2 + from_header() - 100; }"));
        r = p.mcpp({"build", "--verbose"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "c.private"))) << "B: the fragment's unit was not compiled: " << s::text(r);
        expect(s::lacks(s::text(r), "--output obj/b.m.o") && s::lacks(s::text(r), "--output obj/main.o")) << "B: an edit of the fragment compiled an importer: " << s::text(r);
        r = p.mcpp({"run"});
        expect(fatal(e2e::contains(s::text(r), "value 12"))) << "B: the edit is not in the program: " << s::text(r);

        p.write("src/c.cppm", unit("10", "int c_val() { return undeclared_name; }"));
        r = p.mcpp({"build"});
        expect(fatal(!e2e::succeeded(r))) << "C: a fragment that does not compile built";
        expect(e2e::contains(s::text(r), "c.cppm") && s::lacks(s::text(r), "c.private.cpp:")) << "C: the diagnostic does not name the source as written: " << s::text(r);

        p.write("src/c.cppm", unit("20", "int c_val() { return 2 + from_header() - 100; }"));
        r = p.mcpp({"run"});
        expect(fatal(e2e::contains(s::text(r), "value 22"))) << "D: an edit of the interface did not reach the importer: " << s::text(r);
    };

    "1117 a library whose root has a private fragment is its source as written"_test = [] {
        // The lib root a manifest names is a file a person wrote; the units built for it are
        // not. Validation finds the root, the interface is the root's module, and the package
        // publishes the file as written.
        auto p = s::project::scaffold("fraglib");
        p.remove("src/main.cpp");
        p.remove("tests/test_smoke.cpp");
        p.write("mcpp.toml", "[package]\nname = \"fraglib\"\nversion = \"0.1.0\"\n[lib]\npath = \"src/fraglib.cppm\"\n[targets.fraglib]\nkind = \"lib\"\n");
        p.write("src/fraglib.cppm", "export module fraglib;\nexport int answer();\nmodule :private;\nint answer() { return 42; }\n");
        p.write("tests/answer.cpp", "import fraglib;\nint main() { return answer() == 42 ? 0 : 1; }\n");
        auto r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "a library whose root has a private fragment did not build: " << s::text(r);
        expect(s::lacks(s::text(r), "[lib].path") && s::lacks(s::text(r), "lib root")) << "the root as written was not found: " << s::text(r);
        r = p.mcpp({"test"});
        expect(fatal(e2e::succeeded(r))) << "its test did not link the fragment's unit: " << s::text(r);
    };

    "1181 a fragment may import a module that imports its own"_test = [] {
        // SPEC-019 §5. The units of a split source have their own edges: `c`'s fragment
        // imports `b`, and `b`'s interface imports `c`. The file as written is a cycle; the
        // units are not (c's interface, then b, then c's fragment), and the program builds.
        auto p = s::project::scaffold("fragring");
        p.write("src/c.cppm", "export module c;\nexport int c_val();\nexport int c_base();\n"
                              "module :private;\nimport b;\nint c_base() { return 1; }\nint c_val() { return b_val() + 1; }\n");
        p.write("src/b.cppm", "export module b;\nimport c;\nexport int b_val();\nint b_val() { return c_base() + 10; }\n");
        p.write("src/main.cpp", "import std;\nimport c;\nint main() { std::println(\"value {}\", c_val()); }\n");
        auto r = p.mcpp({"run"});
        expect(fatal(e2e::contains(s::text(r), "value 12"))) << "a fragment importing an importer of its module did not build: " << s::text(r);
        expect(s::lacks(s::text(r), "circular module dependency")) << s::text(r);
        // A description names the source as written, and what builds is described.
        for (const std::string spec : {"s1", "compile-commands"}) {
            const auto described = p.mcpp({"emit", "build-database", "--spec", spec, "-o", "editor.json"});
            expect(fatal(e2e::succeeded(described))) << spec << ": " << s::text(described);
            expect(s::lacks(s::read_file(p.at("editor.json")), ".buildopt")) << spec << ": a generated unit is described";
        }
    };

    "1220 a source with a private fragment embeds the files beside it"_test = [] {
        // SPEC-019 §5. The units of a split source are files of the build's; what the source includes and
        // embeds by a relative name lies beside the source, before the fragment and in it.
        auto p = s::project::scaffold("fragbed");
        p.write("src/data/before.txt", "12");
        p.write("src/data/within.txt", "345");
        p.write("src/c.cppm", "export module c;\nexport inline constexpr char before[] = {\n#embed \"data/before.txt\"\n};\n"
                              "export int within();\nmodule :private;\nconstexpr char held[] = {\n#embed \"data/within.txt\"\n};\n"
                              "#if !__has_embed(\"data/within.txt\")\n#error \"the file beside the source is not found\"\n#endif\n"
                              "int within() { return sizeof held; }\n");
        p.write("src/main.cpp", "import std;\nimport c;\nint main() { std::println(\"value {}{}\", sizeof before, within()); }\n");
        auto r = p.mcpp({"run", "--verbose"});
        expect(fatal(e2e::contains(s::text(r), "value 23"))) << "a resource beside the source was not embedded: " << s::text(r);
        expect(e2e::contains(s::text(r), "the private module fragment is a unit of its own")) << "an embedded resource kept the source as written: " << s::text(r);
        p.write("src/data/within.txt", "3456");
        r = p.mcpp({"run"});
        expect(fatal(e2e::contains(s::text(r), "value 24"))) << "an edit of the embedded file did not reach the program: " << s::text(r);
    };

    "1113 a fragment is handed to the compiler as written on request"_test[s::llvm] = [] {
        // `private_fragment = "as-written"` (and MCPP_BUILDOPT=off): the source is the unit,
        // and an edit of its fragment compiles the importers, as the compiler has it. A fragment
        // that reads what is local to the interface is left as written and builds.
        auto p = s::project::scaffold("frag");
        const std::string tc = "llvm@" + s::llvm_version();
        p.write("src/c.cppm", "export module c;\nexport int c_val();\nmodule :private;\nint c_val() { return 1; }\n");
        p.write("src/b.cppm", "export module b;\nimport c;\nexport inline int b_inl() { return c_val(); }\n");
        p.write("src/main.cpp", "import std;\nimport b;\nint main() { std::println(\"value {}\", b_inl()); }\n");
        const s::options written{.env = {{"MCPP_PRIVATE_FRAGMENT", "as-written"}}};
        auto r = p.mcpp({"run", "--toolchain", tc}, written);
        expect(fatal(e2e::contains(s::text(r), "value 1"))) << s::text(r);
        p.write("src/c.cppm", "export module c;\nexport int c_val();\nmodule :private;\nint c_val() { return 2; }\n");
        r = p.mcpp({"build", "--verbose", "--toolchain", tc}, written);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), "--output obj/b.m.o")) << "A: as written, clang compiles the importer of an edited fragment: " << s::text(r);
        expect(s::lacks(s::text(r), "c.private")) << "A: the fragment was built as a unit under as-written";
        p.write("src/main.cpp", "import std;\nimport b;\nint main() { std::println(\"value {}\", b_inl()); }\n// again\n");
        r = p.mcpp({"build", "--toolchain", tc}, s::options{.env = {{"MCPP_PRIVATE_FRAGMENT", "sometimes"}}});
        expect(e2e::contains(s::text(r), "invalid private_fragment 'sometimes'")) << "B: an unknown value is not said: " << s::text(r);
        p.write("src/c.cppm", "export module c;\nnamespace { int hidden = 5; }\nexport int c_val();\nmodule :private;\nint c_val() { return hidden; }\n");
        r = p.mcpp({"run", "--verbose", "--toolchain", tc});
        expect(fatal(e2e::contains(s::text(r), "value 5"))) << "C: a fragment that reads an unnamed namespace did not build as written: " << s::text(r);
        expect(e2e::contains(s::text(r), "built as written (line 2: an unnamed namespace")) << "C: why it is left as written is not said: " << s::text(r);
    };

    "1114 a build says once that a module of one file compiled its importers"_test = [] {
        // SPEC-019 §6. `hub` is one file imported by five modules and, through them, by main:
        // an edit that replaces its BMI is followed by one note naming the module, the units
        // and the fragment that ends it. A second such edit says nothing; a module whose
        // bodies are after `module :private;` is never named.
        auto p = s::project::scaffold("wide");
        const auto hub = [](int v, std::string_view tail) {
            return std::format("export module hub;\nexport inline int hub_value() {{ return {}; }}\n{}", v, tail);
        };
        p.write("src/hub.cppm", hub(1, ""));
        std::string imports, sum = "0";
        for (int i = 0; i < 5; ++i) {
            p.write(std::format("src/m{}.cppm", i), std::format("export module m{0};\nimport hub;\nexport inline int v{0}() {{ return hub_value(); }}\n", i));
            imports += std::format("import m{};\n", i);
            sum += std::format(" + v{}()", i);
        }
        p.write("src/main.cpp", std::format("import std;\n{}int main() {{ std::println(\"value {{}}\", {}); }}\n", imports, sum));
        auto r = p.mcpp({"run"});
        expect(fatal(e2e::contains(s::text(r), "value 5"))) << s::text(r);
        expect(s::lacks(s::text(r), "is the whole of module")) << "A: a first build gave the advice: " << s::text(r);
        p.write("src/hub.cppm", hub(2, ""));
        r = p.mcpp({"run"});
        expect(fatal(e2e::contains(s::text(r), "value 10"))) << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "hub.cppm is the whole of module hub, which 6 units import"))) << "B: the advice is not given: " << s::text(r);
        p.write("src/hub.cppm", hub(3, ""));
        r = p.mcpp({"run"});
        expect(s::lacks(s::text(r), "is the whole of module")) << "C: the advice is given again: " << s::text(r);
        auto q = s::project::scaffold("wide2");
        q.write("src/hub.cppm", hub(1, "export int deep();\nmodule :private;\nint deep() { return 1; }\n"));
        q.write("src/main.cpp", "import std;\nimport hub;\nint main() { std::println(\"value {}\", hub_value() + deep()); }\n");
        r = q.mcpp({"run"});
        expect(fatal(e2e::contains(s::text(r), "value 2"))) << s::text(r);
    };

    "1161 the purview before a fragment holds conditions, and not what changes its meaning"_test[s::llvm] = [] {
        // SPEC-019 §5. A condition only decides which declarations exist, and the
        // implementation unit receives them from the BMI: the fragment is a unit of its own and an
        // edit of it compiles that unit alone. A macro does not reach that unit: the source is
        // built as written, and says why. `conservative` is the rule before the conditions were let
        // through, and a value that changes the units changes the first build after it.
        auto p = s::project::scaffold("cond");
        const std::string tc = "llvm@" + s::llvm_version();
        const std::string condition = "#ifndef NEVER_DEFINED\nexport inline int c_inl() { return 10; }\n#endif";
        const auto unit = [](std::string_view before, int body) {
            return std::format("export module c;\n{}\nexport int c_val();\nmodule :private;\nint c_val() {{ return {}; }}\n", before, body);
        };
        p.write("src/c.cppm", unit(condition, 1));
        p.write("src/b.cppm", "export module b;\nimport c;\nexport inline int b_inl() { return c_inl() + c_val(); }\n");
        p.write("src/main.cpp", "import std;\nimport b;\nint main() { std::println(\"value {}\", b_inl()); }\n");
        auto r = p.mcpp({"run", "--verbose", "--toolchain", tc});
        expect(fatal(e2e::contains(s::text(r), "value 11"))) << "A: " << s::text(r);
        expect(e2e::contains(s::text(r), "the private module fragment is a unit of its own")) << "A: a condition kept the fragment from being a unit: " << s::text(r);
        p.write("src/c.cppm", unit(condition, 2));
        r = p.mcpp({"build", "--verbose", "--toolchain", tc});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "c.private"))) << "B: the fragment's unit was not compiled: " << s::text(r);
        expect(s::lacks(s::text(r), "--output obj/b.m.o")) << "B: an edit of the fragment compiled an importer: " << s::text(r);

        p.write("src/c.cppm", unit("#define K 5\nexport inline int c_inl() { return K; }", 1));
        r = p.mcpp({"run", "--verbose", "--toolchain", tc});
        expect(fatal(e2e::contains(s::text(r), "value 6"))) << "C: " << s::text(r);
        expect(e2e::contains(s::text(r), "built as written (line 2: a preprocessor directive")) << "C: a macro did not keep the source as written: " << s::text(r);

        p.write("src/c.cppm", unit(condition, 3));
        r = p.mcpp({"run", "--verbose", "--toolchain", tc}, s::options{.env = {{"MCPP_PRIVATE_FRAGMENT", "conservative"}}});
        expect(fatal(e2e::contains(s::text(r), "value 13"))) << "D: " << s::text(r);
        expect(e2e::contains(s::text(r), "built as written (line 2: a preprocessor directive")) << "D: `conservative` let a condition through: " << s::text(r);
        expect(s::lacks(s::text(r), "invalid private_fragment")) << "D: `conservative` is not a value: " << s::text(r);
        r = p.mcpp({"run", "--verbose", "--toolchain", tc});
        expect(fatal(e2e::contains(s::text(r), "value 13"))) << "E: " << s::text(r);
        expect(e2e::contains(s::text(r), "the private module fragment is a unit of its own")) << "E: the first build after the value changed kept the units of the other: " << s::text(r);
    };

    "1162 a failure at a source built as two units says how to check that entry alone"_test[s::llvm] = [] {
        fragment_tip({"--toolchain", "llvm@" + s::llvm_version()}, "as-written", false);
    };

    "1163 a failure at a source built as two units says how to check that entry alone on GCC"_test[s::gcc] = [] {
        fragment_tip({}, "conservative", true);
    };

    "1164 a unit that imports a BMI kept with earlier lines says how to check the cutoff"_test[s::gcc] = [] {
        // SPEC-019 §9. A line inserted in `c` moves its line maps alone, and its BMI is kept; `b`
        // imports it and fails in a later build. The tip names the module and the one invocation
        // that checks the cutoff. Under `exact` the BMI is replaced, nothing is kept, and a failure
        // of `b` says nothing of the cutoff.
        auto p = s::project::scaffold("tipkept");
        const auto c = [](std::string_view line) {
            return std::format("export module c;\nexport int c_val();\nexport inline int c_inl() {{ return 10; }}\n"
                               "int c_val() {{\n    int x = 1;\n{}    return x;\n}}\nint c_other() {{ return 7; }}\n", line);
        };
        const auto b = [](std::string_view body) {
            return std::format("export module b;\nimport c;\nexport inline int b_inl() {{ return {}; }}\n", body);
        };
        p.write("src/c.cppm", c(""));
        p.write("src/b.cppm", b("c_inl() + c_val()"));
        p.write("src/main.cpp", "import std;\nimport b;\nint main() { std::println(\"value {}\", b_inl()); }\n");
        auto r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        p.write("src/c.cppm", c("    // a line\n"));
        r = p.mcpp({"build", "--verbose"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "c.gcm changed in locations only and is kept"))) << "the BMI was not kept: " << s::text(r);
        p.write("src/b.cppm", b("undeclared_name"));
        r = p.mcpp({"build"});
        expect(fatal(!e2e::succeeded(r))) << "A: a unit that does not compile built";
        expect(e2e::contains(s::text(r), "the BMI of module c was kept although its source changed (bmi_cutoff), and a unit that imports it failed")) << "A: " << s::text(r);
        expect(e2e::contains(s::text(r), "MCPP_BMI_CUTOFF=exact mcpp build")) << "A: " << s::text(r);
        expect(e2e::contains(s::text(r), "[profile.<name>] bmi_cutoff = \"exact\" keeps it")) << "A: " << s::text(r);

        r = p.mcpp({"build"}, s::options{.env = {{"MCPP_BMI_CUTOFF", "exact"}}});
        expect(fatal(!e2e::succeeded(r))) << "B: " << s::text(r);
        expect(s::lacks(s::text(r), "the BMI of module c was kept")) << "B: a tip names a BMI the exact cutoff replaced: " << s::text(r);

        p.write("src/b.cppm", b("c_inl() + c_val()"));
        r = p.mcpp({"run"});
        expect(fatal(e2e::contains(s::text(r), "value 11"))) << "C: " << s::text(r);
        expect(s::lacks(s::text(r), "tip:")) << "C: a build that succeeded gave a tip: " << s::text(r);
    };

    "1232 a build takes every step of its graph without a shell"_test[s::elf][s::llvm] = [] {
        // SPEC-013 §4.3: a host that starts images itself has no shell, and every command mcpp composes there is its
        // words, started directly. `MCPP_NO_SHELL=1` holds a build to the same on this machine: A the build program,
        // the std module, a C unit, a module, a shared library, its alias and the link, with a value that has a
        // space; no command of the graph holds an operator; the program and its test run; B nothing is built again.
        s::project p({
            {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n"
                                      "[toolchain]\ndefault = \"llvm@{}\"\n"
                                      "[dependencies]\ngreet = {{ path = \"greet\" }}\n", s::llvm_version())},
            {"build.mcpp", "import std;\nint main() { std::println(\"mcpp:cxxflag=-DWORDS=\\\"two words\\\"\"); }\n"},
            {"src/main.cpp", "import std;\nimport greet;\nint main() { std::println(\"{} {} {}\", WORDS, greet(), twice(21)); }\n"},
            {"tests/greets.cpp", "import greet;\nint main() { return twice(2) == 4 && greet()[0] == 'h' ? 0 : 1; }\n"},
            {"greet/mcpp.toml", "[package]\nname = \"greet\"\nversion = \"0.1.0\"\n[targets.greet]\nkind = \"shared\"\n"},
            {"greet/src/greet.cppm", "export module greet;\nimport std;\nextern \"C\" int c_twice(int);\n"
                                     "export const char* greet() { return \"hello\"; }\nexport int twice(int v) { return c_twice(v); }\n"},
            {"greet/src/twice.c", "int c_twice(int v) { return 2 * v; }\n"},
        });
        // A home of its own: the std module is built by this case, without a shell.
        s::own_home();
        const s::options direct{.env = {{"MCPP_NO_SHELL", "1"}}};
        auto r = p.mcpp({"build"}, direct);
        expect(fatal(e2e::succeeded(r))) << "A: " << s::text(r);
        const auto g = graph_text(p);
        expect(!g.contains("&&") && !g.contains("2>&1") && !g.contains("ln -s")) << "A: a command of the graph needs a shell:\n" << g;
        r = p.mcpp({"run"}, direct);
        expect(fatal(e2e::succeeded(r))) << "A: " << s::text(r);
        expect(s::has_line(s::text(r), "two words hello 42")) << "A: " << s::text(r);
        r = p.mcpp({"test"}, direct);
        expect(e2e::succeeded(r)) << "A: " << s::text(r);
        r = p.mcpp({"build", "--verbose"}, direct);
        expect(fatal(e2e::succeeded(r))) << "B: " << s::text(r);
        expect(eq(s::count_matching(s::text(r), R"(^\[[0-9]+/)"), 0u)) << "B: the second build built again:\n" << s::text(r);
    };

    "07 static library"_test[s::elf] = [] {
        // A `kind = "lib"` target is archived (cxx_archive) into a non-empty libmathlib.a of objects.
        auto p = s::project::scaffold("mathlib");
        p.write("src/math.cppm", R"cpp(export module mathlib;
import std;
export int add(int a, int b) { return a + b; }
export int mul(int a, int b) { return a * b; }
)cpp");
        p.remove("src/main.cpp");
        p.write("mcpp.toml", R"cpp([package]
name        = "mathlib"
version     = "0.1.0"
[language]
standard   = "c++23"
modules    = true
import_std = true
[modules]
sources = ["src/**/*.cppm"]
[targets.mathlib]
kind = "lib"
)cpp");
        auto r = p.mcpp({"build"});
        const auto archive = s::find_file(p.at("target"), "libmathlib.a");
        expect(fatal(archive.has_value())) << "no .a produced\n" << s::text(r);
        expect(fatal(fs::file_size(*archive) > 0)) << "empty .a";
        expect(fatal(std::ranges::any_of(s::archive_members(*archive), [](const std::string& m) { return m.ends_with(".o"); }))) << ".a contains no objects";
        expect(e2e::contains(graph_text(p), "bin/libmathlib.a : cxx_archive")) << "build.ninja did not use cxx_archive for the lib target";
    };

    "08 shared library"_test[s::elf] = [] {
        // A `kind = "shared"` target links (cxx_shared) an ELF shared object, compiled with -fPIC.
        auto p = s::project::scaffold("mathlib");
        p.write("src/math.cppm", R"cpp(export module mathlib;
import std;
export int add(int a, int b) { return a + b; }
)cpp");
        p.remove("src/main.cpp");
        p.write("mcpp.toml", R"cpp([package]
name        = "mathlib"
version     = "0.1.0"
[language]
standard   = "c++23"
modules    = true
import_std = true
[modules]
sources = ["src/**/*.cppm"]
[targets.mathlib]
kind = "shared"
)cpp");
        auto r = p.mcpp({"build"});
        const auto so = s::find_file(p.at("target"), "libmathlib.so");
        expect(fatal(so.has_value())) << "no .so produced\n" << s::text(r);
        const auto h = s::read_header(*so);
        expect(fatal(h.kind == s::format::elf && h.elf_type == 3)) << "not a valid .so";
        const auto g = graph_text(p);
        expect(fatal(e2e::contains(g, "bin/libmathlib.so : cxx_shared"))) << "build.ninja did not use cxx_shared for the shared lib target";
        expect(s::has_line(g, "^cxxflags.*-fPIC")) << "cxxflags did not include -fPIC for shared-lib build";
    };

    "25 convention mode"_test = [] {
        // A manifest with only [package] infers its sources, a bin from src/main.cpp, include/
        // and a lib from a .cppm in src/, each announced; a legacy explicit schema infers nothing.
        const auto tmp = s::case_dir();
        auto program = [](const s::project& p, std::string_view name) {
            // `ls -d target/*/ | head -1`, then the one directory below it.
            auto first_dir = [](const fs::path& d) {
                for (const auto& e : entries(d))
                    if (fs::is_directory(e) && !e.filename().string().starts_with('.')) return e;
                expect(fatal(false)) << "no directory under " << d.string();
                return fs::path{};
            };
            return output_of(first_dir(first_dir(p.at("target"))) / "bin" / s::exe(name));
        };
        s::project tiny{tmp / "tinyapp", {{"mcpp.toml", R"cpp([package]
name    = "tinyapp"
version = "0.1.0"
)cpp"}, {"src/main.cpp", R"cpp(import std;
int main() { std::println("convention-mode bin OK"); return 0; }
)cpp"}}};
        auto r = tiny.mcpp({"build"});
        expect(fatal(s::has_line(s::text(r), R"(Inferred sources \[src/\*\*)"))) << "no Inferred sources line\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "Inferred target tinyapp (bin from src/main.cpp)"))) << "no Inferred target line\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "Compiling tinyapp v0.1.0"))) << "not compiling\n" << s::text(r);
        expect(fatal(program(tiny, "tinyapp") == "convention-mode bin OK")) << "runtime out='" << program(tiny, "tinyapp") << "'";
        s::project inc{tmp / "inc", {{"mcpp.toml", R"cpp([package]
name    = "inc"
version = "0.1.0"
)cpp"}, {"include/inc/api.hpp", R"cpp(#pragma once
inline int answer() { return 42; }
)cpp"}, {"src/main.cpp", R"cpp(#include <inc/api.hpp>
import std;
int main() { std::println("answer = {}", answer()); return 0; }
)cpp"}}};
        r = inc.mcpp({"build"});
        expect(fatal(s::has_line(s::text(r), R"(Inferred include_dirs \[include\])"))) << "include/ not auto-picked\n" << s::text(r);
        expect(fatal(program(inc, "inc") == "answer = 42")) << "include resolution: " << program(inc, "inc");
        s::project lib{tmp / "mylib", {{"mcpp.toml", R"cpp([package]
name    = "mylib"
version = "0.1.0"
)cpp"}, {"src/mylib.cppm", R"cpp(export module mylib;
import std;
export auto greet() -> void { std::println("from auto-lib"); }
)cpp"}}};
        r = lib.mcpp({"build"});
        expect(fatal(e2e::contains(s::text(r), "Inferred target mylib (lib from .cppm in src/)"))) << "lib auto-target not inferred\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "Finished"))) << "lib didn't finish\n" << s::text(r);
        s::project legacy{tmp / "legacy", {{"mcpp.toml", R"cpp([package]
name    = "legacy"
version = "0.1.0"
[language]
standard   = "c++23"
modules    = true
import_std = true
[modules]
sources = ["src/**/*.cpp"]
[targets.legacy]
kind = "bin"
main = "src/main.cpp"
)cpp"}, {"src/main.cpp", R"cpp(import std;
int main() { std::println("legacy schema OK"); return 0; }
)cpp"}}};
        r = legacy.mcpp({"build"});
        expect(fatal(s::lacks(s::text(r), "Inferred"))) << "legacy schema fired Inferred banner unexpectedly";
        expect(program(legacy, "legacy") == "legacy schema OK") << "legacy runtime: " << program(legacy, "legacy");
    };

    "26 c language support"_test[s::gcc] = [] {
        // C sources route to the c_object rule with the C compiler, c_standard and the package's
        // cflags, beside the C++ rule's own; the mixed program links and runs.
        auto p = s::project::scaffold("cmix");
        p.write("src/cmix_core.c", R"cpp(#include <stdlib.h>
#include <string.h>
int *cmix_dup(const int *restrict src, size_t n) {
    int *out = malloc(n * sizeof(int));
    if (!out) return 0;
    memcpy(out, src, n * sizeof(int));
    return out;
}
int cmix_sum(const int *p, size_t n) {
    int s = 0;
    for (size_t i = 0; i < n; ++i) s += p[i];
    return s;
}
)cpp");
        p.write("src/main.cpp", R"cpp(import std;
extern "C" int *cmix_dup(const int *src, std::size_t n);
extern "C" int  cmix_sum(const int *p,  std::size_t n);
int main() {
    int data[] = {1, 2, 3, 4, 5};
    int *copy  = cmix_dup(data, 5);
    int  s     = cmix_sum(copy, 5);
    std::println("cmix sum = {}", s);
    std::free(copy);
    return s == 15 ? 0 : 1;
}
)cpp");
        p.write("mcpp.toml", R"cpp([package]
name        = "cmix"
version     = "0.1.0"
[build]
cflags      = ["-DCMIX_C_BUILD=1"]
cxxflags    = ["-DCMIX_CXX_BUILD=1"]
c_standard  = "c11"
)cpp");
        auto r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "build failed\n" << s::text(r);
        const auto g = graph_text(p);
        expect(fatal(s::has_line(g, "^rule c_object"))) << "missing c_object rule\n" << g;
        expect(fatal(s::has_line(g, "^cc        = .*(gcc|cc|clang)"))) << "cc variable not pointing at a C compiler";
        expect(fatal(s::has_line(g, "^cflags    = -std=c11"))) << "cflags missing -std=c11 baseline";
        expect(fatal(s::has_line(g, R"(^cxxflags  = -std=c\+\+23)"))) << "cxxflags missing -std=c++23 baseline";
        expect(fatal(e2e::contains(g, "unit_cflags = -DCMIX_C_BUILD=1"))) << "unit cflags missing user C flag";
        expect(fatal(e2e::contains(g, "unit_cxxflags = -DCMIX_CXX_BUILD=1"))) << "unit cxxflags missing user C++ flag";
        expect(fatal(s::has_line(g, R"(build obj/cmix_core\.o : c_object .*cmix_core\.c)"))) << "cmix_core.c not routed to c_object rule";
        expect(fatal(s::no_line(g, R"(build obj/cmix_core\.o : cxx_object)"))) << "cmix_core.c was incorrectly routed to cxx_object";
        r = p.mcpp({"run"});
        expect(s::last_line(r.out) == "cmix sum = 15") << "unexpected output: " << s::last_line(r.out);
    };

    "68 profile passthrough"_test = [] {
        // release builds -O2, dev (the default) -O0 -g, and a [profile.dist] table its opt
        // level and passthrough flags; the dist program runs.
        auto p = s::project::scaffold("profapp");
        p.write("mcpp.toml", p.read("mcpp.toml") + R"cpp(
[profile.dist]
opt      = 3
strip    = true
cxxflags = ["-fno-plt"]
)cpp");
        auto r = p.mcpp({"build", "--release", "--verbose"});
        expect(fatal(e2e::succeeded(r))) << "release build failed\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "-O2"))) << "release missing -O2";
        p.remove("target");
        r = p.mcpp({"build", "--verbose"});
        expect(fatal(e2e::succeeded(r))) << "dev build failed\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "-O0"))) << "default (dev) missing -O0";
        expect(fatal(e2e::contains(s::text(r), "-g"))) << "default (dev) missing -g";
        p.remove("target");
        r = p.mcpp({"build", "--profile", "dist", "--verbose"});
        expect(fatal(e2e::succeeded(r))) << "dist build failed\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "-O3"))) << "dist missing -O3";
        expect(fatal(e2e::contains(s::text(r), "-fno-plt"))) << "dist missing passthrough -fno-plt";
        const auto binary = s::find_file(p.at("target"), s::exe("profapp"));
        expect(fatal(binary.has_value())) << "no binary";
        expect(e2e::succeeded(s::run(*binary))) << "dist binary does not run";
    };

    "87 build default profile"_test = [] {
        // The global default profile is dev (-O0 -g) and --release gives -O2; a project's
        // [build] default-profile = "release" gives -O2 and --dev overrides it.
        const auto tmp = s::case_dir();
        const s::options cdb{.env = {{"MCPP_COMPILE_COMMANDS", "compile_commands.json"}}};
        s::project plain{tmp / "plain", {{"mcpp.toml", "[package]\nname    = \"plain\"\nversion = \"0.1.0\"\n"}, {"src/main.cpp", "int main() { return 0; }\n"}}};
        auto cc = [](const s::project& p) { return p.read("compile_commands.json"); };
        expect(fatal(e2e::succeeded(plain.mcpp({"build"}, cdb)))) << "build errored";
        expect(fatal(e2e::contains(cc(plain), "-O0"))) << "global default is not dev (-O0)\n" << cc(plain);
        expect(fatal(std::regex_search(cc(plain), std::regex{R"(-g\b)"}))) << "global default dev lacks -g";
        expect(fatal(e2e::succeeded(plain.mcpp({"build", "--release"}, cdb)))) << "--release errored";
        expect(fatal(e2e::contains(cc(plain), "-O2"))) << "--release did not yield -O2\n" << cc(plain);
        s::project opt{tmp / "opt", {{"mcpp.toml", "[package]\nname    = \"opt\"\nversion = \"0.1.0\"\n[build]\ndefault-profile = \"release\"\n"}, {"src/main.cpp", "int main() { return 0; }\n"}}};
        expect(fatal(e2e::succeeded(opt.mcpp({"build"}, cdb)))) << "build errored";
        expect(fatal(e2e::contains(cc(opt), "-O2"))) << "[build].default-profile=release did not yield -O2\n" << cc(opt);
        expect(fatal(e2e::succeeded(opt.mcpp({"build", "--dev"}, cdb)))) << "--dev errored";
        expect(e2e::contains(cc(opt), "-O0")) << "--dev did not override project default to -O0\n" << cc(opt);
    };
    "1195 the compilers at once are what the machine allows"_test[s::gcc] = [] {
        // Design 2026-12-21 §5.5 (the release form's invariant): with no job count stated, the
        // compilers that run at once are the budget, and on a machine of more than one
        // processor with room for two compilers beyond the reserve the budget is more than one.
        // The released engine of 2026.12.20.x, an ok image told no memory, ran one compiler at
        // a time. A: the verbose plan states the machine, the budget and its bound; B: the
        // compilers at once equal the budget; C: the budget is more than one where the
        // machine has room. No time is measured. In the `full` tier the program under test is
        // the release form.
        auto app = s::project::scaffold("jobsapp");
        const s::options o{.env = {{"MCPP_JOBS", std::nullopt}}};
        const auto r = app.mcpp({"build", "--verbose", "--no-cache"}, o);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto lines = s::lines_with(s::text(r), "machine: ");
        expect(fatal(lines.size() == 1)) << "A: no machine line in the verbose plan\n" << s::text(r);
        const std::regex shape(R"(machine: (\d+) processors[^,]*, (?:([0-9.]+) GiB available of [0-9.]+ GiB|the memory not known); budget (\d+) \(bound by [a-z ]+\); compilers at once (\d+))");
        std::smatch m;
        expect(fatal(std::regex_search(lines[0], m, shape))) << "A: the machine line's shape: " << lines[0];
        const int processors = std::stoi(m[1].str()), budget = std::stoi(m[3].str()), at_once = std::stoi(m[4].str());
        // The machine's config.toml may state a count (`[build] default_jobs`): then the count is
        // the machine's, not the budget, and the invariant is not observable in its home.
        if (e2e::contains(lines[0], "(the stated job count)"))
            skip("1195 -- the machine's config.toml states a job count");
        expect(fatal(at_once == budget)) << "B: compilers at once differ from the budget: " << lines[0];
        const bool room = !m[2].matched || std::stod(m[2].str()) >= 2.0 + 2 * 0.75;
        if (processors > 1 && room)
            expect(fatal(budget > 1)) << "C: one compiler at a time on a machine with room: " << lines[0];
    };

    "a build runs as many commands at once as the processors it may use give"_test[s::gcc] = [] {
        // docs/04 "Build concurrency": with no count stated, two commands more than the processors mcpp may use (its
        // affinity, its group's quota); of one processor, two. A library's own count, which decides when it is
        // compiled what it asks the system, ran as many as the machine's 32 in the form built with libc++.
        if (!s::on_path("taskset")) skip("no taskset, which gives a program one processor");
        s::project app({{"mcpp.toml", "[package]\nname    = \"few\"\nversion = \"0.1.0\"\n"},
                        {"src/main.c", "int main(void) { return 0; }\n"}});
        for (int i = 0; i < 24; ++i) app.write(std::format("src/u{}.c", i), std::format("int u{}(void) {{ return {}; }}\n", i, i));
        const auto status = s::read_file("/proc/self/status");
        std::smatch first;
        expect(fatal(std::regex_search(status, first, std::regex(R"(Cpus_allowed_list:\s*(\d+))")))) << status;
        const auto r = app.mcpp({"build", "--verbose", "--no-cache"},
                                {.env = {{"MCPP_JOBS", std::nullopt}}, .wrap = {"taskset", "-c", first[1].str()}});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto machine = s::lines_with(s::text(r), "machine: ");
        if (!machine.empty() && e2e::contains(machine[0], "(the stated job count)"))
            skip("the machine's config.toml states a job count");
        // The log's first two columns: when a step began and ended, on the one run's clock.
        const auto log = s::find_file(app.at("target"), ".ninja_log");
        expect(fatal(log.has_value())) << "no .ninja_log";
        std::vector<std::pair<long, int>> moments;
        std::istringstream steps(s::read_file(*log));
        for (std::string step; std::getline(steps, step);) {
            long begun = 0, ended = 0;
            if (step.starts_with('#') || !(std::istringstream(step) >> begun >> ended) || begun == ended) continue;
            moments.insert(moments.end(), {{begun, 1}, {ended, -1}});
        }
        std::ranges::sort(moments);   // of one moment, the ends first
        int running = 0, most = 0;
        for (const auto& [at, by] : moments) most = std::max(most, running += by);
        expect(most == 2) << most << " commands at once on one processor\n" << s::read_file(*log);
    };

    "1198 the build directory's engine starts without the machine's xlings"_test[s::gcc] = [] {
        // Design 2026-12-21 D10 (mcpp#1114 A4): the graph starts the build directory's engine. An
        // ok image's engine is its runner under the name of its role, `okrun`, and the image beside
        // it; named `mcpp`, xlings' entry program read itself as a shim and handed the call to the
        // xlings of `$HOME`, which failed where there was none. A: a build, its tests and its pack
        // succeed with a `$HOME` that holds no xlings; B: the graph's engine is below the build
        // directory, and an image's is the runner and the image. In the `full` tier the program
        // under test is the release form.
        auto app = s::project::scaffold("noxlings");
        const auto bare = s::case_dir() / "bare-home";
        fs::create_directories(bare);
        const s::options o{.env = {{"HOME", bare.string()}, {"USERPROFILE", bare.string()}}};
        for (auto args : {std::vector<std::string>{"build"}, std::vector<std::string>{"test"}}) {
            const auto r = app.mcpp(args, o);
            expect(fatal(e2e::succeeded(r))) << "A: `mcpp " << args.front() << "` with no xlings in $HOME\n" << s::text(r);
        }
        const auto graph = s::find_file(app.at("target"), "build.ninja");
        expect(fatal(graph.has_value())) << "no build.ninja";
        const auto line = s::last_starting(s::read_file(*graph), "mcpp      = ");
        expect(fatal(e2e::contains(line, "/engine/epoch-"))) << "B: the graph's engine is not the build directory's: " << line;
        if (e2e::contains(line, "mcpp.ok"))
            expect(fatal(e2e::contains(line, "/okrun"))) << "B: an image's engine is not started by its runner as okrun: " << line;
    };

    "1199 a project below its path dependency builds strictly"_test[s::gcc] = [] {
        // mcpp#1115 W1, W2b: a template built inside the checkout it depends on by path, as a
        // collection's CI builds its templates. On Windows the release form asked whether the
        // checkout lay within the project with a name that had lost its drive (an image's standard
        // library reads names by POSIX's rules) and `--strict` failed on the degradation; with an
        // xlings project file in the checkout, the installs of the build took the checkout's
        // project. A: `mcpp build --strict` succeeds; B: no question of identity is left
        // undecided; C: nothing in the checkout outside `target/` changes. In the `full` tier the
        // program under test is the release form.
        const auto top = s::case_dir() / "checkout";
        s::project co(top, {{"mcpp.toml", "[package]\nname    = \"dep\"\nversion = \"0.1.0\"\n\n[targets.dep]\nkind = \"lib\"\n"},
                            {"src/dep.cppm", "export module dep1199;\nexport int dep_value() { return 7; }\n"},
                            {"xlings.toml", "[dependencies]\n"}});
        s::project q(top / "target" / "templates" / "q",
                     {{"mcpp.toml", "[package]\nname    = \"q\"\nversion = \"0.1.0\"\n\n[targets.q]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n"
                                    "[dependencies]\ndep = { path = \"../../..\" }\n"},
                      {"src/main.cpp", "import std;\nimport dep1199;\nint main() { std::println(\"{}\", dep_value()); }\n"}});
        const auto listing = [&] {
            std::set<std::string> names;
            for (auto it = fs::recursive_directory_iterator(top); it != fs::recursive_directory_iterator(); ++it) {
                if (it->path().filename() == "target") { it.disable_recursion_pending(); continue; }
                names.insert(it->path().lexically_relative(top).generic_string());
            }
            return names;
        };
        const auto before = listing();
        const auto r = q.mcpp({"build", "--strict"});
        expect(fatal(e2e::succeeded(r))) << "A: a project below its path dependency does not build strictly\n" << s::text(r);
        expect(s::lacks(s::text(r), "could not be read")) << "B: a question of identity was left undecided\n" << s::text(r);
        expect(listing() == before) << "C: the checkout changed outside target/";
    };

    "861 concurrent compiles plan what serial compiles plan"_test[s::unix_shell] = [] {
        // A workspace built at -j 4 writes the same build.ninja files and build-program caches
        // as at -j 1 (A), runs the same three build programs in the same order (B), core's first,
        // and links their three link flags in the same order (C).
        const s::options o{.where = s::home::inherited};
        s::project ws{s::files{{"mcpp.toml", R"cpp([workspace]
members = ["core", "cli", "gui", "app"]
)cpp"}, {"core/mcpp.toml", R"cpp([package]
name    = "core"
version = "0.1.0"

[targets.core]
kind = "lib"
)cpp"},
                               {"core/src/core.cppm", "export module t861_core;\nexport int core_v() { return 1; }\n"},
                               {"app/mcpp.toml", R"cpp([package]
name    = "app"
version = "0.1.0"

[dependencies]
cli = { path = "../cli" }
gui = { path = "../gui" }

[targets.app]
kind = "bin"
main = "src/main.cpp"
)cpp"},
                               {"app/src/main.cpp", "import t861_cli;\nimport t861_gui;\nint main() { return cli_v() + gui_v() == 2 ? 0 : 1; }\n"}}};
        for (std::string_view m : {"cli", "gui"}) {
            ws.write(std::format("{}/mcpp.toml", m), std::format(R"cpp([package]
name    = "{0}"
version = "0.1.0"

[dependencies]
core = {{ path = "../core" }}

[targets.{0}]
kind = "lib"
)cpp", m));
            ws.write(std::format("{0}/src/{0}.cppm", m), std::format("export module t861_{0};\nimport t861_core;\nexport int {0}_v() {{ return core_v(); }}\n", m));
        }
        for (std::string_view m : {"core", "cli", "gui"}) ws.write(std::format("{}/build.mcpp", m), std::format(R"cpp(import mcpp;
int main() {{
    mcpp::define("T861_{0}=1");
    mcpp::link_flag("-Wl,-rpath,/t861/{0}");
    return 0;
}}
)cpp", m));
        struct snapshot { std::vector<std::string> list; std::vector<std::string> ninjas; std::map<std::string, std::string> caches; };
        auto take = [&] {
            snapshot sn;
            for (const auto& f : s::find_files(ws.at("target"), R"(build\.ninja)"))
                if (f.generic_string().find("/.build-mcpp/") == std::string::npos) sn.list.push_back(f.generic_string());
            std::ranges::sort(sn.list);
            expect(fatal(!sn.list.empty())) << "no build.ninja was written";
            for (const auto& f : sn.list) sn.ninjas.push_back(s::read_file(f));
            for (std::string_view m : {"core", "cli", "gui"}) sn.caches[std::string(m)] = ws.read(std::format("{}/target/.build-mcpp/build.mcpp.cache", m));
            return sn;
        };
        auto ran_lines = [](std::string_view log) {
            std::vector<std::string> out;
            const std::regex re{R"(^ *build\.mcpp ([a-z]+) .*ran [0-9])"};
            for (const auto& l : lines_of(log)) { std::smatch m; if (std::regex_search(l, m, re)) out.push_back(m[1].str()); }
            return out;
        };
        auto link_order = [](std::string_view ninja) {
            std::vector<std::string> out;
            const std::string t{ninja};
            const std::regex re{R"(-Wl,-rpath,/t861/([a-z]+))"};
            for (auto it = std::sregex_iterator(t.begin(), t.end(), re); it != std::sregex_iterator(); ++it)
                if (!std::ranges::contains(out, (*it)[1].str())) out.push_back((*it)[1].str());
            return out;
        };
        auto serial_log = ws.mcpp({"build", "--workspace", "-j", "1"}, o);
        expect(fatal(e2e::succeeded(serial_log))) << "the build at -j 1 failed\n" << s::text(serial_log);
        const auto serial = take();
        ws.remove("target");
        for (std::string_view m : {"core", "cli", "gui", "app"}) ws.remove(std::format("{}/target", m));
        auto concurrent_log = ws.mcpp({"build", "--workspace", "-j", "4"}, o);
        expect(fatal(e2e::succeeded(concurrent_log))) << "the build at -j 4 failed\n" << s::text(concurrent_log);
        const auto concurrent = take();
        expect(fatal(serial.list == concurrent.list)) << "A: the two builds wrote build.ninja in different places";
        for (std::size_t i = 0; i < serial.ninjas.size(); ++i)
            expect(fatal(serial.ninjas[i] == concurrent.ninjas[i])) << "A: build.ninja." << i + 1 << " differs between the build at -j 1 and the build at -j 4";
        for (const auto& [m, cache] : serial.caches)
            expect(fatal(cache == concurrent.caches.at(m))) << "A: " << m << ".cache differs between the build at -j 1 and the build at -j 4";
        const auto ran = ran_lines(s::text(serial_log));
        expect(fatal(ran.size() == 3u)) << "B: expected three programs to run\n" << s::text(serial_log);
        expect(fatal(ran == ran_lines(s::text(concurrent_log)))) << "B: the programs ran in another order at -j 4";
        expect(fatal(ran.front() == "core")) << "C: core's program did not run first";
        expect(fatal(link_order(serial.ninjas.front()).size() == 3u)) << "C: the link line does not carry the three programs' link flags";
        expect(link_order(serial.ninjas.front()) == link_order(concurrent.ninjas.front())) << "C: the link flags are in another order at -j 4";
    };

    "882 parent directory glob inputs"_test = [] {
        // mcpp::rerun_if_changed_glob over a parent directory reruns the build program when the
        // membership changes (appears, added, removed) and not for content or non-members;
        // an absolute pattern works alike; a glob under target/ is reported as unwatchable; a
        // git dependency's glob that leaves its package is refused.
        const auto tmp = s::case_dir();
        const auto REGISTRY_HOST = (s::shared_home() / "registry").generic_string();
        const auto home = tmp / "mcpp-home";
        s::project{home, {{"config.toml", std::format(R"cpp([xlings]
home = "{0}"
)cpp", REGISTRY_HOST)}}};
        const s::options o{.env = {{"MCPP_HOME", home.string()}}};
        s::project app{tmp / "ws/app", {{"mcpp.toml", R"cpp([package]
name = "parent-glob"
version = "0.1.0"

[targets.parent-glob]
kind = "bin"
main = "src/main.cpp"
)cpp"}, {"src/main.cpp", R"cpp(#include <cstdio>
int count_inputs();
int main() { std::printf("COUNT=%d\n", count_inputs()); }
)cpp"}, {"build.mcpp", R"cpp(import std;
import mcpp;
int main() {
    namespace fs = std::filesystem;
    const fs::path inputs = fs::path(mcpp::manifest_dir()) / "../inputs";
    mcpp::rerun_if_changed_glob("../inputs/**/*.in");
    int count = 0;
    std::error_code ec;
    for (const auto& entry : fs::recursive_directory_iterator(inputs, ec))
        if (entry.is_regular_file() && entry.path().extension() == ".in") ++count;
    const std::string output = std::string(mcpp::out_dir()) + "/count.cpp";
    { std::ofstream out(output); out << "int count_inputs() { return " << count << "; }\n"; }
    mcpp::generated(output.c_str());
    return 0;
}
)cpp"}}};
        const auto inputs = tmp / "ws/inputs";
        std::map<std::string, std::string> logs;
        auto build_count = [&](std::string_view step, int expected) {
            auto r = app.mcpp({"build"}, o);
            logs[std::string(step)] = s::text(r);
            expect(fatal(e2e::succeeded(r))) << "build " << step << " failed\n" << s::text(r);
            const auto got = s::last_starting(app.mcpp({"run"}, o).out, "COUNT=");
            expect(fatal(got == std::format("COUNT={}", expected))) << step << " expected COUNT=" << expected << ", got " << got;
        };
        build_count("missing", 0);
        s::project{inputs, {{"a.in", "a\n"}}};
        build_count("appeared", 1);
        s::project{inputs, {{"nested/b.in", "b\n"}}};
        build_count("added", 2);
        fs::remove(inputs / "nested/b.in");
        build_count("removed", 1);
        s::project{inputs, {{"a.in", "different content\n"}, {"ignored.txt", "not an input\n"}}};
        build_count("content", 1);
        build_count("unchanged", 1);
        for (std::string_view step : {"content", "unchanged"})
            expect(fatal(s::no_line(logs[std::string(step)], R"(^ *build\.mcpp .* ran [0-9])"))) << step << " reran the build program despite unchanged membership";
        const auto original = app.read("build.mcpp");
        const auto INPUTS_HOST = fs::canonical(inputs).generic_string();
        auto absolute = original;
        absolute.replace(absolute.find("\"../inputs/**/*.in\""), 19, "\"" + INPUTS_HOST + "/**/*.in\"");
        app.write("build.mcpp", absolute);
        expect(fatal(e2e::contains(app.read("build.mcpp"), INPUTS_HOST + "/**/*.in"))) << "the fixture did not take the absolute pattern";
        build_count("absolute", 1);
        s::project{inputs, {{"c.in", "c\n"}}};
        build_count("absolute-added", 2);
        fs::remove(inputs / "c.in");
        std::string second;
        for (const auto& l : lines_of(original)) {
            second += l + "\n";
            if (std::regex_search(l, std::regex{R"(rerun_if_changed_glob\("\.\./inputs)"})) second += "    mcpp::rerun_if_changed_glob(\"target/**/*.in\");\n";
        }
        app.write("build.mcpp", second);
        expect(fatal(e2e::contains(app.read("build.mcpp"), "rerun_if_changed_glob(\"target/"))) << "the fixture did not take the second glob";
        auto r = app.mcpp({"build"}, o);
        expect(fatal(e2e::succeeded(r))) << "build with an unwatchable glob failed\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "rerun_if_changed_glob(\"target/**/*.in\") can never re-run it"))) << "the unwatchable glob was not reported\n" << s::text(r);
        app.write("build.mcpp", original);

        s::project origin{tmp / "origin", {{"mcpp.toml", R"cpp([package]
name = "sealed"
version = "0.1.0"

[targets.sealed]
kind = "lib"
)cpp"}, {"src/sealed.cppm", "export module t882_sealed;\nexport int sealed_value() { return 1; }\n"}, {"build.mcpp", R"cpp(import mcpp;
int main() {
    mcpp::rerun_if_changed_glob("../outside/**/*.in");
    return 0;
}
)cpp"}}};
        auto git = [&](std::vector<std::string> args) {
            args.insert(args.begin(), "git");
            auto g = e2e::run({.argv = args, .cwd = origin.dir()});
            expect(fatal(e2e::succeeded(g))) << "git failed\n" << s::text(g);
            return g.out;
        };
        git({"init", "--quiet"});
        git({"config", "user.email", "test@local"});
        git({"config", "user.name", "test"});
        git({"add", "-A"});
        git({"commit", "--quiet", "-m", "init"});
        auto REV = git({"rev-parse", "HEAD"});
        while (!REV.empty() && (REV.back() == '\n' || REV.back() == '\r')) REV.pop_back();
        const auto ORIGIN_HOST = origin.dir().generic_string();
        s::project consumer{tmp / "consumer", {{"mcpp.toml", std::format(R"cpp([package]
name = "consumer"
version = "0.1.0"

[dependencies]
sealed = {{ git = "{0}", rev = "{1}" }}
)cpp", ORIGIN_HOST, REV)}, {"src/main.cpp", "import t882_sealed;\nint main() { return sealed_value() == 1 ? 0 : 1; }\n"}}};
        r = consumer.mcpp({"build"}, o);
        expect(fatal(failed(r))) << "a git dependency's glob that leaves its package was accepted\n" << s::text(r);
        expect(e2e::contains(s::text(r), "which leaves the package")) << "the refusal did not name the escaping glob\n" << s::text(r);
    };
    "894 the position reading is kept and reported"_test[s::gcc] = [] {
        // A virtual workspace root's [profile.<name>] still reaches a member by its position and
        // says so naming [workspace.profile.<name>]; a member's own table replaces it whole; a
        // root package's own table is not a position reading, while its member is told.
        const auto tmp = s::case_dir();
        const s::options o{.where = s::home::inherited};
        auto flags_of = [](const s::project& ws, std::string_view suffix) {
            std::string out;
            for (const auto& db : s::find_files(ws.at("target"), R"(compile_commands\.json)"))
                for (auto& e : s::json_file(db)) {
                    auto file = e["file"].get<std::string>();
                    std::ranges::replace(file, '\\', '/');
                    if (!file.ends_with(suffix)) continue;
                    if (e.contains("arguments") && !e["arguments"].empty()) for (auto& a : e["arguments"]) out += a.get<std::string>() + " ";
                    else out += e["command"].get<std::string>() + " ";
                    out += "\n";
                }
            return out;
        };
        auto member = [](const s::project& ws, std::string_view dir, std::string_view extra) {
            ws.write(std::format("{}/mcpp.toml", dir), std::format("[package]\nname = \"{0}\"\nversion = \"0.1.0\"\n[targets.{0}]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n{1}\n", dir, extra));
            ws.write(std::format("{}/src/main.cpp", dir), "int main() { return 0; }\n");
        };
        s::project virt{tmp / "virtual", {{"mcpp.toml", "[workspace]\nmembers = [\"plain\", \"own\"]\n\n[profile.release]\ncxxflags = [\"-DROOT_RELEASE=1\"]\n"}}};
        member(virt, "plain", "");
        member(virt, "own", "[profile.release]\ncxxflags = [\"-DOWN_RELEASE=1\"]");
        auto r = virt.mcpp({"build", "-p", "plain", "--release"}, o);
        expect(fatal(e2e::succeeded(r))) << "plain\n" << s::text(r);
        expect(fatal(e2e::contains(flags_of(virt, "plain/src/main.cpp"), "-DROOT_RELEASE=1"))) << "the root's [profile.release] no longer reaches the member by position";
        expect(fatal(e2e::contains(s::text(r), "[profile.<name>] on the workspace root reaches every member by its position"))) << "the position reading said nothing\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "[workspace.profile.<name>]"))) << "the warning names no canonical spelling\n" << s::text(r);
        r = virt.mcpp({"build", "-p", "own", "--release"}, o);
        expect(fatal(e2e::succeeded(r))) << "own\n" << s::text(r);
        const auto got = flags_of(virt, "own/src/main.cpp");
        expect(fatal(e2e::contains(got, "-DOWN_RELEASE=1"))) << "the member's own [profile.release] was lost: " << got;
        expect(fatal(s::lacks(got, "-DROOT_RELEASE=1"))) << "the position reading merged a named table it used to replace whole: " << got;
        s::project rooted{tmp / "rooted", {{"mcpp.toml", "[package]\nname = \"root\"\nversion = \"0.1.0\"\n[targets.root]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n[workspace]\nmembers = [\"sub\"]\n\n[profile.release]\ncxxflags = [\"-DROOT_RELEASE=1\"]\n"},
                                           {"src/main.cpp", "int main() { return 0; }\n"}}};
        member(rooted, "sub", "");
        r = rooted.mcpp({"build", "--release"}, o);
        expect(fatal(e2e::succeeded(r))) << "root package\n" << s::text(r);
        expect(fatal(s::lacks(s::text(r), "workspace-position") && s::lacks(s::text(r), "by its position"))) << "the root package's own table was reported as a position reading\n" << s::text(r);
        r = rooted.mcpp({"build", "-p", "sub", "--release"}, o);
        expect(fatal(e2e::succeeded(r))) << "sub\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "reaches member 'sub' by its position"))) << "a member that received the root's table by position was not told\n" << s::text(r);
        expect(e2e::contains(flags_of(rooted, "sub/src/main.cpp"), "-DROOT_RELEASE=1")) << "the position reading changed for a rooted workspace";
    };
    "929 release trims paths and defines ndebug"_test[s::gcc][s::elf][s::unix_shell] = [] {
        // A release trims the paths an artifact carries (__FILE__, source_location: the same in
        // two checkouts, no project path) and defines NDEBUG; dev keeps both; [profile.release]
        // ndebug/trim_paths = false keep them; debug = true writes a source map back to the root.
        const auto work = s::case_dir();
        const s::options o{.env = {{"NO_COLOR", "1"}}};
        const auto GCC_VERSION = s::gcc_version();
        auto mk = [&](std::string_view dir, std::string_view extra) {
            const std::string two{extra};
            return s::project{work / dir, {{"mcpp.toml", std::format(R"cpp([package]
name    = "app"
version = "1.2.0"
[toolchain]
default = "gcc@{0}"
{1}
)cpp", GCC_VERSION, two)}, {"src/main.cpp", R"cpp(#include <cassert>
import std;
int main() {
    std::cout << "file " << __FILE__ << ' ' << std::source_location::current().file_name()
              << std::endl;   // flushed: the assert below aborts the process
    assert(false && "assert fired");
}
)cpp"}}};
        };
        auto strings = [](const fs::path& f) {  // `strings -a`: the printable runs of four or more
            std::vector<std::string> out;
            std::string run;
            for (char ch : s::read_file(f)) {
                if (ch >= 0x20 && ch < 0x7f) { run += ch; continue; }
                if (run.size() >= 4) out.push_back(run);
                run.clear();
            }
            if (run.size() >= 4) out.push_back(run);
            return out;
        };
        auto newest_app = [](const s::project& p) {
            std::optional<fs::path> newest;
            for (const auto& f : s::glob(p.at("target"), "*/*/bin/app"))
                if (!newest || fs::last_write_time(f) > fs::last_write_time(*newest)) newest = f;
            expect(fatal(newest.has_value())) << "no target/*/*/bin/app";
            return *newest;
        };
        auto pa = mk("a", "");
        auto r = pa.mcpp({"run", "--release"}, o);
        expect(fatal(e2e::succeeded(r))) << "R2b: release ran the assert\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "file app@1.2.0/src/main.cpp app@1.2.0/src/main.cpp"))) << "R2: release did not trim __FILE__ and source_location\n" << s::text(r);
        const auto a = newest_app(pa);
        expect(fatal(std::ranges::none_of(strings(a), [&](const std::string& t) { return t.find(work.string()) != std::string::npos; }))) << "R2: the release artifact still carries the project's path";
        auto pb = mk("b", "");
        expect(fatal(e2e::succeeded(pb.mcpp({"build", "--release"}, o)))) << "R2: the second checkout failed";
        auto with_name = [&](const fs::path& f) { std::vector<std::string> v; for (auto& t : strings(f)) if (t.find("app@1.2.0") != std::string::npos) v.push_back(t); return v; };
        expect(fatal(with_name(a) == with_name(newest_app(pb)))) << "R2: two checkouts embed different paths";
        r = pa.mcpp({"run"}, o);
        expect(fatal(r.status != 0)) << "R2b: dev did not run the assert\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "file " + (work / "a/src/main.cpp").string()))) << "R2: dev trimmed a path\n" << s::text(r);
        auto pc = mk("c", "[profile.release]\nndebug     = false\ntrim_paths = false");
        r = pc.mcpp({"run", "--release"}, o);
        expect(fatal(r.status != 0)) << "R2b: ndebug = false did not keep the assert\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "file " + (work / "c/src/main.cpp").string()))) << "R2: trim_paths = false still trimmed\n" << s::text(r);
        auto pd = mk("d", "[profile.release]\ndebug = true");
        expect(fatal(e2e::succeeded(pd.mcpp({"build", "--release"}, o)))) << "release with debug failed";
        const auto g = s::glob(pd.at("target"), ".build/*/source-map.gdbinit");
        expect(fatal(!g.empty())) << "no source-map.gdbinit";
        expect(e2e::contains(s::read_file(g.front()), "set substitute-path app@1.2.0 " + (work / "d").string())) << "source-map.gdbinit does not map the root package back";
    };
    "1003 one program one variant"_test[s::gcc] = [] {
        // Two programs of a workspace may reach two patched variants of one package, each with a
        // source tree of its own; one program reaching both is refused naming the package and
        // both variants.
        const s::options o{.where = s::home::inherited};
        auto mark = [](int value) {
            return std::format("--- a/zlib-1.3.2/zlib.h\n+++ b/zlib-1.3.2/zlib.h\n@@ -31,4 +31,6 @@\n #ifndef ZLIB_H\n #define ZLIB_H\n \n+#define MCPP_MARK {}\n+\n #ifdef ZLIB_BUILD\n", value);
        };
        s::project ws{s::files{{"patches/p1.patch", mark(1)}, {"patches/p2.patch", mark(2)}, {"mcpp.toml", "[workspace]\nmembers = [\"a\", \"one\", \"two\"]\n"},
                               {"a/mcpp.toml", R"cpp([package]
name    = "a"
version = "0.1.0"

[dependencies]
"compat.zlib" = { version = "1.3.2", patches = ["../patches/p1.patch"] }
)cpp"}, {"a/src/a.cppm", R"cpp(module;
#include <zlib.h>
export module a;
export int a_mark() { return MCPP_MARK; }
)cpp"},
                               {"one/mcpp.toml", "[package]\nname = \"one\"\nversion = \"0.1.0\"\n\n[dependencies]\na = { path = \"../a\" }\n"},
                               {"one/src/main.cpp", "import std;\nimport a;\nint main() { std::println(\"one {}\", a_mark()); }\n"},
                               {"two/mcpp.toml", R"cpp([package]
name    = "two"
version = "0.1.0"

[dependencies]
"compat.zlib" = { version = "1.3.2", patches = ["../patches/p2.patch"] }
)cpp"},
                               {"two/src/main.cpp", "#include <zlib.h>\n#include <cstdio>\nint main() { std::printf(\"two %d %s\\n\", MCPP_MARK, zlibVersion()); }\n"}}};
        auto r = ws.mcpp({"build", "--workspace"}, o);
        expect(fatal(e2e::succeeded(r))) << "two programs with two variants did not build\n" << s::text(r);
        r = ws.mcpp({"run", "-p", "one"}, o);
        expect(fatal(e2e::succeeded(r))) << "one did not run\n" << s::text(r);
        expect(fatal(s::has_line(s::text(r), "^one 1"))) << "one did not see its patch\n" << s::text(r);
        r = ws.mcpp({"run", "-p", "two"}, o);
        expect(fatal(e2e::succeeded(r))) << "two did not run\n" << s::text(r);
        expect(fatal(s::has_line(s::text(r), "^two 2 1.3.2"))) << "two did not see its patch\n" << s::text(r);
        std::size_t trees = 0;
        for (const auto& e : entries(s::case_home(s::home::inherited) / "cache/src/compat.zlib"))
            trees += e.filename().string().starts_with("1.3.2+p");
        expect(fatal(trees == 2u)) << "the two variants do not have a tree each (" << trees << ")";
        ws.write("mcpp.toml", "[workspace]\nmembers = [\"a\", \"one\", \"two\", \"three\"]\n");
        ws.write("three/mcpp.toml", R"cpp([package]
name    = "three"
version = "0.1.0"

[dependencies]
a = { path = "../a" }
"compat.zlib" = { version = "1.3.2", patches = ["../patches/p2.patch"] }
)cpp");
        ws.write("three/src/main.cpp", "import a;\nint main() { return a_mark() == 0; }\n");
        r = ws.mcpp({"build", "-p", "three"}, o);
        expect(fatal(failed(r))) << "a program with two variants was accepted\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "reaches two variants of 'compat.zlib'"))) << "the refusal does not name the package\n" << s::text(r);
        expect(s::count_lines(s::text(r), "compat.zlib+p") >= 2u) << "the refusal does not name both variants\n" << s::text(r);
    };
    "952 a build interrupted in another process space continues"_test[s::gcc][s::elf] = [] {
        // mcpp#952, design 2026-11-19 §10.3 C and D, §10.6. A build killed inside a pid namespace of
        // its own leaves admitted compiler units this process space can never observe. The next
        // build continues. GCC's compiles wrote below attempts of their own, so they are settled
        // without being observed and nothing is reported; a compiler that writes in place would be
        // settled as abandoned and reported once (`compiler-run/unobservable`). `mcpp clean` then
        // leaves no generation of the configuration behind.
        const auto unshare = s::on_path("unshare");
        const auto timeout = s::on_path("timeout");
        if (!unshare || !timeout || !e2e::succeeded(s::run(*unshare, {"-Urpf", "--mount-proc", "true"})))
            skip("952 -- no new pid namespace on this machine");
        const auto root = s::case_dir();
        std::vector<std::pair<std::string, std::string>> seed{
            {"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}};
        std::string main_cpp = "import std;\n", body = "int main() { int s = 0;";
        for (int i = 0; i < 24; ++i) {
            seed.emplace_back(std::format("src/u{}.cpp", i), std::format(
                "import std;\nint f{0}(int x) {{ std::vector<std::string> v; for (int i = 0; i < x; ++i) "
                "v.push_back(std::format(\"{{}}\", i)); std::ranges::sort(v); return (int)v.size(); }}\n", i));
            main_cpp += std::format("int f{}(int);\n", i);
            body += std::format(" s += f{}(3);", i);
        }
        seed.emplace_back("src/main.cpp", main_cpp + body + " std::println(\"{}\", s); }\n");
        auto pending = [](const fs::path& dir) {
            std::size_t n = 0;
            for (auto const& a : s::find_files(dir / ".mcpp", "admitted"))
                if (!fs::exists(a.parent_path() / "retired")) ++n;
            return n;
        };
        std::optional<s::project> hit;
        for (auto const* t : {"0.8", "1.0", "1.4", "1.8", "2.2", "2.6", "3.2"}) {
            s::project p(root / t, {});
            for (auto const& [name, text] : seed) p.write(name, text);
            e2e::command killed{.argv = {unshare->string(), "-Urpf", "--mount-proc", timeout->string(), "-s", "KILL", t,
                                         s::mcpp_path(), "build"},
                                .cwd = p.dir(), .env = {{"MCPP_JOBS", "8"}}, .timeout = std::chrono::minutes{2}};
            (void)e2e::run(killed);
            if (pending(p.dir()) > 0) { hit.emplace(std::move(p)); break; }
        }
        if (!hit) skip("952 -- no kill landed while a compiler was admitted");
        auto r = hit->mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "the build after the interrupted one was refused: " << s::text(r);
        expect(s::count_lines(s::text(r), "cannot be observed from this process space") == 0u)
            << "a relocated attempt was observed: " << s::text(r);
        r = hit->mcpp({"clean"});
        expect(fatal(e2e::succeeded(r))) << "mcpp clean failed: " << s::text(r);
        expect(s::find_files(hit->dir() / ".mcpp", "owner").empty()) << "a compiler-run generation survived mcpp clean";
    };
    "a record that the end of the machine left empty is refused with the way out"_test[s::gcc][s::elf] = [] {
        // A record of a build is replaced whole, which holds when a process ends and not when the machine
        // does: what was written in the seconds before is empty (2026-12-23). The next build names the way
        // out, and it is one.
        s::project p({{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n"}, {"src/main.cpp", "int main() { return 0; }\n"}});
        auto r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        std::vector<fs::path> runs;
        for (const auto& at : fs::directory_iterator(p.at(".mcpp/compiler-runs"))) runs.push_back(at.path());
        expect(fatal(eq(runs.size(), std::size_t{1}))) << "the runs of the configuration were not found";
        for (int slot = 0; slot < 256; ++slot) std::ofstream(runs.front() / std::format("slots/slot-{}.reservation", slot)).close();
        const auto attempt = runs.front() / "run-1-1-0/attempts/1-1-0";
        fs::create_directories(attempt);
        std::ofstream(attempt / "prepared").close();
        p.write("src/main.cpp", "int main() { return 1 - 1; }\n");
        r = p.mcpp({"build"});
        expect(r.started && r.status != 0) << s::text(r);
        expect(e2e::contains(s::text(r), "mcpp clean, then build again")) << s::text(r);
        r = p.mcpp({"clean"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        r = p.mcpp({"build"});
        expect(e2e::succeeded(r)) << s::text(r);
    };
    "952 a compiler that outlives its build writes only its own attempt"_test[s::gcc][s::elf] = [] {
        // Design 2026-11-19 §10.6 (N1). A build is cut while two compiles run -- a module
        // interface, compiled under the GCC schedule that publishes its BMI early, and a plain
        // unit -- and its compilers, units of their own, keep running. Writing in place, the
        // next build waited for them and was refused (`compiler-run-occupied`); writing below
        // their attempts, the next build continues at once, and what the orphans write after it
        // reaches nothing it published.
        const auto bash = s::on_path("bash"), setsid = s::on_path("setsid"), pgrep = s::on_path("pgrep");
        if (!bash || !setsid || !pgrep || !s::on_path("pkill"))
            skip("952 -- bash, setsid, pgrep and pkill are needed to cut a build and keep its compilers");
        // About 15 s of constant evaluation each on GCC 16.1.
        auto spin = [](std::string_view name) {
            return std::format("constexpr unsigned long long {}(unsigned long long x) {{\n"
                               "    for (unsigned k = 0; k < 3000; ++k)\n"
                               "        for (unsigned j = 0; j < 3000; ++j) x = x * 6364136223846793005ull + 1442695040888963407ull;\n"
                               "    return x;\n}}\n", name);
        };
        s::project p({{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[build]\n"
                                    "cxxflags = [\"-fconstexpr-ops-limit=4294967296\"]\n\n"
                                    "[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}});
        p.write("src/slow.cppm", "export module slow;\n" + spin("spin_m")
                + "export unsigned long long slow_value() { constexpr auto v = spin_m(1); return v % 1000; }\n");
        p.write("src/plain.cpp", spin("spin_p") + "unsigned long long plain_value() { constexpr auto v = spin_p(2); return v % 1000; }\n");
        p.write("src/main.cpp", "import std;\nimport slow;\nunsigned long long plain_value();\n"
                                "int main() { std::println(\"{}\", slow_value() + plain_value()); }\n");
        // A file the builds published: below the build directory and not below an attempt.
        auto published = [&](std::string_view name) {
            std::vector<fs::path> out;
            for (const auto& f : s::find_files(p.at("target"), name))
                if (!f.generic_string().contains("/.mcpp-attempts/")) out.push_back(f);
            return out;
        };
        auto app = [&] {
            for (const auto& f : published("app"))
                if (f.parent_path().filename() == "bin") return output_of(f);
            return std::string{};
        };
        // The compiles of the two units (the auxiliary name `-dumpbase` is the compiles', not the
        // scans'), of this project.
        const auto running = std::format(
            "n=0; for c in $(pgrep -f 'cc1plus .*-dumpbase (slow[.]m|plain)'); do "
            "grep -q '{0}/' /proc/$c/cmdline 2>/dev/null && n=$((n+1)); done; echo $n", p.dir().string());
        // A helper whose build ended ends its compiler's unit; one killed outright cannot, and its
        // compiler, the unit's, runs on. The helpers first, by their own ids, then the build's group.
        const auto script = std::format(
            "cd '{0}' && {1} bash -c 'echo $$ > build.pid; exec \"$0\" build' '{2}' > cut.log 2>&1 &\n"
            "for i in $(seq 1 1200); do [ \"$({3})\" -ge 2 ] && break; sleep 0.1; done\n"
            "sleep 1\n"
            "pkill -KILL -f '^{0}/target/[^ ]*/mcpp (__compiler-cap|bmi-supervise|bmi-compile)'\n"
            "kill -KILL -- -$(cat build.pid); wait; {3}\n",
            p.dir().string(), setsid->string(), s::mcpp_path(), running);
        auto cut = s::run(*bash, {"-c", script});
        if (std::atoi(cut.out.c_str()) < 2) skip("952 -- the compilers had ended when the build was cut");
        auto r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "the build after the cut one was refused: " << s::text(r);
        expect(!e2e::contains(s::text(r), "compiler-run-occupied")) << s::text(r);
        expect(!e2e::contains(s::text(r), "cannot be observed")) << "a relocated attempt was observed: " << s::text(r);
        const auto object = published(R"(plain\.o)");
        const auto bmi = published(R"(slow\.gcm)");
        expect(fatal(object.size() == 1u && bmi.size() == 1u)) << "the published object and BMI were not found";
        const auto objectBytes = s::read_file(object.front()), bmiBytes = s::read_file(bmi.front());
        const auto value = app();
        expect(fatal(!value.empty())) << "the program does not run";
        // The orphans end on their own; what they write after the build lands below their attempts,
        // which the build removed.
        for (int i = 0; i < 1800 && std::atoi(s::run(*bash, {"-c", running}).out.c_str()) > 0; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        expect(eq(s::read_file(object.front()), objectBytes)) << "an orphan rewrote the published object";
        expect(eq(s::read_file(bmi.front()), bmiBytes)) << "an orphan rewrote the published BMI";
        r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(eq(app(), value));
        std::size_t attempts = 0;
        for (const auto& f : s::find_files(p.at("target"), ".*"))
            attempts += f.generic_string().contains("/.mcpp-attempts/");
        expect(eq(attempts, 0u)) << "an attempt's files outlived the builds";
    };
    "952 a clang compile names its auxiliary outputs after the published object"_test[s::llvm][s::elf] = [] {
        // Design 2026-11-19 §10.6, P3. A clang driver that takes `-dumpdir`, which detection asks
        // of it, compiles below an attempt as GCC does. Told the object's final name, it writes a
        // split-DWARF file beside the published object, `<object stem>.<source stem>.dwo`: none
        // is left below an attempt, and a second build does nothing.
        const s::options home{.where = s::home::inherited};
        s::project p({{"mcpp.toml", std::format("[package]\nname = \"aux\"\nversion = \"0.1.0\"\n"
                                                "[toolchain]\ndefault = \"llvm@{}\"\n"
                                                "[build]\ncxxflags = [\"-gsplit-dwarf\"]\n"
                                                "[targets.aux]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n",
                                                s::llvm_version())},
                      {"src/helper.cpp", "int helper() { return 42; }\n"},
                      {"src/main.cpp", "int helper();\nint main() { return helper() == 42 ? 0 : 1; }\n"}});
        auto r = p.mcpp({"build"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        std::string ninja;
        for (const auto& f : s::find_files(p.at("target"), R"(build\.ninja)")) ninja += s::read_file(f);
        expect(fatal(e2e::contains(ninja, "--relocate dumpdir"))) << "the driver's compiles were not relocated";
        const auto dwo = s::find_files(p.at("target"), R"(.*\.dwo)");
        expect(fatal(!dwo.empty())) << "no split-DWARF file was written";
        for (const auto& f : dwo) {
            expect(!f.generic_string().contains("/.mcpp-attempts/")) << "a .dwo is below an attempt: " << f;
            const auto name = f.filename().string();
            bool beside = false;
            for (const auto& o : s::find_files(f.parent_path(), R"(.*\.o)"))
                beside |= o.parent_path() == f.parent_path() && name.starts_with(o.stem().string() + ".");
            expect(beside) << f << " is not named after an object beside it";
        }
        r = p.mcpp({"build", "--verbose"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(eq(s::count_matching(s::text(r), R"(^\[[0-9]+/)"), 0u)) << "the second build compiled again:\n"
                                                                       << s::text(r);
    };
}};

}  // namespace
