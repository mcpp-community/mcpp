// A toolchain mcpp does not manage: one named by path, one a build program's toolchain phase
// states, and an external toolchain that finds mcpp's own ninja (formerly tests/e2e/875, 876,
// 1004).
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

// `text` with the characters an ECMAScript expression reads specially escaped.
std::string literal(std::string_view text) {
    static constexpr std::string_view special = R"(\^$.|?*+()[]{})";
    std::string out;
    for (char c : text) {
        if (special.contains(c)) out += '\\';
        out += c;
    }
    return out;
}

// A tree of the llvm payload's programs and directories, by links: `bin/` holds a link to each of
// its programs but the `.cfg` files, and include, lib, share and libexec are links.
fs::path llvm_tree(const fs::path& at) {
    const auto root = s::payload_root("xim-x-llvm", s::llvm_version());
    fs::create_directories(at / "bin");
    for (const auto& f : fs::directory_iterator(root / "bin"))
        if (f.path().extension() != ".cfg") fs::create_symlink(f.path(), at / "bin" / f.path().filename());
    for (std::string d : {"include", "lib", "share", "libexec"})
        if (fs::exists(root / d)) fs::create_directory_symlink(root / d, at / d);
    return root;
}

E2E custom{"custom", s::home_fixture, [] {
    "875 toolchain by path"_test[s::llvm][s::unix_shell][s::symlink] = [] {
        // `[toolchain] default = { path = ... }` (mcpp#755): a toolchain tree named by path builds
        // with its launcher and its stated linker, is reported as custom, writes nothing into the
        // tree, keeps the fast path until one of its programs changes, is named by MCPP_TOOLCHAIN
        // too, and is identified (a contradicting family, a tree with no driver, and a gcc tree
        // that states ld are refused; a tree that holds both families is said once).
        const auto llvm_root = s::payload_root("xim-x-llvm", s::llvm_version());
        if (!fs::exists(llvm_root / "bin/clang++")) skip(std::format("no llvm payload installed ({})", llvm_root.string()));
        const auto work = s::case_dir();
        const auto T = work / "llvm";
        llvm_tree(T);
        const auto wrapper = work / "ld-wrapper";
        const auto linked = work / "ld-wrapper.log";
        s::write_executable(wrapper, std::format("#!/bin/sh\necho \"$@\" >> '{}'\nexec \"{}/bin/ld.lld\" \"$@\"\n",
                                                 linked.string(), llvm_root.string()));
        const s::options o{.env = {{"NO_COLOR", "1"}}};
        s::project app(work / "app", {{"src/main.cpp", "#include <cstdio>\nint main() { std::puts(\"built by a toolchain named by path\"); return 0; }\n"}});
        auto write_manifest = [&](const fs::path& root, std::string_view extra) {
            app.write("mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[toolchain]\ndefault = {{ path = \"{}\"{} }}\n", root.string(), extra));
        };
        write_manifest(T, std::format(", launcher = \"/usr/bin/env\", tools = {{ ld = \"{}\" }}", wrapper.string()));
        app.remove("target");
        auto r = app.mcpp({"build"}, o);
        auto out = s::text(r);
        expect(fatal(e2e::succeeded(r))) << "FAIL: the build failed: " << out;
        expect(fatal(s::has_line(out, std::format(R"(Using toolchain clang .* ← {}  \[custom · mcpp\.toml:[0-9]*\])", literal(T.string()))))) << "FAIL: no Using line for the toolchain: " << out;
        expect(fatal(s::has_line(out, "Finished .* · custom: toolchain"))) << "FAIL: Finished does not summarise the source: " << out;
        const auto bins = s::glob(app.at("target"), "*/*/bin/app");
        expect(fatal(!bins.empty())) << "no app";
        auto run = s::run(bins.front()).out;
        while (run.ends_with('\n')) run.pop_back();
        expect(fatal(run == "built by a toolchain named by path")) << "FAIL: the program did not run: " << run;
        std::string ninja;
        for (const auto& n : s::glob(app.at("target"), ".build/*/build.ninja")) ninja += s::read_file(n);
        expect(fatal(s::has_line(ninja, std::format(R"(^cxx *= /usr/bin/env {}/bin/clang\+\+)", literal(T.string()))))) << "FAIL: the launcher does not prefix the compiler";
        expect(fatal(e2e::contains(ninja, "--ld-path=" + wrapper.string()))) << "FAIL: the stated linker is not named";
        expect(fatal(fs::exists(linked) && !s::read_file(linked).empty())) << "FAIL: the stated linker did not run";
        bool cfg = false;
        for (const auto& e : fs::directory_iterator(T)) {
            if (e.path().extension() == ".cfg") cfg = true;
            if (e.is_directory() && !e.is_symlink())
                for (const auto& f : fs::directory_iterator(e.path()))
                    if (f.path().extension() == ".cfg") cfg = true;
        }
        expect(fatal(!cfg)) << "FAIL: mcpp wrote a cfg into the tree";
        out = s::text(app.mcpp({"build", "-v"}, o));
        expect(fatal(s::lacks(out, "fast-path: build declined"))) << "FAIL: an unchanged build declined the fast path: " << out;
        fs::last_write_time(wrapper, fs::file_time_type::clock::now() + std::chrono::minutes{1});
        out = s::text(app.mcpp({"build", "-v"}, o));
        expect(fatal(e2e::contains(out, "a program of the toolchain named by path changed"))) << "FAIL: a changed linker was not noticed: " << out;
        app.write("mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n");
        app.remove("target");
        s::options env_named = o;
        env_named.env.emplace_back("MCPP_TOOLCHAIN", "path:" + T.string());
        r = app.mcpp({"build"}, env_named);
        out = s::text(r);
        expect(fatal(e2e::succeeded(r))) << "FAIL: MCPP_TOOLCHAIN=path: failed: " << out;
        expect(fatal(e2e::contains(out, "[custom · env MCPP_TOOLCHAIN]"))) << "FAIL: the env-named toolchain is not reported: " << out;
        write_manifest(T, std::format(", family = \"gcc\", tools = {{ cxx = \"{}\" }}", (T / "bin/clang++").string()));
        app.remove("target");
        out = s::text(app.mcpp({"build"}, o));
        expect(fatal(e2e::contains(out, "stated as family \"gcc\""))) << "FAIL: a contradicting family was accepted: " << out;
        fs::create_directories(work / "empty/bin");
        write_manifest(work / "empty", "");
        out = s::text(app.mcpp({"build"}, o));
        expect(fatal(e2e::contains(out, "no C++ driver in bin/"))) << "FAIL: a tree without a driver was accepted: " << out;
        // A tree that holds both families (`/usr`) builds with clang and says so, with the key
        // that takes gcc (design 2026-11-27 §10.2).
        s::write_executable(T / "bin/g++", "#!/bin/sh\necho 13.2.0\n");
        write_manifest(T, "");
        app.remove("target");
        r = app.mcpp({"build"}, o);
        out = s::text(r);
        expect(fatal(e2e::succeeded(r))) << "FAIL: a tree that holds both families did not build: " << out;
        expect(fatal(e2e::contains(out, "and gcc 13.2.0; clang is used"))) << "FAIL: the two families were not said: " << out;
        expect(fatal(e2e::contains(out, "`family = \"gcc\"` in the [toolchain] table uses the other"))) << "FAIL: " << out;
        fs::remove(T / "bin/g++");
        // The newest numeric gcc of ~/.mcpp, when it has a g++.
        const auto gcc_base = fs::path(s::env("HOME").value_or("")) / ".mcpp/registry/data/xpkgs/xim-x-gcc";
        std::string gcc_ver;
        static const std::regex numeric{R"([0-9]+(\.[0-9]+)*)"};
        std::vector<std::string> versions;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(gcc_base, ec))
            if (std::regex_match(e.path().filename().string(), numeric)) versions.push_back(e.path().filename().string());
        std::ranges::sort(versions, [](const std::string& a, const std::string& b) {
            std::istringstream x(a), y(b);
            for (std::string p, q;;) {
                const bool more_a = static_cast<bool>(std::getline(x, p, '.')), more_b = static_cast<bool>(std::getline(y, q, '.'));
                if (!more_a || !more_b) return !more_a && more_b;
                if (std::stoull(p) != std::stoull(q)) return std::stoull(p) < std::stoull(q);
            }
        });
        if (!versions.empty()) gcc_ver = versions.back();
        if (!gcc_ver.empty() && fs::exists(gcc_base / gcc_ver / "bin/g++")) {
            write_manifest(gcc_base / gcc_ver, std::format(", tools = {{ ld = \"{}\" }}", wrapper.string()));
            app.remove("target");
            out = s::text(app.mcpp({"build"}, o));
            expect(fatal(e2e::contains(out, "this is a gcc toolchain"))) << "FAIL: a gcc toolchain that states ld was accepted: " << out;
        } else {
            std::println("note: no gcc payload installed, so the gcc refusal is not exercised here");
        }
    };

    "the table of a toolchain named by path reaches the build programs"_test[s::llvm][s::unix_shell][s::symlink] = [] {
        // Design 2026-11-27 §3.1.1 (mcpp#1034): a build program is compiled by the toolchain the
        // project names by path with every field of its table, so the launcher and the stated
        // driver see the build program's compile as they see the project's; a changed launcher
        // rebuilds both.
        const auto llvm_root = s::payload_root("xim-x-llvm", s::llvm_version());
        if (!fs::exists(llvm_root / "bin/clang++")) skip(std::format("no llvm payload installed ({})", llvm_root.string()));
        const auto work = s::case_dir();
        const auto T = work / "llvm";
        llvm_tree(T);
        const auto log = work / "calls.log";
        const auto launcher = work / "launcher";
        s::write_executable(launcher, std::format("#!/bin/sh\necho \"launcher $*\" >> '{}'\nexec \"$@\"\n", log.string()));
        const auto driver = work / "driver" / "clang++";
        fs::create_directories(driver.parent_path());
        s::write_executable(driver, std::format("#!/bin/sh\necho \"driver $*\" >> '{}'\nexec '{}/bin/clang++' \"$@\"\n",
                                                log.string(), T.string()));
        s::project app(work / "app", {{"src/main.cpp", "int main() { return 0; }\n"},
                                      {"build.mcpp", "int main() { return 0; }\n"}});
        app.write("mcpp.toml", std::format(
            "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[toolchain]\n"
            "default = {{ path = \"{}\", launcher = \"{}\", tools = {{ cxx = \"{}\" }} }}\n",
            T.string(), launcher.string(), driver.string()));
        const s::options o{.env = {{"NO_COLOR", "1"}}};
        auto r = app.mcpp({"build"}, o);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        auto calls = s::read_file(log);
        for (const std::string_view who : {"launcher", "driver"})
            for (const std::string_view unit : {"build.mcpp", "main.cpp"})
                expect(s::has_line(calls, std::format("^{} .*{}", who, literal(unit))))
                    << "the compile of " << unit << " did not go through the " << who << ":\n" << calls;
        // Another launcher is another toolchain: the build program is compiled again.
        s::write_executable(launcher, std::format("#!/bin/sh\necho \"launcher2 $*\" >> '{}'\nexec \"$@\"\n", log.string()));
        fs::last_write_time(launcher, fs::file_time_type::clock::now() + std::chrono::minutes{1});
        r = app.mcpp({"build"}, o);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        calls = s::read_file(log);
        expect(s::has_line(calls, "^launcher2 .*build\\.mcpp")) << "a changed launcher did not rebuild the build program:\n" << calls;
    };

    "a driver's answer outside the toolchain's tree is not taken"_test[s::llvm][s::unix_shell] = [] {
        // Design 2026-11-27 §3.1.3 (mcpp#1039): a driver that answers the module-manifest question
        // with a file outside the tree its table names (here: a host-like `libstdc++.modules.json`
        // whose `std.cc` does not compile) is not taken; the next probe finds the tree's own
        // `std.cppm` and `import std` builds. When every answer lies outside, the build is refused
        // naming each answer not taken.
        const auto llvm_root = s::payload_root("xim-x-llvm", s::llvm_version());
        if (!fs::exists(llvm_root / "bin/clang++")) skip(std::format("no llvm payload installed ({})", llvm_root.string()));
        const auto work = s::case_dir();
        const auto host = work / "host";
        auto write = [](const fs::path& file, std::string_view text) {
            fs::create_directories(file.parent_path());
            std::ofstream(file, std::ios::binary) << text;
        };
        write(host / "libstdc++.modules.json",
              R"({"version": 1, "revision": 1, "modules": [{"logical-name": "std", "source-path": "bits/std.cc"}]})");
        write(host / "bits/std.cc", "#error the module source of another library was taken\n");
        write(host / "libc++.a", "");
        const auto driver = work / "driver" / "clang++";
        auto write_driver = [&](bool archiveOutside) {
            s::write_executable(driver, std::format(
                "#!/bin/sh\nfor a in \"$@\"; do case \"$a\" in\n"
                "  -print-library-module-manifest-path) echo '{}'; exit 0;;\n{}"
                "esac; done\nexec '{}/bin/clang++' \"$@\"\n",
                (host / "libstdc++.modules.json").string(),
                archiveOutside ? std::format("  --print-file-name=libc++.a) echo '{}'; exit 0;;\n", (host / "libc++.a").string())
                               : std::string{},
                llvm_root.string()));
        };
        write_driver(false);
        s::project app(work / "app", {{"src/main.cpp", "import std;\nint main() { std::println(\"the tree's std module\"); }\n"}});
        app.write("mcpp.toml", std::format(
            "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[toolchain]\n"
            "default = {{ path = \"{}\", tools = {{ cxx = \"{}\" }} }}\n",
            llvm_root.string(), driver.string()));
        const s::options o{.env = {{"NO_COLOR", "1"}}};
        auto r = app.mcpp({"build"}, o);
        expect(fatal(e2e::succeeded(r))) << "the build took the answer outside the tree: " << s::text(r);
        const auto bins = s::glob(app.at("target"), "*/*/bin/app");
        expect(fatal(!bins.empty())) << "no app";
        expect(e2e::contains(s::run(bins.front()).out, "the tree's std module"));

        // Every probe answers outside the tree: refused, each answer named.
        write_driver(true);
        app.remove("target");
        e2e::expect_diagnostic("provides no std module source");
        r = app.mcpp({"build"}, o);
        const auto out = s::text(r);
        expect(fatal(!e2e::succeeded(r))) << "built with no std module of the tree: " << out;
        expect(e2e::contains(out, "answers not taken")) << out;
        expect(e2e::contains(out, (host / "libstdc++.modules.json").generic_string())) << out;
        expect(e2e::contains(out, (host / "libc++.a").generic_string())) << out;
        expect(s::lacks(out, "another library was taken")) << out;
    };

    "a tree's lld is named by its address"_test[s::llvm][s::unix_shell][s::symlink] = [] {
        // SPEC-020 §9: the linker of a tree named by path is the tree's lld of the link's
        // flavour, handed to the driver by its address. The tree's driver is a link into the
        // payload, so a driver that searched by name beside its resolved self would run the
        // payload's lld; the tree's own `ld.lld` here records each call.
        const auto llvm_root = s::payload_root("xim-x-llvm", s::llvm_version());
        if (!fs::exists(llvm_root / "bin/clang++")) skip(std::format("no llvm payload installed ({})", llvm_root.string()));
        const auto work = s::case_dir();
        const auto T = work / "llvm";
        llvm_tree(T);
        const auto linked = work / "tree-lld.log";
        fs::remove(T / "bin/ld.lld");
        s::write_executable(T / "bin/ld.lld", std::format("#!/bin/sh\necho \"$@\" >> '{}'\nexec '{}/bin/ld.lld' \"$@\"\n",
                                                          linked.string(), llvm_root.string()));
        s::project app(work / "app", {{"src/main.cpp", "int main() { return 0; }\n"}});
        app.write("mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[toolchain]\ndefault = {{ path = \"{}\" }}\n", T.string()));
        const s::options o{.env = {{"NO_COLOR", "1"}}};
        auto r = app.mcpp({"build"}, o);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        std::string ninja;
        for (const auto& n : s::glob(app.at("target"), ".build/*/build.ninja")) ninja += s::read_file(n);
        expect(e2e::contains(ninja, "--ld-path=" + (T / "bin/ld.lld").string())) << "the tree's lld is not named by its address";
        expect(fatal(fs::exists(linked) && !s::read_file(linked).empty())) << "the tree's lld did not run";
        r = app.mcpp({"why", "toolchain"}, o);
        expect(e2e::contains(s::text(r), "linker: lld in the tree (" + (T / "bin/ld.lld").generic_string() + ")")) << s::text(r);
    };

    "a stated linker runs on the msvc abi"_test[s::windows] = [] {
        // SPEC-006 §3.12: the MSVC route of clang reads no `--ld-path`; a stated linker is named
        // in a `-B` directory by its file name, and the driver runs it. Shown by the driver's own
        // account of the link (`-v`), which prints the program it starts in quotes.
        const auto llvm_root = s::payload_root("xim-x-llvm", s::llvm_version());
        if (!fs::exists(llvm_root / "bin/lld-link.exe")) skip(std::format("no llvm payload installed ({})", llvm_root.string()));
        const auto work = s::case_dir();
        fs::create_directories(work / "tools");
        const auto tracer = work / "tools" / "trace-link.exe";
        std::error_code ec;
        fs::create_hard_link(llvm_root / "bin/lld-link.exe", tracer, ec);
        if (ec) fs::copy_file(llvm_root / "bin/lld-link.exe", tracer);
        s::project app(work / "app", {{"src/main.cpp", "int main() { return 0; }\n"}});
        app.write("mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[build]\nldflags = [\"-v\"]\n\n"
                                           "[toolchain]\ndefault = {{ path = '{}', tools = {{ ld = '{}' }} }}\n",
                                           llvm_root.generic_string(), tracer.generic_string()));
        const s::options o{.env = {{"NO_COLOR", "1"}}};
        auto r = app.mcpp({"build", "--verbose"}, o);
        const auto out = s::text(r);
        expect(fatal(e2e::succeeded(r))) << out;
        expect(s::has_line(out, R"(trace-link(\.exe)?")")) << "the driver did not start the stated linker:\n" << out;
        expect(s::lacks(out, "argument unused during compilation: '--ld-path")) << out;
        // A linker the MSVC route takes by its own rules cannot be named by address.
        const auto named_link = work / "named" / "link.exe";
        fs::create_directories(named_link.parent_path());
        fs::copy_file(tracer, named_link, ec);
        app.write("mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n"
                                           "[toolchain]\ndefault = {{ path = '{}', tools = {{ ld = '{}' }} }}\n",
                                           llvm_root.generic_string(), named_link.generic_string()));
        r = app.mcpp({"build"}, o);
        expect(!e2e::succeeded(r)) << "a linker named link was accepted: " << s::text(r);
        expect(e2e::contains(s::text(r), "Give the program another file name")) << s::text(r);
    };

    "a tree's linker, archiver and modules are taken from its statement or a probe"_test[s::llvm][s::unix_shell][s::symlink] = [] {
        // Design 2026-11-27 §3.1.2: a tree without lld links with its driver's default linker; a
        // stated archiver that reads `@file` as a member's name is given the expanded words; `mcpp
        // why toolchain` names each with its source; the layer report says `custom`. A driver that
        // refuses a module unit builds a program of no modules and refuses a module unit at
        // planning with `[compiler-without-modules]`, naming the file. A tree without an archiver
        // takes the host's, reported, and with none on PATH either is refused with
        // `[toolchain-has-no-archiver]`.
        const auto llvm_root = s::payload_root("xim-x-llvm", s::llvm_version());
        if (!fs::exists(llvm_root / "bin/clang++")) skip(std::format("no llvm payload installed ({})", llvm_root.string()));
        const auto work = s::case_dir();
        const auto T = work / "llvm";
        llvm_tree(T);
        for (std::string n : {"ld.lld", "ld64.lld", "lld-link", "lld", "wasm-ld"}) fs::remove(T / "bin" / n);
        const auto log = work / "calls.log";
        const auto archiver = work / "ar-direct";
        s::write_executable(archiver, std::format(
            "#!/bin/sh\nfor a in \"$@\"; do case \"$a\" in @*) echo \"ar-direct: '$a': no such member\" >&2; exit 1;; esac; done\n"
            "echo \"ar-direct $*\" >> '{}'\nexec '{}/bin/llvm-ar' \"$@\"\n", log.string(), llvm_root.string()));
        const auto table = std::format("[toolchain]\ndefault = {{ path = \"{}\", tools = {{ ar = \"{}\" }} }}\n",
                                       T.string(), archiver.string());
        // A library package's own build archives it (a path dependency's objects are linked as they are).
        s::project tally(work / "tally", {
            {"mcpp.toml", "[package]\nname    = \"tally\"\nversion = \"0.1.0\"\n\n[targets.tally]\nkind = \"lib\"\n\n" + table},
            {"src/tally.cppm", "export module tally;\nexport int tally_value() { return 42; }\n"},
        });
        const s::options o{.env = {{"NO_COLOR", "1"}}};
        auto r = tally.mcpp({"build"}, o);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto calls = s::read_file(log);
        expect(s::has_line(calls, R"(^ar-direct \S+ \S+\.a .*\.o)")) << "the archiver was not given the members:\n" << calls;
        s::project app(work / "app", {{"src/main.cpp", "#include <cstdio>\nimport tally;\nint main() { std::printf(\"%d\\n\", tally_value()); }\n"}});
        app.write("mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[dependencies]\n"
                               "tally = { path = \"../tally\" }\n\n" + table);
        r = app.mcpp({"build", "-v"}, o);
        auto out = s::text(r);
        expect(fatal(e2e::succeeded(r))) << out;
        expect(s::has_line(out, R"(compiler +llvm .*\(.*custom\))")) << "the layer report does not say custom:\n" << out;
        const auto bins = s::glob(app.at("target"), "*/*/bin/app");
        expect(fatal(!bins.empty())) << "no app";
        expect(e2e::contains(s::run(bins.front()).out, "42"));
        std::string ninja;
        for (const auto& n : s::glob(app.at("target"), ".build/*/build.ninja")) ninja += s::read_file(n);
        expect(s::lacks(ninja, "-fuse-ld=lld")) << "lld was named for a tree without it";
        r = app.mcpp({"why", "toolchain"}, o);
        out = s::text(r);
        expect(e2e::contains(out, "linker: the driver's default")) << out;
        expect(e2e::contains(out, "takes its arguments directly")) << out;
        expect(e2e::contains(out, "C++ modules: a module unit compiles")) << out;

        // A driver that refuses a module unit. It runs the payload's own driver, which reads its own
        // configuration: the tree holds no `.cfg`, and a driver started from it sees itself there
        // (SPEC-020 §9), so the tree's driver would find no C++ library of its own.
        const auto driver = work / "driver" / "clang++";
        s::write_executable(driver, std::format(
            "#!/bin/sh\nfor a in \"$@\"; do case \"$a\" in c++-module|--precompile) "
            "echo \"error: this driver takes no module unit\" >&2; exit 1;; esac; done\nexec '{}/bin/clang++' \"$@\"\n",
            llvm_root.string()));
        s::project plain(work / "plain", {{"src/main.cpp", "#include <cstdio>\nint main() { std::puts(\"no modules\"); }\n"}});
        plain.write("mcpp.toml", std::format(
            "[package]\nname    = \"plain\"\nversion = \"0.1.0\"\n\n[toolchain]\n"
            "default = {{ path = \"{}\", tools = {{ cxx = \"{}\" }} }}\n", T.string(), driver.string()));
        r = plain.mcpp({"build"}, o);
        expect(fatal(e2e::succeeded(r))) << "a program of no modules did not build: " << s::text(r);
        plain.write("src/extra.cppm", "export module extra;\nexport int extra() { return 1; }\n");
        e2e::expect_diagnostic("\\[compiler-without-modules\\]");
        r = plain.mcpp({"build"}, o);
        out = s::text(r);
        expect(fatal(!e2e::succeeded(r))) << "a module unit was accepted: " << out;
        expect(e2e::contains(out, "src/extra.cppm")) << out;
        expect(e2e::contains(out, "this driver takes no module unit")) << out;

        // A tree without an archiver.
        const auto bare = work / "no-archiver";
        llvm_tree(bare);
        for (std::string n : {"llvm-ar", "ar"}) fs::remove(bare / "bin" / n);
        s::project lone(work / "lone", {{"src/main.cpp", "int main() { return 0; }\n"}});
        lone.write("mcpp.toml", std::format("[package]\nname    = \"lone\"\nversion = \"0.1.0\"\n\n[toolchain]\n"
                                            "default = {{ path = \"{}\" }}\n", bare.string()));
        if (s::on_path("ar") || s::on_path("llvm-ar")) {
            e2e::expect_diagnostic("the archiver for this build is the host's");
            r = lone.mcpp({"build"}, o);
            out = s::text(r);
            expect(fatal(e2e::succeeded(r))) << "a tree without an archiver did not take the host's: " << out;
            expect(e2e::contains(out, "the archiver for this build is the host's")) << out;
            lone.remove("target");
        } else {
            std::println("note: no archiver on PATH, so the host's archiver is not exercised here");
        }
        fs::create_directories(work / "no-tools");
        e2e::expect_diagnostic("\\[toolchain-has-no-archiver\\]");
        r = lone.mcpp({"build"}, {.env = {{"NO_COLOR", "1"}, {"PATH", (work / "no-tools").string()}}});
        out = s::text(r);
        expect(fatal(!e2e::succeeded(r))) << "a tree with no archiver anywhere was accepted: " << out;
        expect(e2e::contains(out, "[toolchain-has-no-archiver]") && e2e::contains(out, "llvm-ar")) << out;
    };

    "a library packed with a tree named by path gets no index entry"_test[s::llvm] = [] {
        // Design 2026-11-27 §3.3.3: the package records the tree it was built with, the pack notes
        // for whom it holds, and `mcpp emit xpkg --package` refuses it with
        // `[package-built-outside-the-ecosystem]`: an index cannot supply its environment.
        const auto llvm_root = s::payload_root("xim-x-llvm", s::llvm_version());
        if (!fs::exists(llvm_root / "bin/clang++")) skip(std::format("no llvm payload installed ({})", llvm_root.string()));
        s::project lib(s::case_dir() / "lib", {
            {"mcpp.toml", std::format("[package]\nname    = \"treelib\"\nversion = \"0.1.0\"\n\n[targets.treelib]\n"
                                      "kind = \"lib\"\n\n[toolchain]\ndefault = {{ path = \"{}\" }}\n", llvm_root.generic_string())},
            {"src/treelib.cppm", "export module treelib;\nexport int treelib_value() { return 7; }\n"},
        });
        e2e::expect_diagnostic("built with the toolchain at");
        auto r = lib.mcpp({"pack", "treelib", "--pkg-format", "tar"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto archives = s::glob(lib.at("target/dist"), "treelib-0.1.0-*.tar.gz");
        expect(fatal(archives.size() == 1)) << s::text(r);
        e2e::expect_diagnostic("\\[package-built-outside-the-ecosystem\\]");
        r = lib.mcpp({"emit", "xpkg", "--package", archives.front().string(), "--url", "https://example.org"});
        expect(!e2e::succeeded(r) && e2e::contains(s::text(r), llvm_root.generic_string())) << s::text(r);
    };

    "876 toolchain phase"_test[s::llvm][s::unix_shell][s::symlink] = [] {
        // `[toolchain] default = { configure = "build.mcpp" }` (mcpp#755): the build program's
        // toolchain phase states the toolchain (a path, reported with its origin; a managed spec,
        // not announced as custom), must state one, and states nothing else.
        const auto llvm = s::llvm_version();
        const auto llvm_root = s::payload_root("xim-x-llvm", llvm);
        if (!fs::exists(llvm_root / "bin/clang++")) skip(std::format("no llvm payload installed ({})", llvm_root.string()));
        const auto work = s::case_dir();
        const auto T = work / "llvm";
        llvm_tree(T);
        const s::options o{.env = {{"NO_COLOR", "1"}}};
        s::project app(work / "app", {{"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[toolchain]\ndefault   = {{ configure = \"build.mcpp\" }}\nbootstrap = \"llvm@{}\"\n", llvm)},
                                      {"src/main.cpp", "int main() { return 0; }\n"}});
        auto write_program = [&](std::string_view statement) {
            app.write("build.mcpp", std::format(R"(import std;
import mcpp;
int main() {{
    if (std::string_view(mcpp::phase()) == "toolchain") {{
        {}
        return 0;
    }}
    mcpp::warning((std::string("build phase, compiler ") + mcpp::compiler()).c_str());
    return 0;
}}
)", statement));
        };
        write_program(std::format("mcpp::toolchain(\"path\", \"{}\"); mcpp::toolchain(\"origin\", \"build.mcpp:6\");", T.string()));
        app.remove("target");
        auto r = app.mcpp({"build"}, o);
        auto out = s::text(r);
        expect(fatal(e2e::succeeded(r))) << "FAIL: the build failed: " << out;
        expect(fatal(s::has_line(out, std::format(R"(Using toolchain clang .* ← {}  \[program · build\.mcpp:6\])", literal(T.string()))))) << "FAIL: no Using line naming the build program: " << out;
        expect(fatal(e2e::contains(out, "Bootstrap llvm@" + llvm))) << "FAIL: no Bootstrap line: " << out;
        expect(fatal(e2e::contains(out, "build phase, compiler clang"))) << "FAIL: the build phase did not run: " << out;
        expect(fatal(s::has_line(out, "Finished .* · program: toolchain"))) << "FAIL: Finished does not summarise the source: " << out;
        expect(fatal(s::count_lines(out, "Resolving toolchain") <= 1u)) << "FAIL: the first pass narrated: " << out;
        write_program(std::format("mcpp::toolchain(\"spec\", \"llvm@{}\");", llvm));
        app.remove("target");
        r = app.mcpp({"build"}, o);
        out = s::text(r);
        expect(fatal(e2e::succeeded(r))) << "FAIL: a managed spec from the phase failed: " << out;
        expect(fatal(s::lacks(out, "Using toolchain"))) << "FAIL: a managed spec was announced as a custom source";
        write_program("");
        app.remove("target");
        out = s::text(app.mcpp({"build"}, o));
        expect(fatal(e2e::contains(out, "stated no"))) << "FAIL: a phase without a statement was accepted: " << out;
        write_program(std::format("mcpp::cxxflag(\"-DX\"); mcpp::toolchain(\"path\", \"{}\");", T.string()));
        app.remove("target");
        out = s::text(app.mcpp({"build"}, o));
        expect(fatal(e2e::contains(out, "stated `mcpp:cxxflag=` in its toolchain phase"))) << "FAIL: a flag in the toolchain phase was accepted: " << out;
    };

    "1004 an external toolchain finds mcpps ninja"_test[s::gcc] = [] {
        // A toolchain named by a path outside every provider finds the ninja of mcpp's home, with
        // no ninja on PATH; `self env` names it absolutely.
        const auto home = s::case_home(s::home::inherited);
        const auto work = s::case_dir();
        const auto gxxs = s::glob(home / "registry/data/xpkgs", "xim-x-gcc/*/bin/g++");
        if (gxxs.empty()) skip("no gcc payload to reach from outside the store");
        if (s::glob(home / "registry/data/xpkgs", "xim-x-ninja/*/ninja").empty()) skip("mcpp's home holds no ninja");
        fs::create_directory_symlink(gxxs.front().parent_path().parent_path(), work / "external-gcc");
        // A PATH of the shell's tools and the payload's binutils, and no ninja.
        const auto bin = work / "bin";
        fs::create_directories(bin);
        for (std::string t : {"sh", "bash", "env", "cat", "sed", "grep", "mkdir", "rm", "ls", "cp", "mv", "ln", "dirname", "basename", "uname", "tr", "head", "tail", "awk"})
            if (auto p = s::on_path(t)) {
                std::error_code ec;
                fs::remove(bin / t, ec);
                fs::create_symlink(*p, bin / t);
            }
        const auto binutils = s::glob(home / "registry/data/xpkgs", "xim-x-binutils/*/bin");
        for (std::string t : {"as", "ld", "ar", "ranlib", "nm", "objcopy", "strip"})
            if (!binutils.empty() && fs::exists(binutils.front() / t)) {
                std::error_code ec;
                fs::remove(bin / t, ec);
                fs::create_symlink(binutils.front() / t, bin / t);
            }
        expect(fatal(!fs::exists(bin / "ninja"))) << "FAIL: the restricted PATH holds a ninja";
        s::project app(work / "app", {{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n"},
                                      {"src/main.cpp", "import std;\nint main() { std::println(\"built\"); }\n"}});
        const s::options o{.where = s::home::inherited,
                           .env = {{"PATH", bin.string()}, {"MCPP_TOOLCHAIN", "path:" + (work / "external-gcc").string()}}};
        auto r = app.mcpp({"build"}, o);
        expect(fatal(e2e::succeeded(r))) << "FAIL: the build with an external toolchain and no ninja on PATH failed: " << s::text(r);
        expect(fatal(s::lacks(s::text(r), "cannot start 'ninja'"))) << "FAIL: the bare name reached PATH";
        const auto env = s::text(app.mcpp({"self", "env"}, o));
        const auto ninja_lines = s::lines_with(env, "MCPP_NINJA");
        if (!ninja_lines.empty())
            expect(fatal(std::ranges::any_of(ninja_lines, [](const std::string& l) { return l.contains("/ninja"); }))) << "FAIL: MCPP_NINJA is not an absolute ninja: " << env;
    };

    "1200 a toolchain named by path builds the build programs under the target it builds for"_test[s::musl][s::elf][s::symlink] = [] {
        // mcpp#1120: `--target <the triple the toolchain builds for>` names a target of this machine,
        // and the build programs are compiled with the toolchain named by path, as without --target.
        // Every --target refused it as "invalid for the build.mcpp host resolve". The musl gcc, as a
        // tree whose drivers carry no prefix, builds for a triple that is not the host's default, so
        // the target is not read away as the host's own (e2e 295).
        const auto root = s::payload_root("xim-x-musl-gcc", s::musl_gcc_version());
        const auto drivers = s::glob(root / "bin", "*-linux-musl-g++");
        if (drivers.empty()) skip(std::format("no musl gcc driver in {}", (root / "bin").string()));
        auto own = s::text(s::run(drivers.front(), {"-dumpmachine"}));
        while (!own.empty() && (own.back() == '\n' || own.back() == '\r')) own.pop_back();
        expect(fatal(!own.empty())) << "the musl gcc names no triple";
        const auto work = s::case_dir();
        const auto tree = work / "musl-gcc";
        fs::create_directories(tree / "bin");
        for (const auto& f : fs::directory_iterator(root / "bin"))
            if (const auto n = f.path().filename().string(); n.starts_with(own + "-"))
                fs::create_symlink(f.path(), tree / "bin" / n.substr(own.size() + 1));
        s::project p(work / "app",
                     {{"mcpp.toml", "[package]\nname = \"owntarget\"\nversion = \"0.1.0\"\n"},
                      {"build.mcpp", "import std;\nimport mcpp;\nint main() { mcpp::define(\"OWN_TARGET_PROGRAM_RAN\"); }\n"},
                      {"src/main.cpp", "#ifndef OWN_TARGET_PROGRAM_RAN\n#error the build program did not run\n#endif\nint main() { return 0; }\n"}});
        auto r = p.mcpp({"build", "--toolchain", "path:" + tree.string(), "--target", own});
        expect(fatal(e2e::succeeded(r))) << "the build under the toolchain's own target failed\n" << s::text(r);
        expect(fatal(s::lacks(s::text(r), "invalid for the build.mcpp host resolve"))) << s::text(r);
    };

    "1139 a toolchain for this system is refused for a target of another"_test[s::gcc][s::elf] = [] {
        // A gcc named by path builds for the system it targets: asked for x86_64-windows-gnu it is
        // refused, naming both systems, and nothing is substituted.
        s::project p({{"mcpp.toml", "[package]\nname = \"osprobe\"\nversion = \"0.1.0\"\n"}, {"src/main.cpp", "int main() { return 0; }\n"}});
        const auto gcc = "path:" + s::payload_root("xim-x-gcc", s::gcc_version()).string();
        auto r = p.mcpp({"build", "--toolchain", gcc, "--target", "x86_64-windows-gnu"});
        expect(fatal(r.started && r.status != 0)) << "a Linux gcc built for Windows\n" << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(target 'x86_64-windows-gnu' resolved to a toolchain for '[a-z0-9_]+-[a-z]+-linux-gnu')")))
            << "the refusal does not name both systems\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "will not substitute the host's"))) << s::text(r);
    };
}};

}  // namespace
