// Platform packages: a class of targets a platform states, its version group and its series,
// the default platform release, a target a platform defines, the platform skeleton, and a row a
// platform defines taking nothing of the payload's host (formerly tests/e2e/952, 1020, 1021,
// 1025, 1040, 1049, 1057), a bare-metal row a platform defines compiled for its clang triple
// (1157), the package index naming a row's platform (1106), the starter beside an image (1235), and a platform's
// plugin resolving apart from the project's build program and a series skipping a release the
// build cannot use (972), a seal step that takes a program of the toolchain by its role (1226)
// and the phases a platform's program runs in (1227), a row with Linux's ABI whose programs run on another system (1237).
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

bool failed(const e2e::outcome& r) { return r.started && r.status != 0; }

const s::options inherited{.where = s::home::inherited};

#if defined(__x86_64__) || defined(_M_X64)
constexpr std::string_view host_arch = "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
constexpr std::string_view host_arch = "aarch64";
#else
constexpr std::string_view host_arch = "unknown";
#endif

// `text` with its first `from` replaced by `to` (a script's `sed -i 's/.../.../'`).
std::string replaced(std::string text, std::string_view from, std::string_view to) {
    const auto at = text.find(from);
    expect(fatal(at != std::string::npos)) << "the fixture has no '" << from << "'";
    return text.replace(at, from.size(), to);
}

// `grep -A<n> <needle> | grep -q <want>`: a line holding `needle`, or one of the `n` after it,
// holds `want`.
bool within_after(std::string_view text, std::string_view needle, std::size_t n, std::string_view want) {
    std::vector<std::string> lines;
    std::istringstream in{std::string(text)};
    for (std::string l; std::getline(in, l);) lines.push_back(l);
    for (std::size_t i = 0; i < lines.size(); ++i)
        if (lines[i].contains(needle))
            for (std::size_t j = i; j < lines.size() && j <= i + n; ++j)
                if (lines[j].contains(want)) return true;
    return false;
}

// The last `n` bytes of a file (`tail -c <n>`).
std::string tail_bytes(const fs::path& f, std::size_t n) {
    const auto b = s::read_file(f);
    return b.size() <= n ? b : b.substr(b.size() - n);
}

E2E platforms{"platforms", s::home_fixture, [] {
    "952 a platform package states a class of targets"_test[s::unix_shell][s::python3] = [] {
        // A local platform for this machine's triples: A its flag, program name, seal step and
        // runner reach the program; B the report names it and its source; C an override under
        // `cfg(platform = "demo")` takes the field's place, and the JSON says where each field
        // came from; D `--platform none` builds without it; E a package without [platform] is
        // refused naming it; F a flag with `$`, quotes and a space arrives as written; G a
        // program linked again is sealed again, once.
        const auto tmp = s::case_dir();
        s::project(tmp / "plat", {{"mcpp.toml", R"([package]
name    = "demo-platform"
version = "0.1.0"

[platform]
targets = ["x86_64-linux-gnu", "aarch64-linux-gnu", "aarch64-macos", "x86_64-macos"]
runner  = ["env", "DEMO_PLATFORM_RUNNER=yes", "{}"]

[platform.build]
cxxflags = ["-DDEMO_PLATFORM=1", "-DDEMO_TAG=\"a$b c\""]

[platform.link]
exe  = "{name}.demo"
seal = [["sh", "-c", "printf DEMO-SEALED >> \"$0\"", "{}"]]
)"}});
        s::project app(tmp / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[target.'cfg(any(linux, macos))']\nplatform = { path = \"../plat\" }\n"},
                                     {"src/main.cpp", R"(#include <cstdio>
#include <cstdlib>
int main() {
#ifdef DEMO_PLATFORM
    const char* flag = "flag";
#else
    const char* flag = "no-flag";
#endif
#ifdef DEMO_TAG
    const char* tag = DEMO_TAG;
#else
    const char* tag = "none";
#endif
    const char* runner = std::getenv("DEMO_PLATFORM_RUNNER");
    std::printf("demo: %s, runner %s, tag [%s]\n", flag, runner ? runner : "none", tag);
    return 0;
}
)"}});
        // A
        auto build = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(build))) << "A: build: " << s::text(build);
        auto progs = s::glob(app.at("target"), "*/*/bin/app.demo");
        expect(fatal(!progs.empty())) << "A: no program named by the platform's pattern (app.demo): " << s::text(build);
        expect(fatal(tail_bytes(progs.front(), 11) == "DEMO-SEALED")) << "A: the seal step did not run before publishing: " << s::text(build);
        const auto run = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(run))) << "A: run: " << s::text(run);
        expect(fatal(e2e::contains(s::text(run), "demo: flag, runner yes"))) << "A: the flag or the runner did not reach the program: " << s::text(run);
        // B
        expect(fatal(s::has_line(s::text(build), R"(Platform +demo-platform 0\.1\.0 \(mcpp\.toml)"))) << "B: the report does not name the platform and its source: " << s::text(build);
        // C
        app.write("mcpp.toml", app.read("mcpp.toml") + "\n[target.'cfg(platform = \"demo\")'.link]\nexe = \"{name}.over\"\n");
        auto r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "C: build with the override: " << s::text(r);
        expect(fatal(!s::glob(app.at("target"), "*/*/bin/app.over").empty())) << "C: the override did not take the field's place: " << s::text(r);
        const auto host = std::format("{}-{}", host_arch, s::on_macos() ? "macos" : "linux-gnu");
        r = app.mcpp({"self", "env", "--target", host, "--format", "json"});
        expect(fatal(e2e::succeeded(r))) << "C: self env: " << s::text(r);
        const auto p = s::json(r.out)["data"]["platform"];
        expect(fatal(p.is_object() && p["name"].get<std::string>().ends_with("demo-platform"))) << "C: " << p.dump();
        expect(fatal(p["fields"]["link.exe"]["source"].get<std::string>().starts_with("mcpp.toml"))) << "C: " << p["fields"]["link.exe"].dump();
        expect(fatal(p["fields"]["runner"]["source"] == "platform")) << "C: " << p["fields"]["runner"].dump();
        // D
        r = app.mcpp({"run", "--platform", "none"});
        expect(fatal(e2e::succeeded(r))) << "D: run --platform none: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "demo: no-flag, runner none"))) << "D: --platform none kept a field of the platform: " << s::text(r);
        expect(fatal(!s::glob(app.at("target"), "*/*/bin/app").empty())) << "D: the program is not under its default name: " << s::text(r);
        // E
        s::project(tmp / "notplat", {{"mcpp.toml", "[package]\nname = \"notplat\"\nversion = \"0.1.0\"\n"}});
        r = app.mcpp({"build", "--platform", "path:" + (tmp / "notplat").string()});
        expect(fatal(!e2e::succeeded(r))) << "E: a package without [platform] was accepted as a platform: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "has no [platform] section"))) << "E: the refusal does not say why: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "notplat"))) << "E: the refusal does not name the package: " << s::text(r);
        // F
        expect(fatal(e2e::contains(s::text(run), "tag [a$b c]"))) << "F: the flag with $ did not reach the compile as written: " << s::text(run);
        // G
        r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "G: build: " << s::text(r);
        progs = s::glob(app.at("target"), "*/*/bin/app.over");
        expect(fatal(!progs.empty())) << "G: no program: " << s::text(r);
        const auto prog = progs.front();
        for (const auto& objects : s::glob(app.at("target"), ".build/*/obj")) fs::remove_all(objects);
        r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "G: build after the objects were removed: " << s::text(r);
        expect(fatal(tail_bytes(prog, 11) == "DEMO-SEALED")) << "G: the program was not sealed again: " << s::text(r);
        expect(fatal(tail_bytes(prog, 22) != "DEMO-SEALEDDEMO-SEALED")) << "G: the program was sealed twice: " << s::text(r);
        r = app.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << "G: run: " << s::text(r);
    };

    "1020 a platform version group chooses the version"_test[s::unix_shell][s::gcc][s::fresh_sandbox] = [] {
        // `[platform.versions]` takes part in resolution: A a range admitting the group's
        // version resolves to it though the index holds a newer one; B a request it does not
        // satisfy is refused before anything is built, naming the request, its requester and
        // the group; C a path dependency is not bound by the group.
        const auto tmp = s::case_dir();
        s::project(tmp / "plat", {{"mcpp.toml", "[package]\nname    = \"group-platform\"\nversion = \"0.1.0\"\n\n[platform]\ntargets = [\"x86_64-linux-gnu\", \"aarch64-linux-gnu\", \"aarch64-macos\", \"x86_64-macos\"]\n\n[platform.versions]\nfam = \"1.1.0\"\n"}});
        s::project proj(tmp / "proj", {{"local-index/pkgs/a/acme.fam.lua", R"(package = {
    spec = "1", namespace = "acme", name = "acme.fam",
    description = "version-group fixture", licenses = {"MIT"}, type = "package",
    xpm = {
        linux  = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.1.0"] = { url = "u", sha256 = "0" }, ["1.0.0"] = { url = "u", sha256 = "0" } },
        macosx = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.1.0"] = { url = "u", sha256 = "0" }, ["1.0.0"] = { url = "u", sha256 = "0" } },
    },
    mcpp = { language = "c++23", import_std = false, sources = { "src/fam.cppm" },
             targets = { ["fam"] = { kind = "lib" } }, deps = {} },
}
)"},
                                       // Only the group's version has a payload: resolving another one fails to install.
                                       {".mcpp/.xlings/data/xpkgs/acme.fam/1.1.0/src/fam.cppm", "export module fam;\nexport int fam_value() { return 110; }\n"},
                                       {"src/main.cpp", "import fam;\nint main() { return fam_value() == 110 ? 0 : 1; }\n"}});
        const auto use = [&](std::string_view request) {
            proj.write("mcpp.toml", std::format("[package]\nname    = \"proj\"\nversion = \"0.1.0\"\n\n[indices]\nacme = {{ path = \"local-index\" }}\n\n[target.'cfg(any(linux, macos))']\nplatform = {{ path = \"../plat\" }}\n\n[dependencies.acme]\nfam = {}\n\n[targets.proj]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", request));
        };
        // A
        use(R"("^1.0.0")");
        auto r = proj.mcpp({"build"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "A: the group's version was not taken: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "fam =1.1.0 → v1.1.0"))) << "A: the request did not resolve to the group's version: " << s::text(r);
        r = proj.mcpp({"run"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "A: the program: " << s::text(r);
        // B
        use(R"("^1.2.0")");
        fs::remove_all(proj.at("target"));
        r = proj.mcpp({"build"}, inherited);
        expect(fatal(!e2e::succeeded(r))) << "B: a request outside the group was built: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "fam is requested as '^1.2.0' by proj"))) << "B: the refusal does not name the request: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "is a version group") && e2e::contains(s::text(r), "names fam 1.1.0"))) << "B: the refusal does not name the group: " << s::text(r);
        expect(fatal(!fs::is_directory(proj.at("target")) || s::find_files(proj.at("target"), R"(.*\.o)").empty())) << "B: something was compiled before the refusal: " << s::text(r);
        // C
        s::project(tmp / "fam-dev", {{"mcpp.toml", "[package]\nnamespace = \"acme\"\nname = \"fam\"\nversion = \"1.2.0\"\n[targets.fam]\nkind = \"lib\"\n[build]\nsources = [\"src/fam.cppm\"]\n"},
                                     {"src/fam.cppm", "export module fam;\nexport int fam_value() { return 110; }\n"}});
        use(R"({ path = "../fam-dev" })");
        fs::remove_all(proj.at("target"));
        r = proj.mcpp({"build"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "C: a development tree was bound by the group: " << s::text(r);
    };

    "a tool of a version group's member is built with the group"_test[s::unix_shell][s::gcc][s::fresh_sandbox] = [] {
        // SPEC-013 §7.5. A package the group names is released with the group's other members,
        // its tools among them, so a tool of a member is built at the group's versions, though
        // the index holds a newer release its ranges admit (measured: openkal 0.26.3 entered
        // okld of an earlier group and its build failed). A a member's tool takes the group's
        // version of the library it uses; B a tool of a package the group does not name takes
        // the newest its range admits, as before; C a member's tool whose own manifest overrides
        // the library is built with the version its author chose, and the project, which chose
        // nothing, is told nothing of it.
        const auto tmp = s::case_dir();
        s::project(tmp / "plat", {{"mcpp.toml", "[package]\nname    = \"group-platform\"\nversion = \"0.1.0\"\n\n[platform]\ntargets = [\"x86_64-linux-gnu\", \"aarch64-linux-gnu\", \"aarch64-macos\", \"x86_64-macos\"]\n\n[platform.versions]\nfam = \"1.1.0\"\nfamtool = \"0.1.0\"\n"}});
        const std::string index = R"(package = {
    spec = "1", namespace = "acme", name = "acme.fam",
    description = "version-group fixture", licenses = {"MIT"}, type = "package",
    xpm = {
        linux  = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.1.0"] = { url = "u", sha256 = "0" } },
        macosx = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.1.0"] = { url = "u", sha256 = "0" } },
    },
    mcpp = { language = "c++23", import_std = false, sources = { "src/fam.cppm" },
             targets = { ["fam"] = { kind = "lib" } }, deps = {} },
}
)";
        s::project(tmp / "local-index", {{"pkgs/a/acme.fam.lua", index}});
        // The tool answers 0 over the group's version and 2 over the newer one.
        const auto tool = [&](std::string_view name) {
            s::project(tmp / name, {{"mcpp.toml", std::format("[package]\nname    = \"{0}\"\nversion = \"0.1.0\"\n\n[indices]\nacme = {{ path = \"../local-index\" }}\n\n[dependencies.acme]\nfam = \"^1.0.0\"\n\n[targets.{0}]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", name)},
                                    {"src/main.cpp", "import fam;\nint main() { return fam_value() == 110 ? 0 : 2; }\n"},
                                    {".mcpp/.xlings/data/xpkgs/acme.fam/1.1.0/src/fam.cppm", "export module fam;\nexport int fam_value() { return 110; }\n"},
                                    {".mcpp/.xlings/data/xpkgs/acme.fam/1.2.0/src/fam.cppm", "export module fam;\nexport int fam_value() { return 120; }\n"}});
        };
        tool("famtool");
        tool("othertool");
        // The tool is run by a library's build program, which runs once the graph, and the
        // platform with it, is walked (the root's runs before).
        s::project proj(tmp / "proj", {{"src/main.cpp", "int main() { return 0; }\n"},
                                       {"mcpp.toml", "[package]\nname    = \"proj\"\nversion = \"0.1.0\"\n\n[target.'cfg(any(linux, macos))']\nplatform = { path = \"../plat\" }\n\n[dependencies]\nuser = { path = \"../user\" }\n\n[targets.proj]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}});
        s::project user(tmp / "user", {{"src/user.cppm", "export module user;\nexport int user_value() { return 1; }\n"}});
        const auto use = [&](std::string_view name) {
            user.write("mcpp.toml", std::format("[package]\nname    = \"user\"\nversion = \"0.1.0\"\n\n[build]\nsources = [\"src/user.cppm\"]\n\n[targets.user]\nkind = \"lib\"\n\n[dependencies]\n{0} = {{ path = \"../{0}\", tools = [\"{0}\"] }}\n", name));
            user.write("build.mcpp", std::format("import std;\nimport mcpp;\nint main() {{\n    const char* tool = mcpp::dep_bin(\"{0}\", \"{0}\");\n    if (!tool || !*tool) return 1;\n    const int rc = std::system(tool);\n    mcpp::warning(std::format(\"TOOL-ANSWERED={{}}\", rc == 0 ? 0 : 2).c_str());\n}}\n", name));
            fs::remove(proj.at("mcpp.lock"));
            fs::remove_all(proj.at("target"));
            return proj.mcpp({"build"}, inherited);
        };
        // A
        auto r = use("famtool");
        expect(fatal(e2e::succeeded(r))) << "A: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "TOOL-ANSWERED=0"))) << "A: the member's tool was not built at the group's version: " << s::text(r);
        // B
        r = use("othertool");
        expect(fatal(e2e::succeeded(r))) << "B: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "TOOL-ANSWERED=2"))) << "B: a tool the group does not name was bound by it: " << s::text(r);
        // C
        s::project(tmp / "famtool", {{"mcpp.toml", "[package]\nname    = \"famtool\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { path = \"../local-index\" }\n\n[dependencies.acme]\nfam = { version = \"=1.2.0\", override = true }\n\n[targets.famtool]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}});
        r = use("famtool");
        expect(fatal(e2e::succeeded(r))) << "C: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "TOOL-ANSWERED=2"))) << "C: the tool was not built with the version its package chose: " << s::text(r);
        expect(fatal(!e2e::contains(s::text(r), "overrides the version"))) << "C: the project is told of a choice it did not make: " << s::text(r);
    };

    "1188 a root's override of a group member is the project's choice"_test[s::unix_shell][s::gcc][s::fresh_sandbox] = [] {
        // mcpp#1045, SPEC-013 §7.5. A root's `override = true` of a package the version group
        // lists answers every request of it, a dependency's too, and the check after the walk
        // takes the version it chose; the group's version is named once, in a warning. A the
        // root's [dependencies]; B a member the build selects, which is the root of its build;
        // C two selected members that override the package differently are refused naming both.
        const auto tmp = s::case_dir();
        s::project(tmp / "plat", {{"mcpp.toml", "[package]\nname    = \"group-platform\"\nversion = \"0.1.0\"\n\n[platform]\ntargets = [\"x86_64-linux-gnu\", \"aarch64-linux-gnu\", \"aarch64-macos\", \"x86_64-macos\"]\n\n[platform.versions]\nfam = \"1.1.0\"\n"}});
        const std::string index = R"(package = {
    spec = "1", namespace = "acme", name = "acme.fam",
    description = "version-group fixture", licenses = {"MIT"}, type = "package",
    xpm = {
        linux  = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.1.0"] = { url = "u", sha256 = "0" } },
        macosx = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.1.0"] = { url = "u", sha256 = "0" } },
    },
    mcpp = { language = "c++23", import_std = false, sources = { "src/fam.cppm" },
             targets = { ["fam"] = { kind = "lib" } }, deps = {} },
}
)";
        s::project(tmp / "local-index", {{"pkgs/a/acme.fam.lua", index}});
        // A library that asks for any 1.x of the family, which the group alone would answer 1.1.0.
        s::project(tmp / "mid", {{"mcpp.toml", "[package]\nname = \"mid\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { path = \"../local-index\" }\n\n[build]\nsources = [\"src/mid.cppm\"]\n\n[targets.mid]\nkind = \"lib\"\n\n[dependencies]\nacme.fam = \"^1.0.0\"\n"},
                                 {"src/mid.cppm", "export module mid;\nimport fam;\nexport int mid_value() { return fam_value(); }\n"}});
        const auto payloads = [&](const fs::path& home) {
            s::project(home, {{".mcpp/.xlings/data/xpkgs/acme.fam/1.1.0/src/fam.cppm", "export module fam;\nexport int fam_value() { return 110; }\n"},
                              {".mcpp/.xlings/data/xpkgs/acme.fam/1.2.0/src/fam.cppm", "export module fam;\nexport int fam_value() { return 120; }\n"}});
        };
        const std::string program = "import mid;\nint main() { return mid_value() == 120 ? 0 : 1; }\n";
        const auto group_warning = "fam =1.2.0 overrides the version group-platform";
        // A
        s::project proj(tmp / "proj", {{"src/main.cpp", program},
                                       {"mcpp.toml", "[package]\nname    = \"proj\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { path = \"../local-index\" }\n\n[target.'cfg(any(linux, macos))']\nplatform = { path = \"../plat\" }\n\n[dependencies]\nmid = { path = \"../mid\" }\nacme.fam = { version = \"=1.2.0\", override = true }\n\n[targets.proj]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}});
        payloads(proj.dir());
        auto r = proj.mcpp({"build"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "A: the root's override was refused: " << s::text(r);
        expect(fatal(s::count_matching(s::text(r), group_warning) == 1)) << "A: the group's version is not said once: " << s::text(r);
        r = proj.mcpp({"run"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "A: the program did not take the version the override chose: " << s::text(r);
        // B
        const auto member = [&](std::string_view name, std::string_view version) {
            return std::format("[package]\nname    = \"{0}\"\nversion = \"0.1.0\"\n\n[dependencies]\nmid = {{ path = \"../../mid\" }}\nacme.fam = {{ version = \"={1}\", override = true }}\n\n[targets.{0}]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", name, version);
        };
        s::project ws(tmp / "ws", {{"mcpp.toml", "[workspace]\nmembers = [\"app\", \"other\"]\n\n[workspace.indices]\nacme = { path = \"../local-index\" }\n\n[workspace.target.'cfg(any(linux, macos))']\nplatform = { path = \"../plat\" }\n"},
                                   {"app/mcpp.toml", member("app", "1.2.0")}, {"app/src/main.cpp", program},
                                   {"other/mcpp.toml", member("other", "1.1.0")}, {"other/src/main.cpp", "int main() { return 0; }\n"}});
        payloads(ws.dir());
        r = ws.mcpp({"build", "-p", "app"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "B: a selected member's override did not answer the dependency's request: " << s::text(r);
        expect(fatal(s::count_matching(s::text(r), group_warning) == 1)) << "B: the group's version is not said once: " << s::text(r);
        // C
        r = ws.mcpp({"build", "--workspace"}, inherited);
        expect(fatal(!e2e::succeeded(r))) << "C: two overrides of one package were both taken: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "acme.fam is overridden as") && e2e::contains(s::text(r), "[dependencies] of app")
                     && e2e::contains(s::text(r), "[dependencies] of other"))) << "C: the refusal does not name both declarations: " << s::text(r);
    };

    "956 the version group binds one version for every request of a package"_test[s::unix_shell][s::gcc][s::fresh_sandbox] = [] {
        // mcpp#956, SPEC-013 §7.5. The group's version is a constraint of the request it binds.
        // A build program's request of the same package, which the group does not bind, takes
        // the version the target holds where it admits it (design 2026-11-19 §21 A1), in
        // whichever order the two are declared. A the target's request first; B the build
        // program's first (nothing is merged or replaced, and the lock has one version); C a
        // package only a build program uses is not bound; D the program asks twice, from two
        // of its libraries, and keeps the target's version (each request alone admits the
        // index's newest, which a merge of the program's own ranges took); E the build programs
        // are built under the platform too (`[host]`), whose group then stands over the version
        // the project's graph took for them: the two were refused as a package's own request.
        const auto tmp = s::case_dir();
        s::project(tmp / "plat", {{"mcpp.toml", "[package]\nname    = \"group-platform\"\nversion = \"0.1.0\"\n\n[platform]\ntargets = [\"x86_64-linux-gnu\", \"aarch64-linux-gnu\", \"aarch64-macos\", \"x86_64-macos\"]\n\n[platform.versions]\nfam = \"1.1.0\"\n"}});
        const auto library = [&](std::string_view name, std::string_view dependencies) {
            s::project(tmp / name, {{"mcpp.toml", std::format("[package]\nname = \"{0}\"\nversion = \"0.1.0\"\n\n[build]\nsources = [\"src/{0}.cppm\"]\n\n[targets.{0}]\nkind = \"lib\"\n\n{1}", name, dependencies)},
                                    {std::format("src/{}.cppm", name), std::format("export module {};\nexport int {}_value() {{ return 1; }}\n", name, name)}});
        };
        const std::string fam = "[indices]\nacme = { path = \"../proj/local-index\" }\n\n[dependencies.acme]\nfam = \"^1.0.0\"\n";
        library("tool", fam);       // a build program's library
        library("tool2", fam);      // and another, asking the same
        library("inner", fam);      // reached by the target two edges down
        library("mid", "[dependencies]\ninner = { path = \"../inner\" }\n");
        const std::string_view unit = "export module fam;\nexport int fam_value() { return 0; }\n";
        s::project proj(tmp / "proj", {{"local-index/pkgs/a/acme.fam.lua", R"(package = {
    spec = "1", namespace = "acme", name = "acme.fam",
    description = "version-group fixture", licenses = {"MIT"}, type = "package",
    xpm = {
        linux  = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.1.0"] = { url = "u", sha256 = "0" }, ["1.0.0"] = { url = "u", sha256 = "0" } },
        macosx = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.1.0"] = { url = "u", sha256 = "0" }, ["1.0.0"] = { url = "u", sha256 = "0" } },
    },
    mcpp = { language = "c++23", import_std = false, sources = { "src/fam.cppm" },
             targets = { ["fam"] = { kind = "lib" } }, deps = {} },
}
)"},
                                       {".mcpp/.xlings/data/xpkgs/acme.fam/1.1.0/src/fam.cppm", std::string(unit)},
                                       {".mcpp/.xlings/data/xpkgs/acme.fam/1.2.0/src/fam.cppm", std::string(unit)},
                                       {"build.mcpp", "import std;\nimport mcpp;\nint main() { return 0; }\n"},
                                       {"src/main.cpp", "int main() { return 0; }\n"}});
        const auto use = [&](std::string_view dependencies, std::string_view tools = "tool = { path = \"../tool\" }\n", std::string_view host = "") {
            proj.write("mcpp.toml", std::format("[package]\nname    = \"proj\"\nversion = \"0.1.0\"\n\n{}[indices]\nacme = {{ path = \"local-index\" }}\n\n[target.'cfg(any(linux, macos))']\nplatform = {{ path = \"../plat\" }}\n\n{}\n[build-dependencies]\n{}\n[targets.proj]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", host, dependencies, tools));
            fs::remove(proj.at("mcpp.lock"));
            return proj.mcpp({"build", "--configure-only"}, inherited);
        };
        // A: the target's request is walked first, the build program's finds the group's version kept.
        auto r = use("[dependencies.acme]\nfam = \"^1.0.0\"\n");
        expect(fatal(e2e::succeeded(r))) << "A: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "fam =1.1.0 → v1.1.0"))) << "A: the group's version was not taken: " << s::text(r);
        expect(fatal(e2e::contains(proj.read("mcpp.lock"), "version = \"1.1.0\""))) << "A: the lock does not record the group's version: " << proj.read("mcpp.lock");
        // B: the build program's request is declared first, two edges before the target's; it
        // still takes the version the target holds.
        r = use("[dependencies]\nmid = { path = \"../mid\" }\n");
        expect(fatal(e2e::succeeded(r))) << "B: a version the resolver chose was refused: " << s::text(r);
        expect(fatal(s::no_line(s::text(r), R"(Merged acme\.fam)"))) << "B: the build program's request took another version first: " << s::text(r);
        expect(fatal(!e2e::contains(proj.read("mcpp.lock"), "version = \"1.2.0\""))) << "B: the lock records a second version: " << proj.read("mcpp.lock");
        // C: only the build program uses the package, and the group does not bind it.
        r = use("");
        expect(fatal(e2e::succeeded(r))) << "C: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "fam ^1.0.0 → v1.2.0"))) << "C: a package of a build program alone was bound by the group: " << s::text(r);
        // D: two libraries of the program ask; the second keeps the version the first took.
        r = use("[dependencies.acme]\nfam = \"^1.0.0\"\n", "tool = { path = \"../tool\" }\ntool2 = { path = \"../tool2\" }\n");
        expect(fatal(e2e::succeeded(r))) << "D: " << s::text(r);
        expect(fatal(!e2e::contains(proj.read("mcpp.lock"), "version = \"1.2.0\""))) << "D: the program's second request moved it off the target's version: " << proj.read("mcpp.lock");
        expect(fatal(s::no_line(proj.read("mcpp.lock"), R"(fam\+b[0-9a-f]{12})"))) << "D: the lock records a second version for the program: " << proj.read("mcpp.lock");
        // E: as C, with the build programs under the platform.
        s::project(tmp / "under", {{"mcpp.toml", "[package]\nname    = \"under-platform\"\nversion = \"0.1.0\"\n\n[platform]\ntargets = [\"x86_64-linux-gnu\", \"aarch64-linux-gnu\", \"aarch64-macos\", \"x86_64-macos\"]\nrunner = [\"/usr/bin/env\", \"{}\"]\n\n[platform.versions]\nfam = \"1.1.0\"\n"}});
        r = use("", "tool = { path = \"../tool\" }\n", "[host]\nplatform = { path = \"../under\" }\n\n");
        expect(fatal(e2e::succeeded(r))) << "E: the group refused a version no package asked for: " << s::text(r);
    };

    "972 a project's program and its platform's plugin take two versions of one library"_test[s::unix_shell][s::gcc][s::fresh_sandbox] = [] {
        // mcpp#972, design 2026-11-19 §21. The platform's plugin and the project's build.mcpp are
        // two programs, and neither constrains the other: each takes the version of acme.fam it
        // requests from the project's index (the plugin =1.0.0, the project ^1.1.0, which is
        // 1.2.0), is compiled in a build programs' graph of its own against that version (each
        // exits 0 only on its version's value), and runs. The lock records both versions, the
        // second as an entry of its own that names its program.
        const auto tmp = s::case_dir();
        const auto fam = [](int value) { return std::format("export module fam;\nexport int fam_value() {{ return {}; }}\n", value); };
        const auto program = [](int value) { return std::format("import mcpp;\nimport fam;\nint main() {{ return fam_value() == {} ? 0 : 1; }}\n", value); };
        s::project(tmp / "plat", {{"mcpp.toml", "[package]\nname    = \"fam-platform\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { path = \"../proj/local-index\" }\n\n[platform]\ntargets = [\"x86_64-linux-gnu\", \"aarch64-linux-gnu\", \"aarch64-macos\", \"x86_64-macos\"]\nplugin  = \"build.mcpp\"\n\n[build-dependencies.acme]\nfam = \"=1.0.0\"\n"},
                                  {"build.mcpp", program(100)}});
        s::project proj(tmp / "proj", {{"local-index/pkgs/a/acme.fam.lua", R"(package = {
    spec = "1", namespace = "acme", name = "acme.fam",
    description = "two-programs fixture", licenses = {"MIT"}, type = "package",
    xpm = {
        linux  = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.0.0"] = { url = "u", sha256 = "0" } },
        macosx = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.0.0"] = { url = "u", sha256 = "0" } },
    },
    mcpp = { language = "c++23", import_std = false, sources = { "src/fam.cppm" },
             targets = { ["fam"] = { kind = "lib" } }, deps = {} },
}
)"},
                                       {".mcpp/.xlings/data/xpkgs/acme.fam/1.0.0/src/fam.cppm", fam(100)},
                                       {".mcpp/.xlings/data/xpkgs/acme.fam/1.2.0/src/fam.cppm", fam(120)},
                                       {"build.mcpp", program(120)},
                                       {"src/main.cpp", "int main() { return 0; }\n"},
                                       {"mcpp.toml", "[package]\nname    = \"proj\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { path = \"local-index\" }\n\n[target.'cfg(any(linux, macos))']\nplatform = { path = \"../plat\" }\n\n[build-dependencies.acme]\nfam = \"^1.1.0\"\n\n[targets.proj]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}});
        auto r = proj.mcpp({"build"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "the two programs' versions were refused, or a program ran with the other's: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(^ *build\.mcpp proj .* ran )"))) << "the project's program did not run: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(^ *build\.mcpp ([a-z]+\.)?fam-platform .* ran )"))) << "the platform's plugin did not run: " << s::text(r);
        expect(fatal(s::glob(proj.at("target/.build-mcpp/host"), "*/programs.json").size() == 2u)) << "the two programs share one build programs' graph: " << s::text(r);
        const auto lock = proj.read("mcpp.lock");
        expect(fatal(e2e::contains(lock, "version = \"1.0.0\"") && e2e::contains(lock, "version = \"1.2.0\""))) << "the lock does not record both versions: " << lock;
        expect(fatal(s::has_line(lock, R"re(^\[package\."(acme\.)?fam\+b[0-9a-f]{12}"\])re") && s::has_line(lock, R"re(^programs = \["build:[^"]+"\])re"))) << "the second version is not an entry naming its program: " << lock;
    };

    "972 a program has one version of a package its libraries share with a target that holds another"_test[s::unix_shell][s::gcc][s::fresh_sandbox] = [] {
        // SPEC-007 R10.7, design 2026-12-25 M128. The target holds acme.fam 1.0.0. The project's build program uses
        // `shared', which the target uses too, and `own', which asks for acme.fam ^1.1.0: the program takes 1.2.0
        // for both. The edge from `shared' to 1.0.0 is the target's; read as the program's, it was refused as two
        // libraries that declare the module `fam' (a platform that names openkal 0.27.4, beside an implementation
        // for this machine that asks for 0.27.5). The program and the target each run with one version.
        const auto tmp = s::case_dir();
        const auto library = [&](std::string_view name, std::string_view fam) {
            s::project(tmp / name, {{"mcpp.toml", std::format("[package]\nname = \"{0}\"\nversion = \"0.1.0\"\n\n[build]\nsources = [\"src/{0}.cppm\"]\n\n[targets.{0}]\nkind = \"lib\"\n\n[indices]\nacme = {{ path = \"../proj/local-index\" }}\n\n[dependencies.acme]\nfam = \"{1}\"\n", name, fam)},
                                    {std::format("src/{}.cppm", name), std::format("export module {0};\nimport fam;\nexport int {0}_value() {{ return fam_value(); }}\n", name)}});
        };
        library("shared", ">=1.0.0");
        library("own", "^1.1.0");
        const auto fam = [](int value) { return std::format("export module fam;\nexport int fam_value() {{ return {}; }}\n", value); };
        s::project proj(tmp / "proj", {{"local-index/pkgs/a/acme.fam.lua", R"(package = {
    spec = "1", namespace = "acme", name = "acme.fam",
    description = "one version in one program", licenses = {"MIT"}, type = "package",
    xpm = {
        linux  = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.0.0"] = { url = "u", sha256 = "0" } },
        macosx = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.0.0"] = { url = "u", sha256 = "0" } },
    },
    mcpp = { language = "c++23", import_std = false, sources = { "src/fam.cppm" },
             targets = { ["fam"] = { kind = "lib" } }, deps = {} },
}
)"},
                                       {".mcpp/.xlings/data/xpkgs/acme.fam/1.0.0/src/fam.cppm", fam(100)},
                                       {".mcpp/.xlings/data/xpkgs/acme.fam/1.2.0/src/fam.cppm", fam(120)},
                                       {"build.mcpp", "import mcpp;\nimport shared;\nimport own;\nint main() { return shared_value() == 120 && own_value() == 120 ? 0 : 1; }\n"},
                                       {"src/main.cpp", "import shared;\nint main() { return shared_value() == 100 ? 0 : 1; }\n"},
                                       {"mcpp.toml", "[package]\nname    = \"proj\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { path = \"local-index\" }\n\n[dependencies]\nshared = { path = \"../shared\" }\n\n[dependencies.acme]\nfam = \"=1.0.0\"\n\n[build-dependencies]\nshared = { path = \"../shared\" }\nown = { path = \"../own\" }\n\n[targets.proj]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}});
        auto r = proj.mcpp({"run"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "the program was refused, or ran with the target's version: " << s::text(r);
        // What the program is made of is what its identity names: nothing is compiled again.
        r = proj.mcpp({"build"}, inherited);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(s::no_line(s::text(r), R"(^ *build\.mcpp .* (compiling|compiled))"))) << s::text(r);
    };

    "972 the target resolves before its build programs, a package's default provider included"_test[s::unix_shell][s::gcc][s::fresh_sandbox] = [] {
        // Design 2026-11-19 §21 A1, SPEC-002 §3.6. The target's library requires a capability
        // whose default provider is acme.fam, which the platform's version group pins at 1.1.0;
        // the project's build program asks for acme.fam itself. The default joins the target in
        // the platform's round, after the target's first walk: the program resolves after it,
        // takes the target's 1.1.0 (the program exits 0 only on 1.1.0's value), and its fam is no
        // provider of the target's capability. The lock holds one version.
        const auto tmp = s::case_dir();
        s::project(tmp / "plat", {{"mcpp.toml", "[package]\nname    = \"group-platform\"\nversion = \"0.1.0\"\n\n[platform]\ntargets = [\"x86_64-linux-gnu\", \"aarch64-linux-gnu\", \"aarch64-macos\", \"x86_64-macos\"]\n\n[platform.versions]\nfam = \"1.1.0\"\n"}});
        s::project(tmp / "lib", {{"mcpp.toml", "[package]\nname     = \"lib\"\nversion  = \"0.1.0\"\nrequires = [\"acme-clock\"]\n\n[indices]\nacme = { path = \"../proj/local-index\" }\n\n[defaults.\"acme-clock\"]\n\"*\" = \"acme.fam@^1.0.0\"\n\n[build]\nsources = [\"src/lib.cppm\"]\n\n[targets.lib]\nkind = \"lib\"\n"},
                                 {"src/lib.cppm", "export module lib;\nexport int lib_value() { return 1; }\n"}});
        s::project proj(tmp / "proj", {{"local-index/pkgs/a/acme.fam.lua", R"(package = {
    spec = "1", namespace = "acme", name = "acme.fam",
    description = "default-provider fixture", licenses = {"MIT"}, type = "package",
    mcpp = "mcpp.toml",
    xpm = {
        linux  = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.1.0"] = { url = "u", sha256 = "0" } },
        macosx = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.1.0"] = { url = "u", sha256 = "0" } },
    },
}
)"},
                                       {"build.mcpp", "import mcpp;\nimport fam;\nint main() { return fam_value() == 110 ? 0 : 1; }\n"},
                                       {"src/main.cpp", "import lib;\nint main() { return lib_value() == 1 ? 0 : 1; }\n"},
                                       {"mcpp.toml", "[package]\nname    = \"proj\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { path = \"local-index\" }\n\n[target.'cfg(any(linux, macos))']\nplatform = { path = \"../plat\" }\n\n[dependencies]\nlib = { path = \"../lib\" }\n\n[build-dependencies.acme]\nfam = \"^1.0.0\"\n\n[targets.proj]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}});
        for (auto [version, value] : {std::pair{"1.1.0", 110}, std::pair{"1.2.0", 120}}) {
            proj.write(std::format(".mcpp/.xlings/data/xpkgs/acme.fam/{}/mcpp.toml", version),
                       std::format("[package]\nnamespace = \"acme\"\nname      = \"fam\"\nversion   = \"{}\"\nprovides  = [\"acme-clock\"]\n\n[build]\nsources = [\"src/fam.cppm\"]\n\n[targets.fam]\nkind = \"lib\"\n", version));
            proj.write(std::format(".mcpp/.xlings/data/xpkgs/acme.fam/{}/src/fam.cppm", version),
                       std::format("export module fam;\nexport int fam_value() {{ return {}; }}\n", value));
        }
        auto r = proj.mcpp({"build"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "the build program did not take the target's version: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "for acme-clock of lib"))) << "the target's capability was answered by the build program's package: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(^ *build\.mcpp proj .* ran )"))) << "the project's program did not run: " << s::text(r);
        const auto lock = proj.read("mcpp.lock");
        expect(fatal(e2e::contains(lock, "version = \"1.1.0\"") && !e2e::contains(lock, "version = \"1.2.0\""))) << "the lock does not hold the one version: " << lock;
    };

    "956 a build program's library reads its tables by this machine's row"_test[s::musl][s::elf][s::fresh_sandbox] = [] {
        // mcpp#956, SPEC-004 §4.8. A package reached only through build dependencies is a
        // module of a build program, built for this machine: under `--target x86_64-linux-musl`
        // its `[target.<selector>.dependencies]` are read by the row of this machine, the
        // package the target's row would have named is not resolved, and the lock records the
        // one the build program links.
        const auto musl_version = s::musl_gcc_version();
        if (!fs::exists(s::payload_root("xim-x-musl-gcc", musl_version) / "bin/x86_64-linux-musl-g++"))
            skip("no musl-gcc payload in this home: not crossing to *-linux-musl");
        const auto tmp = s::case_dir();
        const auto descriptor = [](std::string_view name) {
            return std::format(R"(package = {{
    spec = "1", namespace = "acme", name = "acme.{0}",
    description = "row fixture", licenses = {{"MIT"}}, type = "package",
    xpm = {{ linux = {{ ["1.0.0"] = {{ url = "u", sha256 = "0" }} }} }},
    mcpp = {{ language = "c++23", import_std = false, sources = {{ "src/{0}.cppm" }},
             targets = {{ ["{0}"] = {{ kind = "lib" }} }}, deps = {{}} }},
}}
)", name);
        };
        s::project(tmp / "tool", {{"mcpp.toml", "[package]\nname = \"tool\"\nversion = \"0.1.0\"\n\n[build]\nsources = [\"src/tool.cppm\"]\n\n[targets.tool]\nkind = \"lib\"\n\n[indices]\nacme = { path = \"../proj/local-index\" }\n\n[target.'cfg(env = \"gnu\")'.dependencies.acme]\nongnu = \"1.0.0\"\n\n[target.'cfg(env = \"musl\")'.dependencies.acme]\nonmusl = \"1.0.0\"\n"},
                                  {"src/tool.cppm", "export module tool;\nexport int tool_value() { return 1; }\n"}});
        s::project proj(tmp / "proj", {
            {"local-index/pkgs/a/acme.ongnu.lua", descriptor("ongnu")},
            {"local-index/pkgs/a/acme.onmusl.lua", descriptor("onmusl")},
            {".mcpp/.xlings/data/xpkgs/acme.ongnu/1.0.0/src/ongnu.cppm", "export module ongnu;\nexport int ongnu_value() { return 0; }\n"},
            {".mcpp/.xlings/data/xpkgs/acme.onmusl/1.0.0/src/onmusl.cppm", "export module onmusl;\nexport int onmusl_value() { return 0; }\n"},
            {"build.mcpp", "import std;\nimport mcpp;\nint main() { return 0; }\n"},
            {"src/main.cpp", "int main() { return 0; }\n"},
            {"mcpp.toml", std::format("[package]\nname    = \"proj\"\nversion = \"0.1.0\"\n\n[indices]\nacme = {{ path = \"local-index\" }}\n\n[target.x86_64-linux-musl]\ntoolchain = \"gcc@{}-musl\"\nlinkage   = \"static\"\n\n[build-dependencies]\ntool = {{ path = \"../tool\" }}\n\n[targets.proj]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", musl_version)}});
        auto r = proj.mcpp({"build", "--target", "x86_64-linux-musl", "--configure-only"}, inherited);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto lock = proj.read("mcpp.lock");
        expect(fatal(e2e::contains(lock, "acme.ongnu"))) << "the row of this machine was not read, or the lock does not record what the build program links: " << lock;
        expect(fatal(!e2e::contains(lock, "acme.onmusl"))) << "the target's row was read for a build program's library: " << lock;
    };

    "1021 a platform series is locked and skips newer engines"_test[s::unix_shell][s::gcc][s::fresh_sandbox] = [] {
        // A platform selected as a series (`acme.plat@^0`): A it takes its newest release whose
        // `[package] mcpp` floor this mcpp meets, naming the one it skips, and the lock records
        // it; B a newer release published later is not taken while the lock names one; C
        // `mcpp update` drops the record and the next build takes the newer one.
        s::project proj(s::case_dir() / "proj", {{"src/main.cpp", "#include <cstdio>\nint main() { std::printf(\"release %s\\n\", PLAT_RELEASE); }\n"}});
        std::string entries;
        const auto release = [&](std::string_view version, std::string_view floor) {
            proj.write(std::format(".mcpp/.xlings/data/xpkgs/acme.plat/{}/mcpp.toml", version),
                       std::format("[package]\nnamespace = \"acme\"\nname = \"plat\"\nversion = \"{0}\"\n{1}\n[platform]\ntargets = [\"x86_64-linux-gnu\", \"aarch64-linux-gnu\", \"aarch64-macos\", \"x86_64-macos\"]\n\n[platform.build]\ncxxflags = [\"-DPLAT_RELEASE=\\\"{0}\\\"\"]\n",
                                   version, floor.empty() ? "" : std::format("mcpp = \">={}\"\n", floor)));
            entries = std::format("[\"{}\"] = {{ url = \"u\", sha256 = \"0\" }}, {}", version, entries);
            proj.write("local-index/pkgs/a/acme.plat.lua", std::format(R"(package = {{
    spec = "1", namespace = "acme", name = "acme.plat",
    description = "platform series fixture", licenses = {{"MIT"}}, type = "package",
    mcpp = "mcpp.toml",
    xpm = {{ linux = {{ {0} }}, macosx = {{ {0} }} }},
}}
)", entries));
        };
        release("0.1.0", "");
        release("0.2.0", "2099.1.1.1");
        proj.write("mcpp.toml", "[package]\nname    = \"proj\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { path = \"local-index\" }\n\n[target.'cfg(any(linux, macos))']\nplatform = \"acme.plat@^0\"\n");
        // A
        auto r = proj.mcpp({"run"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "A: build: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "plat v0.2.0 needs mcpp >= 2099.1.1.1"))) << "A: the release for a newer mcpp was not named: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "release 0.1.0"))) << "A: the series did not take 0.1.0: " << s::text(r);
        expect(fatal(within_after(proj.read("mcpp.lock"), "[package.\"acme.plat\"]", 4, "version = \"0.1.0\""))) << "A: mcpp.lock does not record 0.1.0: " << proj.read("mcpp.lock");
        // B: the graph is planned again, against the index that now holds 0.1.1
        release("0.1.1", "");
        fs::remove_all(proj.at("target"));
        r = proj.mcpp({"run"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "B: build: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "release 0.1.0"))) << "B: a newer release was taken over the lock: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "(mcpp.lock)"))) << "B: the build does not say the lock chose: " << s::text(r);
        // C
        r = proj.mcpp({"update"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "C: mcpp update: " << s::text(r);
        fs::remove_all(proj.at("target"));
        r = proj.mcpp({"run"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "C: build: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "release 0.1.1"))) << "C: after mcpp update the newer release was not taken: " << s::text(r);
    };

    "972 a platform series takes the newest release the build can use"_test[s::unix_shell][s::gcc][s::fresh_sandbox] = [] {
        // Design 2026-11-19 §21 A5, SPEC-013 §14. A platform selected as a series, with no
        // release in mcpp.lock: A a release whose version group a request of the build does not
        // admit is skipped, the report names it with the request, and the next older release is
        // taken, built, run and locked; B with the release locked, the lock decides and a
        // refusal by its group is the build's; C with no release the build can use, the refusal
        // names each release and the request that refused it.
        s::project proj(s::case_dir() / "proj", {{"src/main.cpp", "import fam;\nint main() { return fam_value() == 110 ? 0 : 1; }\n"}});
        std::string entries;
        for (auto [version, fam] : {std::pair{"0.1.0", "1.1.0"}, std::pair{"0.2.0", "1.2.0"}}) {
            proj.write(std::format(".mcpp/.xlings/data/xpkgs/acme.plat/{}/mcpp.toml", version),
                       std::format("[package]\nnamespace = \"acme\"\nname = \"plat\"\nversion = \"{}\"\n\n[platform]\ntargets = [\"x86_64-linux-gnu\", \"aarch64-linux-gnu\", \"aarch64-macos\", \"x86_64-macos\"]\n\n[platform.versions]\nfam = \"{}\"\n", version, fam));
            entries += std::format("[\"{}\"] = {{ url = \"u\", sha256 = \"0\" }}, ", version);
        }
        proj.write("local-index/pkgs/a/acme.plat.lua", std::format(R"(package = {{
    spec = "1", namespace = "acme", name = "acme.plat",
    description = "platform series fixture", licenses = {{"MIT"}}, type = "package",
    mcpp = "mcpp.toml",
    xpm = {{ linux = {{ {0} }}, macosx = {{ {0} }} }},
}}
)", entries));
        proj.write("local-index/pkgs/a/acme.fam.lua", R"(package = {
    spec = "1", namespace = "acme", name = "acme.fam",
    description = "version-group fixture", licenses = {"MIT"}, type = "package",
    xpm = {
        linux  = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.1.0"] = { url = "u", sha256 = "0" } },
        macosx = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.1.0"] = { url = "u", sha256 = "0" } },
    },
    mcpp = { language = "c++23", import_std = false, sources = { "src/fam.cppm" },
             targets = { ["fam"] = { kind = "lib" } }, deps = {} },
}
)");
        for (auto [version, value] : {std::pair{"1.1.0", 110}, std::pair{"1.2.0", 120}})
            proj.write(std::format(".mcpp/.xlings/data/xpkgs/acme.fam/{}/src/fam.cppm", version),
                       std::format("export module fam;\nexport int fam_value() {{ return {}; }}\n", value));
        const auto use = [&](std::string_view request) {
            proj.write("mcpp.toml", std::format("[package]\nname    = \"proj\"\nversion = \"0.1.0\"\n\n[indices]\nacme = {{ path = \"local-index\" }}\n\n[target.'cfg(any(linux, macos))']\nplatform = \"acme.plat@^0\"\n\n[dependencies.acme]\nfam = \"{}\"\n", request));
        };
        // A
        use("~1.1.0");
        auto r = proj.mcpp({"run"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "A: the series' usable release was not taken, or the program did not read fam 1.1.0: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "plat v0.2.0 is not usable by this build: its version group names fam 1.2.0, and proj requests '~1.1.0'"))) << "A: the skipped release is not named with its request: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "plat ^0 → v0.1.0 (the newest this build can use)"))) << "A: the release taken is not named: " << s::text(r);
        expect(fatal(within_after(proj.read("mcpp.lock"), "[package.\"acme.plat\"]", 4, "version = \"0.1.0\""))) << "A: mcpp.lock does not record 0.1.0: " << proj.read("mcpp.lock");
        // B
        use("=1.0.0");
        r = proj.mcpp({"build"}, inherited);
        expect(fatal(failed(r))) << "B: a request no release admits was built: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "is a version group") && s::lacks(s::text(r), "is not usable by this build"))) << "B: the locked release was not taken as written: " << s::text(r);
        // C
        fs::remove(proj.at("mcpp.lock"));
        r = proj.mcpp({"build"}, inherited);
        expect(fatal(failed(r))) << "C: a request no release admits was built: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "no release of the platform plat ^0 can be used by this build"))) << "C: the refusal does not say that no release can be used: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "v0.2.0: its version group names fam 1.2.0, and proj requests '=1.0.0'")
                     && e2e::contains(s::text(r), "v0.1.0: its version group names fam 1.1.0, and proj requests '=1.0.0'"))) << "C: the refusal does not name each release and its request: " << s::text(r);
    };

    "1233 a driver's word in a direct link"_test[s::llvm][s::python3] = [] {
        // SPEC-013 §9.2: a link ld.lld is started for reads no driver. A -pthread, -rdynamic and -Wl, of a
        // dependency are written as the linker's words and the image links; B a word the linker has none for
        // refuses the build before the link, naming the package.
        auto app = s::project::scaffold("app");
        const auto words = [&](std::string_view ldflags) {
            app.write("pkg/mcpp.toml", std::format("[package]\nname = \"words\"\nversion = \"0.1.0\"\n"
                                                   "[build]\nldflags = [{}]\n[targets.words]\nkind = \"lib\"\n", ldflags));
        };
        app.write("pkg/src/words.cppm", "export module words;\n");
        words("\"-pthread\", \"-rdynamic\", \"-lm\", \"-Wl,--gc-sections\", \"-fuse-ld=lld\", \"-fPIC\", \"-fstack-protector-strong\"");
        app.write("mcpp.toml", app.read("mcpp.toml") + "\n[dependencies]\nwords = { path = \"pkg\" }\n");
        auto r = app.mcpp({"build", "--target", "x86_64-openkal"});
        expect(fatal(e2e::succeeded(r))) << "A: " << s::text(r);
        words("\"-fopenmp\"");
        r = app.mcpp({"build", "--target", "x86_64-openkal"});
        expect(fatal(!e2e::succeeded(r))) << "B: a driver's word was not refused: " << s::text(r);
        expect(e2e::contains(s::text(r), "`-fopenmp`, stated by words@0.1.0")) << "B: " << s::text(r);
    };

    "1234 the default target follows the environment"_test[s::elf][s::llvm][s::gcc] = [] {
        // SPEC-013 §4.3: where the environment takes packages from openkal first, a build that states no target is for
        // openkal. A a project's declaration makes it, and the report says why; B without the declaration the build
        // is this machine's again, not the recorded one replayed; C so is one with --target or [build] target for this
        // machine; D the declaration of the environment in XLINGS_HOME decides as the project's does; E a stated
        // gcc, which builds no ok image, keeps this machine's target.
        auto app = s::project::scaffold("app");
        // The `Target` line says what the build is for; another line may name the configuration before it.
        const auto is_for = [](const e2e::outcome& r, const std::string& triple) {
            return s::has_line(s::text(r), "^ *Target +" + triple + "( |;|$)");
        };
        const auto manifest = app.read("mcpp.toml");
        const fs::path home = s::case_dir() / "xlings-home";
        fs::create_directories(home);
        const s::options here{.env = {{"XLINGS_HOME", home.string()}, {"XLINGS_ACTIVE_SUBOS", std::nullopt}}};
        const std::string order = "[subos]\nplatforms = [\"openkal\", \"host\"]\n";
        const std::string why = "the environment's order: openkal";
        app.write("xlings.toml", order);
        auto r = app.mcpp({"build"}, here);
        expect(fatal(e2e::succeeded(r))) << "A: " << s::text(r);
        std::smatch m;
        const auto said = s::text(r);
        expect(fatal(std::regex_search(said, m, std::regex(R"((x86_64|aarch64)-openkal)")))) << "A: " << said;
        const std::string arch = m[1].str(), native = arch + "-linux-gnu";
        expect(e2e::contains(said, why + ", linux")) << "A: the report does not say why: " << said;

        app.remove("xlings.toml");
        r = app.mcpp({"build"}, here);
        expect(fatal(e2e::succeeded(r))) << "B: " << s::text(r);
        expect(is_for(r, native)) << "B: " << s::text(r);

        app.write("xlings.toml", order);
        r = app.mcpp({"build"}, here);
        expect(is_for(r, arch + "-openkal")) << "B: the declaration came back: " << s::text(r);
        r = app.mcpp({"build", "--target", native}, here);
        expect(fatal(e2e::succeeded(r))) << "C: " << s::text(r);
        expect(is_for(r, native)) << "C: --target did not decide: " << s::text(r);
        app.write("mcpp.toml", manifest + "\n[build]\ntarget = \"" + native + "\"\n");
        r = app.mcpp({"build"}, here);
        expect(fatal(e2e::succeeded(r))) << "C: " << s::text(r);
        expect(is_for(r, native)) << "C: the manifest did not decide: " << s::text(r);
        app.write("mcpp.toml", manifest);

        app.remove("xlings.toml");
        fs::create_directories(home / "subos" / "current");
        s::write_executable(home / "subos" / "current" / "xlings.toml", "[subos]\nplatforms = [\"openkal\"]\n");
        r = app.mcpp({"build"}, here);
        expect(fatal(e2e::succeeded(r))) << "D: " << s::text(r);
        expect(e2e::contains(s::text(r), why) && is_for(r, arch + "-openkal")) << "D: " << s::text(r);

        app.write("mcpp.toml", manifest + std::format("\n[toolchain]\ndefault = \"gcc@{}\"\n", s::gcc_version()));
        r = app.mcpp({"build"}, here);
        expect(fatal(e2e::succeeded(r))) << "E: " << s::text(r);
        expect(is_for(r, native)) << "E: a stated gcc did not keep this machine's target: " << s::text(r);
    };

    "1025 the default platform is one release"_test[s::llvm][s::python3] = [] {
        // A a project stating no platform builds x86_64-openkal over the engine's pin of
        // openkal-platform and locks it; B a lock recording another release does not decide,
        // and is rewritten; C a platform the project states (a series) is taken as it is.
        // The pin is the engine's data (modules/toolchain-model/data/builtin.toml).
        const auto pin = [] {
            std::ifstream in(s::repository() / "modules/toolchain-model/data/builtin.toml", std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>{in}, {}};
            std::smatch m;
            const std::regex line{R"rx(platform\s*=\s*"mcpplibs\.openkal-platform@([0-9.]+)")rx"};
            return std::regex_search(text, m, line) ? m[1].str() : std::string{};
        }();
        expect(fatal(!pin.empty())) << "builtin.toml names no openkal-platform release";
        auto app = s::project::scaffold("app");
        const std::regex record{R"rx((\[package\."openkal-platform"\][^\[]*?version\s*=\s*")([^"]+)("))rx"};
        const auto locked = [&] {
            std::smatch m;
            const auto text = app.read("mcpp.lock");
            return std::regex_search(text, m, record) ? m[2].str() : std::string{};
        };
        auto r = app.mcpp({"build", "--target", "x86_64-openkal"});
        expect(fatal(e2e::succeeded(r))) << "A: the openkal build failed: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), "Platform *openkal-platform " + pin))) << "A: the build does not use openkal-platform " << pin << ": " << s::text(r);
        expect(fatal(locked() == pin)) << "A: mcpp.lock does not record " << pin << ": " << app.read("mcpp.lock");
        // B
        {
            const auto text = app.read("mcpp.lock");
            std::smatch m;
            expect(fatal(std::regex_search(text, m, record) && m[2] == pin)) << "B: the fixture could not edit mcpp.lock: " << text;
            app.write("mcpp.lock", m.prefix().str() + m[1].str() + "0.24.3" + m[3].str() + m.suffix().str());
        }
        expect(fatal(locked() == "0.24.3")) << "B: the fixture could not edit mcpp.lock: " << app.read("mcpp.lock");
        r = app.mcpp({"build", "--target", "x86_64-openkal"});
        expect(fatal(e2e::succeeded(r))) << "B: the openkal build failed: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "default; mcpp.lock recorded v0.24.3"))) << "B: the build does not say which release it takes over the lock's: " << s::text(r);
        expect(fatal(locked() == pin)) << "B: mcpp.lock was not rewritten to " << pin << ": " << app.read("mcpp.lock");
        // C
        app.write("mcpp.toml", app.read("mcpp.toml") + "\n[target.'cfg(os = \"openkal\")']\nplatform = \"openkal-platform@^0.24\"\n");
        r = app.mcpp({"build", "--target", "x86_64-openkal"});
        expect(fatal(e2e::succeeded(r))) << "C: the build with a stated series failed: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), "Platform *openkal-platform 0.24"))) << "C: no platform line: " << s::text(r);
        expect(fatal(s::lacks(s::text(r), "'s default"))) << "C: a stated platform was reported as the default: " << s::text(r);
    };

    "1040 a platform defines a target"_test[s::elf][s::llvm] = [] {
        // `[[platform.define]]` x86_64-toyos (a static Linux ELF): it builds into
        // target/x86_64-toyos with `cfg(os = "toyos")` applied, and runs (exit 7) directly and by
        // `mcpp run`; a row for another system is not judged by this machine's loader, and is
        // built, not run, without a runner, run with one; the platform's program name stands
        // over a build program's; the row is packed; without the platform it is unknown.
        const auto t = s::case_dir();
        s::project toy(t / "toy", {{"mcpp.toml", std::format(R"([package]
name    = "toy-platform"
version = "0.1.0"

[platform]
toolchain = "llvm@{}"

[[platform.define]]
triple        = "x86_64-toyos"
clang-triple  = "x86_64-unknown-linux-gnu"
object-format = "elf"
family        = "unix"
execution     = "linux"

[[platform.provider]]
serves = ["x86_64-toyos"]

[platform.build]
cflags = ["-ffreestanding", "-fno-stack-protector", "-fno-pic"]

[platform.link]
driver = "compiler"

[platform.layers]
"c-abi" = false
"c++-abi" = false
"compiler-runtime" = false
"kernel-abi" = false
)", s::llvm_version())}});
        s::project app(t / "app", {{"mcpp.toml", R"([package]
name    = "toyapp"
version = "0.1.0"

[build]
sources = ["src/*.c"]
ldflags = ["-nostdlib", "-static", "-no-pie"]

[targets.toyapp]
kind = "bin"
main = "src/main.c"

[target.x86_64-toyos]
platform = { path = "../toy" }

[target.'cfg(os = "toyos")'.build]
cflags = ["-DTOY_SYSTEM=1"]
)"},
                                   {"src/main.c", "#ifndef TOY_SYSTEM\n#error \"cfg(os = \\\"toyos\\\") did not apply\"\n#endif\nvoid _start(void) {\n    __asm__ volatile(\"mov $60, %eax\\n mov $7, %edi\\n syscall\");\n}\n"}});
        auto r = app.mcpp({"build", "--target", "x86_64-toyos"});
        expect(fatal(e2e::succeeded(r))) << "the platform's row did not build: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "Target x86_64-toyos → x86_64-unknown-linux-gnu"))) << "the report names no clang triple of the row: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "Platform toy-platform 0.1.0"))) << "the platform is not reported: " << s::text(r);
        std::optional<fs::path> exe;
        for (const auto& f : s::find_files(app.at("target/x86_64-toyos"), "toyapp"))
            if (f.parent_path().filename() == "bin") { exe = f; break; }
        expect(fatal(exe.has_value())) << "no artifact under target/x86_64-toyos";
        expect(fatal(!s::read_header(*exe).elf_interpreter)) << "the artifact names a program interpreter: the host's C library leaked in";
        auto ran = s::run(*exe);
        expect(fatal(ran.started && ran.status == 7)) << "the artifact exited " << ran.status << ", not 7";
        r = app.mcpp({"run", "--target", "x86_64-toyos"});
        expect(fatal(r.started && r.status == 7)) << "mcpp run ended " << r.status << ", not 7: " << s::text(r);

        // A row whose artifacts run on another system: not judged by this machine's loader.
        toy.write("mcpp.toml", replaced(toy.read("mcpp.toml"), "execution     = \"linux\"", "execution     = \"toyos\""));
        r = app.mcpp({"build", "--target", "x86_64-toyos"});
        expect(fatal(e2e::succeeded(r))) << "a row for another system did not build: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "the artifacts are for toyos, not this machine"))) << "the build judged a foreign artifact by this machine: " << s::text(r);
        // Built, not run, without a runner; a runner states how it runs (mcpp#911 G11).
        r = app.mcpp({"run", "--target", "x86_64-toyos"});
        expect(fatal(r.started && r.status != 0)) << "an artifact for toyos was run on this host: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), "x86_64-toyos artifacts run on toyos, not on this .* host: built, not run"))) << "the refusal does not say built, not run: " << s::text(r);
        const auto without_runner = app.read("mcpp.toml");
        app.write("mcpp.toml", replaced(without_runner, "platform = { path = \"../toy\" }\n", "platform = { path = \"../toy\" }\nrunner = [\"env\", \"{}\"]\n"));
        r = app.mcpp({"run", "--target", "x86_64-toyos"});
        expect(fatal(r.started && r.status == 7)) << "the runner did not run it (exit " << r.status << "): " << s::text(r);
        app.write("mcpp.toml", without_runner);

        // The platform names its programs; a build program's name for the host does not change
        // the platform's suffix, and the build says so (mcpp#911 B2).
        toy.write("mcpp.toml", replaced(toy.read("mcpp.toml"), "driver = \"compiler\"\n", "driver = \"compiler\"\nexe    = \"{name}.toy\"\n"));
        app.write("build.mcpp", "import std;\nint main() { std::println(\"mcpp:artifact-name=exe:{{name}}\"); }\n");
        r = app.mcpp({"build", "--target", "x86_64-toyos"});
        expect(fatal(e2e::succeeded(r))) << "the build with the program's name did not succeed: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(the platform toy-platform 0\.1\.0 names it `\{name\}\.toy`: the platform.s name stands)"))) << "the conflict of names is not reported: " << s::text(r);
        bool named = false;
        for (const auto& f : s::find_files(app.at("target/x86_64-toyos"), R"(toyapp\.toy)"))
            if (f.parent_path().filename() == "bin") named = true;
        expect(fatal(named)) << "the program is not named as the platform names it";
        app.remove("build.mcpp");

        // A row a platform defines is packed as a built-in row is (mcpp#911 G10).
        r = app.mcpp({"pack", "--target", "x86_64-toyos"});
        expect(fatal(e2e::succeeded(r))) << "the platform's row was not packed: " << s::text(r);
        const auto listing = s::tar_list(app.at("target/dist/toyapp-0.1.0-x86_64-toyos.tar.gz"));
        expect(fatal(std::ranges::any_of(listing, [](const std::string& e) { return e.ends_with("bin/toyapp.toy"); }))) << "the package holds no program";

        // A selector of the row's words names its platform as the triple does: the row is
        // unknown until the platform defines it, and `cfg(os = ...)` is answered by the triple
        // as written (`<arch>-<os>[-<env>]`).
        const auto exact = app.read("mcpp.toml");
        app.write("mcpp.toml", replaced(exact, "[target.x86_64-toyos]\nplatform", "[target.'cfg(any(os = \"toyos\", os = \"toynet\"))']\nplatform"));
        r = app.mcpp({"build", "--target", "x86_64-toyos"});
        expect(fatal(e2e::succeeded(r))) << "a cfg selector did not name the platform of the row it defines: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "Platform toy-platform 0.1.0"))) << "the platform is not the one the selector names: " << s::text(r);
        app.write("mcpp.toml", exact);

        // `sed -i '/^\[target.x86_64-toyos\]/,/^platform/d'`
        app.write("mcpp.toml", replaced(app.read("mcpp.toml"), "[target.x86_64-toyos]\nplatform = { path = \"../toy\" }\n", ""));
        r = app.mcpp({"build", "--target", "x86_64-toyos"});
        expect(fatal(e2e::contains(s::text(r), "unknown target 'x86_64-toyos'"))) << "without the platform the request was not an unknown target: " << s::text(r);
    };

    "1237 a linux abi row of another system is built over a base without a loader"_test[s::elf][s::llvm] = [] {
        // SPEC-016 §6: a row with Linux's ABI whose programs run on another system (`execution`) is not started by
        // this machine's loader, whatever its processor: its base need not carry one. And a platform named by its
        // place alone is no dependency key: its namespace is the one its manifest states, and no spelling is asked for.
        const auto t = s::case_dir();
        s::project toy(t / "toy", {{"mcpp.toml", std::format(R"([package]
namespace = "toys"
name      = "toy-platform"
version   = "0.1.0"

[platform]
toolchain = "llvm@{}"

[[platform.define]]
triple        = "{}-linux-toyc"
clang-triple  = "{}-unknown-linux-gnu"
object-format = "elf"
family        = "unix"
execution     = "toyos"

[[platform.provider]]
serves  = ["{}-linux-toyc"]
sysroot = {{ path = "base", provides = ["mcpp:c-abi=musl"] }}
hosted  = true

[platform.link]
driver = "compiler"

[platform.layers]
"compiler-runtime" = false
"c++-abi" = false
)", s::llvm_version(), host_arch, host_arch, host_arch)},
                                   {"base/usr/include/toy.h", "#define TOY_BASE 1\n"},
                                   {"base/usr/lib/crt1.o", ""}, {"base/usr/lib/crti.o", ""}, {"base/usr/lib/crtn.o", ""}});
        const auto row = std::format("{}-linux-toyc", host_arch);
        s::project app(t / "app", {{"mcpp.toml", std::format(R"([package]
name    = "toyapp"
version = "0.1.0"

[build]
sources = ["src/*.c"]
ldflags = ["-nostdlib", "-shared"]

[targets.toyapp]
kind = "bin"
main = "src/main.c"

[target.{}]
platform = {{ path = "../toy" }}
)", row)},
                                   {"src/main.c", "#include <toy.h>\nint start(void) { return TOY_BASE; }\n"}});
        const auto r = app.mcpp({"build", "--target", row});
        expect(fatal(e2e::succeeded(r))) << "a base without a loader was refused for a row of another system: " << s::text(r);
        expect(e2e::contains(s::text(r), "the artifacts are for toyos, not this machine")) << "the build judged a foreign artifact by this machine: " << s::text(r);
        expect(!e2e::contains(s::text(r), "deprecated")) << "a platform named by its place is reported as a dependency key: " << s::text(r);
    };

    "1225 the words of a defined row reach every unit and the key of a cached package"_test[s::elf][s::llvm] = [] {
        // SPEC-016 §2.1 v1.13: `flags` of a row a platform defines, without `march`, are words of each compile, one
        // word each whatever they hold; a dependency compiled for one value of them is not taken from the build
        // cache for another.
        const auto t = s::case_dir();
        s::project toy(t / "toy", {{"mcpp.toml", std::format(R"([package]
name    = "toy-platform"
version = "0.1.0"

[platform]
toolchain = "llvm@{}"

[[platform.define]]
triple        = "x86_64-toywords"
clang-triple  = "x86_64-unknown-linux-gnu"
object-format = "elf"
family        = "unix"
execution     = "linux"
flags         = ["-DTOY_WORD=3", "-DTOY_TYPE=unsigned int"]

[[platform.provider]]
serves = ["x86_64-toywords"]

[platform.build]
cflags = ["-ffreestanding", "-fno-stack-protector", "-fno-pic"]

[platform.link]
driver = "compiler"

[platform.layers]
"c-abi" = false
"c++-abi" = false
"compiler-runtime" = false
"kernel-abi" = false
)", s::llvm_version())}});
        s::project words(t / "words", {{"mcpp.toml", "[package]\nname    = \"words\"\nversion = \"0.1.0\"\n\n[build]\nsources = [\"src/*.c\"]\n\n[targets.words]\nkind = \"lib\"\n"},
                                       {"src/words.c", "TOY_TYPE toy_word(void) { return TOY_WORD; }\n"}});
        s::project app(t / "app", {{"mcpp.toml", R"([package]
name    = "toywords"
version = "0.1.0"

[build]
sources = ["src/*.c"]
ldflags = ["-nostdlib", "-static", "-no-pie"]

[dependencies]
words = { path = "../words" }

[targets.toywords]
kind = "bin"
main = "src/main.c"

[target.x86_64-toywords]
platform = { path = "../toy" }
)"},
                                   {"src/main.c", "TOY_TYPE toy_word(void);\nvoid _start(void) {\n    __asm__ volatile(\"syscall\" : : \"a\"(60), \"D\"(toy_word()));\n}\n"}});
        auto value = [&] {
            app.remove("target");
            auto r = app.mcpp({"run", "--target", "x86_64-toywords"});
            return std::pair(r.started ? r.status : -1, s::text(r));
        };
        const auto [three, built] = value();
        expect(fatal(three == 3)) << "the row's words did not reach the units: " << built;
        const auto [again, cached] = value();
        expect(fatal(again == 3 && s::has_line(cached, "Cached words v0\\.1\\.0 "))) << "the dependency was not taken from the cache, so nothing below is measured: " << cached;
        toy.write("mcpp.toml", replaced(toy.read("mcpp.toml"), "-DTOY_WORD=3", "-DTOY_WORD=5"));
        const auto [five, changed] = value();
        expect(fatal(five == 5)) << "the dependency compiled for the row's earlier words was taken from the cache: " << changed;
    };

    "1049 a platform skeleton is made and its statement read as the engine reads it"_test[s::elf][s::llvm] = [] {
        // `mcpp new <name> --template platform` serves <arch>-<name>, which `why platform` lists
        // with its provider and priority, in the platform and in a project selecting it; a
        // program builds for the row; a provider serving nothing is a warning of the platform's
        // build; a redefined built-in row fails the project's build naming it.
        const auto t = s::case_dir();
        const std::string arch(host_arch);
        auto r = s::mcpp({"new", "myos", "--template", "platform"}, t);
        expect(fatal(e2e::succeeded(r))) << "the skeleton was not made: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "mcpp why platform"))) << "the next step is not named: " << s::text(r);
        const s::project myos(t / "myos", {});
        r = myos.mcpp({"why", "platform"});
        expect(fatal(e2e::succeeded(r))) << "the skeleton is not read: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), std::format("serves +{}-myos +myos +priority 100", arch)))) << "the served row is not listed: " << s::text(r);
        s::project app(t / "app", {{"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[build]\nsources = [\"src/*.c\"]\nldflags = [\"-nostdlib\", \"-static\"]\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n[target.{}-myos]\nplatform = {{ path = \"../myos\" }}\n", arch)},
                                   {"src/main.c", "void _start(void) { for (;;) {} }\n"}});
        r = app.mcpp({"build", "--target", arch + "-myos"});
        expect(fatal(e2e::succeeded(r))) << "a program did not build for the row: " << s::text(r);
        r = app.mcpp({"why", "platform", "--target", arch + "-myos"});
        expect(fatal(e2e::succeeded(r))) << "the selected platform is not read: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), std::format("serves +{}-myos +myos +priority 100", arch)))) << "the project's platform is not listed: " << s::text(r);
        r = app.mcpp({"why", "platform", "--target", arch + "-myos", "--format", "json"});
        expect(fatal(e2e::succeeded(r))) << "no JSON: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), std::format(R"("identity": *"{}-myos")", arch)))) << "the JSON lacks the served identity: " << s::text(r);
        myos.write("mcpp.toml", myos.read("mcpp.toml") + "\n[[platform.provider]]\nname   = \"nothing\"\nserves = [\"riscv64-nosuch\"]\n");
        r = myos.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "a warning ended the platform's build: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "[[platform.provider]] 'nothing' serves no row"))) << "a provider serving nothing is not said: " << s::text(r);
        myos.write("mcpp.toml", myos.read("mcpp.toml") + "\n[[platform.define]]\ntriple = \"x86_64-linux-gnu\"\n");
        r = app.mcpp({"build", "--target", arch + "-myos"});
        expect(fatal(failed(r))) << "a redefined built-in row did not fail the build: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "'x86_64-linux-gnu' is a built-in row"))) << "the redefinition is not named: " << s::text(r);
    };

    "1057 a platform row takes nothing of the payloads host"_test[s::elf][s::llvm] = [] {
        // A row a platform defines (i386-toy32): its `march` and `link-emulation` are the row's
        // words of the compile and the ld.lld link; nothing of the payload's own target side
        // (libc++ headers, `lib/<host triple>`, the gcc runtime) reaches it; its program is
        // ELF32.
        const auto t = s::case_dir();
        s::project(t / "plat", {{"mcpp.toml", std::format(R"([package]
name    = "toy32-platform"
version = "0.1.0"

[platform]
toolchain = "llvm@{}"

[[platform.define]]
triple         = "i386-toy32"
clang-triple   = "i386-unknown-none-elf"
object-format  = "elf"
family         = "unix"
execution      = "toy32"
march          = "i386"
link-emulation = "elf_i386"

[[platform.provider]]
serves = ["i386-toy32"]

[platform.build]
cflags = ["-ffreestanding", "-fno-pic"]

[platform.link]
driver = "lld"
flags  = ["-e", "_start"]

[platform.layers]
"kernel-abi"       = false
"c-abi"            = false
"c++-abi"          = false
"compiler-runtime" = false
)", s::llvm_version())}});
        s::project app(t / "app", {{"mcpp.toml", "[package]\nname    = \"toy32\"\nversion = \"0.1.0\"\n\n[targets.toy32]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n[target.i386-toy32]\nplatform = { path = \"../plat\" }\n"},
                                   {"src/main.c", "_Static_assert(sizeof(void*) == 4, \"a 32-bit pointer\");\nvoid _start(void) { for (;;) {} }\n"}});
        auto r = app.mcpp({"build", "--target", "i386-toy32"});
        expect(fatal(e2e::succeeded(r))) << "the row did not build: " << s::text(r);
        r = app.mcpp({"why", "flags", "--target", "i386-toy32"});
        const auto flags = s::text(r);
        expect(fatal(e2e::succeeded(r))) << "why flags failed: " << flags;
        expect(fatal(s::has_line(flags, "^ *row +-march=i386 "))) << "the row's march is not the row's word: " << flags;
        expect(fatal(s::has_line(flags, "^ *row +-m elf_i386 "))) << "the row's emulation is not on the link: " << flags;
        const std::regex host_side{R"(include/c\+\+/v1|/lib/[a-z0-9_]+-unknown-linux-gnu|gcc-runtime)"}, compiler_line{"^ *compiler "};
        std::istringstream in{flags};
        for (std::string line; std::getline(in, line);)
            expect(fatal(!std::regex_search(line, host_side) || std::regex_search(line, compiler_line))) << "the payload's own target side reached a platform row: " << line << "\n" << flags;
        std::optional<fs::path> exe;
        for (const auto& f : s::find_files(app.at("target/i386-toy32"), "toy32"))
            if (f.parent_path().filename() == "bin") { exe = f; break; }
        expect(fatal(exe.has_value())) << "no program";
        const auto h = s::read_header(*exe);
        expect(fatal(h.kind == s::format::elf && !h.wide)) << "the program is not ELF32";
    };
    "1157 a bare metal row a platform defines is compiled for its clang triple"_test[s::elf][s::llvm] = [] {
        // A bare-metal row a platform defines with no machine description (`riscv64-none-toy`,
        // no `march`, no `link-emulation`): every compile is told the row's clang-triple, and
        // the build succeeds. Before, such a row resolved to no bare-metal description, its
        // compiles had no `--target`, and the C library's verification probe refused it.
        const auto t = s::case_dir();
        s::project(t / "plat", {{"mcpp.toml", std::format(R"([package]
name    = "toy-platform"
version = "0.1.0"

[platform]
toolchain = "llvm@{}"

[[platform.define]]
triple        = "riscv64-none-toy"
clang-triple  = "riscv64-unknown-elf"
object-format = "elf"
execution     = "toy"

[[platform.provider]]
serves = ["riscv64-none-toy"]

[platform.build]
cflags  = ["-fno-pic"]
ldflags = ["-nostdlib", "-Wl,-e,_start"]

[platform.layers]
"kernel-abi"       = false
"c-abi"            = false
"c++-abi"          = false
"compiler-runtime" = false
)", s::llvm_version())}});
        s::project app(t / "app", {{"mcpp.toml", "[package]\nname    = \"toy\"\nversion = \"0.1.0\"\n\n[targets.toy]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n[target.riscv64-none-toy]\nplatform = { path = \"../plat\" }\n"},
                                   {"src/main.c", "#ifndef __riscv\n#error not compiled for riscv\n#endif\nvoid _start(void) { for (;;) {} }\n"}});
        auto r = app.mcpp({"build", "--target", "riscv64-none-toy"});
        expect(fatal(e2e::succeeded(r))) << "the row did not build: " << s::text(r);
        r = app.mcpp({"why", "flags", "--target", "riscv64-none-toy"});
        expect(fatal(e2e::succeeded(r) && e2e::contains(s::text(r), "--target=riscv64-unknown-elf")))
            << "the row's clang-triple is not the compiles' target: " << s::text(r);
        std::optional<fs::path> exe;
        for (const auto& f : s::find_files(app.at("target/riscv64-none-toy"), "toy"))
            if (f.parent_path().filename() == "bin") { exe = f; break; }
        expect(fatal(exe.has_value())) << "no program";
        expect(fatal(s::read_header(*exe).kind == s::format::elf)) << "the program is not ELF";
    };
    "1106 the package index names the platform of a row"_test[s::elf][s::llvm][s::fresh_sandbox] = [] {
        // A row no table knows, `x86_64-toyos`, a `planned` row, `i686-linux-musl`, a row the
        // table holds with no platform and no provider here, `x86_64-freebsd`, and the host's
        // own row are listed in the `platform_rows` of a descriptor in the project's index: A
        // `--target x86_64-toyos` selects that platform with no statement of the project, and
        // the report says the index chose; E the planned row takes the platform that serves it;
        // F so does the row no built-in provider serves; G the host's row, which the table
        // answers, is not taken from the index; B a statement of the project stands over the
        // index; C two descriptors of one index listing the row are named, and the first is
        // taken; D without the column, offline, the row is unknown and the planned row is
        // refused, and the refusal says the index was not refreshed (mcpp#967).
        const auto platform = [](std::string_view name) {
            return std::format(R"([package]
namespace = "acme"
name      = "{0}"
version   = "0.1.0"

[platform]
toolchain = "llvm@{1}"

[[platform.define]]
triple        = "x86_64-toyos"
clang-triple  = "x86_64-unknown-linux-gnu"
object-format = "elf"
family        = "unix"
execution     = "linux"

[[platform.provider]]
serves = ["x86_64-toyos", "i686-linux-musl", "x86_64-freebsd"]

[platform.build]
cflags = ["-ffreestanding", "-fno-stack-protector", "-fno-pic", "-DTOY_NAME=\"{0}\""]

[platform.link]
driver = "compiler"

[platform.layers]
"c-abi" = false
"c++-abi" = false
"compiler-runtime" = false
"kernel-abi" = false
)", name, s::llvm_version());
        };
        const auto descriptor = [](std::string_view name, std::string_view rows) {
            return std::format(R"(package = {{
    spec = "1", namespace = "acme", name = "{0}",
    description = "platform column fixture", licenses = {{"MIT"}}, type = "package",
    mcpp = "mcpp.toml",
{1}    xpm = {{ linux = {{ ["0.1.0"] = {{ url = "u", sha256 = "0" }} }} }},
}}
)", name, rows);
        };
        const std::string rows = "    platform_rows = { \"x86_64-toyos\", \"i686-linux-musl\", \"x86_64-freebsd\", \"x86_64-linux-gnu\", \"aarch64-linux-gnu\" },\n";
        const auto t = s::case_dir();
        s::project app(t / "app", {{"mcpp.toml", R"([package]
name    = "toyapp"
version = "0.1.0"

[indices]
acme = { path = "local-index" }

[build]
sources = ["src/*.c"]
ldflags = ["-nostdlib", "-static", "-no-pie"]

[targets.toyapp]
kind = "bin"
main = "src/main.c"
)"},
                                   {"local-index/pkgs/t/toy.lua", descriptor("toy", rows)},
                                   {".mcpp/.xlings/data/xpkgs/acme.toy/0.1.0/mcpp.toml", platform("toy")},
                                   {".mcpp/.xlings/data/xpkgs/acme.toy2/0.1.0/mcpp.toml", platform("toy2")},
                                   {"src/main.c", "void _start(void) {\n#ifdef __x86_64__\n    __asm__ volatile(\"mov $60, %eax\\n mov $7, %edi\\n syscall\");\n#else\n    for (;;) {}\n#endif\n}\n"}});
        // A
        auto r = app.mcpp({"build", "--target", "x86_64-toyos"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "A: the row the index names did not build: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(Platform +toy 0\.1\.0 \(index\))"))) << "A: the report does not say the index chose the platform: " << s::text(r);
        // E
        // (selected, not linked: the fixture's platform supplies no i686 run-time)
        r = app.mcpp({"build", "--target", "i686-linux-musl"}, inherited);
        expect(fatal(s::lacks(s::text(r), "not yet supported"))) << "E: the planned row the index names was refused: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(Platform +toy 0\.1\.0 \(index)"))) << "E: the planned row did not take the index's platform: " << s::text(r);
        // F
        r = app.mcpp({"build", "--target", "x86_64-freebsd"}, inherited);
        expect(fatal(s::lacks(s::text(r), "cannot be built on this host"))) << "F: the row no provider serves was refused: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(Platform +toy 0\.1\.0 \(index)"))) << "F: the row no provider serves did not take the index's platform: " << s::text(r);
        // G
        r = app.mcpp({"build"}, inherited);
        expect(fatal(s::lacks(s::text(r), "(index"))) << "G: the host's row was taken from the index: " << s::text(r);
        // B
        const auto plain = app.read("mcpp.toml");
        app.write("mcpp.toml", plain + "\n[target.x86_64-toyos]\nplatform = \"acme.toy2@0.1.0\"\n");
        app.write("local-index/pkgs/t/toy2.lua", descriptor("toy2", ""));
        r = app.mcpp({"build", "--target", "x86_64-toyos"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "B: the stated platform did not build: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(Platform +toy2 0\.1\.0)"))) << "B: the index stood over the project's statement: " << s::text(r);
        app.write("mcpp.toml", plain);
        // C
        app.write("local-index/pkgs/t/toy2.lua", descriptor("toy2", rows));
        fs::remove_all(app.at("target"));
        r = app.mcpp({"build", "--target", "x86_64-toyos"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "C: the build with two claims failed: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "lists acme.toy, acme.toy2 for x86_64-toyos"))) << "C: the two claims are not named: " << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(Platform +toy 0\.1\.0)"))) << "C: the first claim was not taken: " << s::text(r);
        // D, offline: a miss of the column is an index miss (mcpp#967), and a refresh would bring
        // the shared index, whose openkal-platform lists the planned row.
        app.write("local-index/pkgs/t/toy.lua", descriptor("toy", ""));
        app.write("local-index/pkgs/t/toy2.lua", descriptor("toy2", ""));
        s::options offline = inherited;
        offline.env.emplace_back("MCPP_OFFLINE", "1");
        r = app.mcpp({"build", "--target", "x86_64-toyos"}, offline);
        expect(fatal(e2e::contains(s::text(r), "unknown target 'x86_64-toyos'"))) << "D: without the column the row was known: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "lists no platform for it, and was not refreshed (offline mode)"))) << "D: the refusal does not say the index was not refreshed: " << s::text(r);
        r = app.mcpp({"build", "--target", "i686-linux-musl"}, offline);
        expect(fatal(e2e::contains(s::text(r), "registered but not yet supported (planned)"))) << "D: without the column the planned row was built: " << s::text(r);
    };

    "1135 a platform's statement this build cannot honour is refused naming it"_test[s::gcc][s::elf] = [] {
        // A platform of the host's own row, used through `[target.<triple>] platform`: A its link
        // driver ld.lld, which the gcc toolchain does not carry; B a seal tool neither the graph
        // builds nor this machine has, and the project's `[target.<sel>.tools]` naming one, after
        // which the build seals with it; C a plugin stating a directive of a package's build
        // (`mcpp:cfg=`) in its platform phase. Each refusal names the platform and the remedy.
        const auto t = s::case_dir();
        const auto triple = std::format("{}-linux-gnu", host_arch);
        const auto platform = [&](std::string_view name, std::string_view rest) {
            s::project(t / name, {{"mcpp.toml", std::format("[package]\nname = \"{}-platform\"\nversion = \"0.1.0\"\n\n"
                                                             "[platform]\ntargets = [\"{}\"]\n{}", name, triple, rest)}});
        };
        const auto app = [&](std::string_view name, std::string_view extra = {}) {
            return s::project(t / "app", {{"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n"
                                                                    "[target.{}]\nplatform = {{ path = \"../{}\" }}\n{}", triple, name, extra)},
                                          {"src/main.cpp", "int main() { return 0; }\n"}});
        };

        // A
        platform("lld", "\n[platform.link]\ndriver = \"lld\"\n");
        auto r = app("lld").mcpp({"build"});
        expect(fatal(failed(r))) << "A: a platform linking with ld.lld built with a toolchain that has none\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "links " + triple + " with ld.lld itself (platform)"))) << "A: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "the toolchain has no ld.lld"))) << "A: " << s::text(r);

        // B
        platform("absent", "\n[platform.link]\nseal = [[\"mcpp-e2e-absent-sealer\", \"{}\"]]\n");
        r = app("absent").mcpp({"build"});
        expect(fatal(failed(r))) << "B: a seal tool nothing provides was not refused\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "with `mcpp-e2e-absent-sealer`, and it is neither built by the graph nor found on this machine")))
            << "B: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "[target.'cfg(platform = \"absent\")'.tools]"))) << "B: the refusal does not show the table to write\n" << s::text(r);
        r = app("absent", "\n[target.'cfg(platform = \"absent\")'.tools]\nmcpp-e2e-absent-sealer = { program = \"true\" }\n").mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "B: the tool the project names did not serve the platform\n" << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(tools +mcpp-e2e-absent-sealer \(true \(program\), mcpp\.toml:[0-9]+\))"))) << "B: the report does not name the tool and its statement\n" << s::text(r);

        // C
        platform("phase", "plugin  = \"build.mcpp\"\n");
        s::project(t / "phase", {{"build.mcpp", "import mcpp;\nint main() { mcpp::define(\"FROM_PLATFORM\"); return 0; }\n"}});
        r = app("phase").mcpp({"build"});
        expect(fatal(failed(r))) << "C: a package directive in a platform phase was taken\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "build.mcpp stated `mcpp:cfg=` in its platform phase"))) << "C: " << s::text(r);
    };

    "1226 a platform's seal takes the toolchain's program by its role"_test[s::elf][s::llvm][s::gcc] = [] {
        // SPEC-013 §9.3 v1.24, design 2027-01-01 §7.4 and V6. A platform whose data states `{tool:llvm-objcopy}` and
        // one whose program states the same step by the path it computes build the same bytes; B a name that is no
        // role is refused naming the roles; C a program of the LLVM family under a GCC toolchain is refused naming
        // it, before anything is linked.
        const auto t = s::case_dir();
        const auto triple = std::format("{}-linux-gnu", host_arch);
        const auto platform = [&](std::string_view dir, std::string_view rest) {
            s::project(t / dir, {{"mcpp.toml", std::format("[package]\nname = \"sealed-platform\"\nversion = \"0.1.0\"\n\n"
                                                            "[platform]\ntargets = [\"{}\"]\n{}", triple, rest)}});
        };
        const auto app = [&](std::string_view dir) {
            return s::project(t / "app", {{"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n"
                                                                    "[target.{}]\nplatform = {{ path = \"../{}\" }}\n", triple, dir)},
                                          {"src/main.cpp", "int main() { return 0; }\n"}});
        };
        const auto llvm = std::format("toolchain = \"llvm@{}\"\n", s::llvm_version());
        const auto built = [&](std::string_view dir) {
            const auto r = app(dir).mcpp({"build", "--release"});
            expect(fatal(e2e::succeeded(r))) << "A: " << dir << ": " << s::text(r);
            const auto programs = s::glob(t / "app" / "target", "*/release/bin/app");
            expect(fatal(!programs.empty())) << "A: no program: " << s::text(r);
            return s::read_file(programs.front());
        };

        // A
        platform("data", llvm + "\n[platform.link]\nseal = [[\"{tool:llvm-objcopy}\", \"--add-section=.mcppseal=/dev/null\", \"{}\"]]\n");
        platform("program", llvm + "plugin = \"build.mcpp\"\n");
        s::project(t / "program", {{"build.mcpp", R"(#include <string>
import mcpp;
int main() {
    const std::string objcopy = std::string(mcpp::toolchain_dir()) + "/bin/llvm-objcopy";
    for (const char* word : {objcopy.c_str(), "--add-section=.mcppseal=/dev/null", "{}"}) mcpp::seal(0, word);
}
)"}});
        const auto from_data = built("data");
        expect(fatal(e2e::contains(from_data, ".mcppseal"))) << "A: the step stated as data did not run";
        const auto from_program = built("program");
        expect(fatal(from_data == from_program))
            << "A: the program sealed by data and the one sealed by the platform's program differ: " << from_data.size()
            << " and " << from_program.size() << " bytes";

        // B
        platform("role", "\n[platform.link]\nseal = [[\"{tool:patchelf}\", \"{}\"]]\n");
        auto r = app("role").mcpp({"build"});
        expect(fatal(failed(r))) << "B: a name that is no role was taken\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "'{tool:patchelf}' names no tool of a toolchain; the roles of {tool:<role>} are cc, cxx,")))
            << "B: " << s::text(r);

        // C
        platform("family", "\n[platform.link]\nseal = [[\"{tool:llvm-objcopy}\", \"{}\"]]\n");
        r = app("family").mcpp({"build"});
        expect(fatal(failed(r))) << "C: a program the toolchain does not have was not refused\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "seals with {tool:llvm-objcopy} (platform), and the toolchain")
                     || e2e::contains(s::text(r), "has no such program")))
            << "C: " << s::text(r);
    };

    "1227 a platform's program runs only in the phases the platform states"_test[s::elf][s::gcc] = [] {
        // SPEC-013 §12.1 v1.24. A with `plugin_phases = ["pack"]` an ordinary build neither compiles nor runs the
        // platform package's program, and `mcpp pack` runs it; B without the key it runs in every build; C a phase
        // no preparation has is refused naming the phases, and the key without `plugin` is refused; D the tools the
        // program asks for are built where it runs, and not by an ordinary build.
        const auto t = s::case_dir();
        const auto triple = std::format("{}-linux-gnu", host_arch);
        const auto platform = [&](std::string_view rest) {
            s::project(t / "plat", {{"mcpp.toml", std::format("[package]\nname = \"phases-platform\"\nversion = \"0.1.0\"\n\n"
                                                              "[platform]\ntargets = [\"{}\"]\n{}", triple, rest)},
                                    {"build.mcpp", "import mcpp;\nint main() { mcpp::cxxflag(\"-DFROM_PHASES=1\"); }\n"}});
        };
        s::project app(t / "app", {{"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n"
                                                             "[target.{}]\nplatform = {{ path = \"../plat\" }}\n", triple)},
                                   {"src/main.cpp", "int main() { return 0; }\n"}});
        const auto ran = [](const e2e::outcome& r) {
            return s::has_line(s::text(r), R"(build\.mcpp +([a-z]+\.)?phases-platform .*ran)");
        };

        // A
        platform("plugin = \"build.mcpp\"\nplugin_phases = [\"pack\"]\n");
        auto r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "A: build: " << s::text(r);
        expect(fatal(!ran(r))) << "A: an ordinary build ran the platform's program: " << s::text(r);
        for (auto const& record : s::glob(app.at("target"), ".build-mcpp/host/*/programs.json"))
            expect(fatal(!e2e::contains(s::read_file(record), "phases-platform"))) << "A: the program was compiled: " << s::read_file(record);
        r = app.mcpp({"pack"});
        expect(fatal(e2e::succeeded(r))) << "A: pack: " << s::text(r);
        expect(fatal(ran(r))) << "A: mcpp pack did not run the platform's program: " << s::text(r);

        // B
        platform("plugin = \"build.mcpp\"\n");
        app.remove("target");
        r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r) && ran(r))) << "B: without the key the program runs in every build: " << s::text(r);

        // C
        platform("plugin = \"build.mcpp\"\nplugin_phases = [\"install\"]\n");
        r = app.mcpp({"build"});
        expect(fatal(failed(r))) << "C: an unknown phase was taken\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "'install' is not a phase of a platform's program; the phases are build, pack")))
            << "C: " << s::text(r);
        platform("plugin_phases = [\"pack\"]\n");
        r = app.mcpp({"build"});
        expect(fatal(failed(r))) << "C: the key without `plugin` was taken\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "states no `plugin`"))) << "C: " << s::text(r);

        // D
        s::project(t / "tool", {{"mcpp.toml", "[package]\nname = \"phasetool\"\nversion = \"0.1.0\"\n"
                                              "[targets.phasetool]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
                                // The store of built tools is keyed by content: this case's own is in it once.
                                {"src/main.cpp", std::format("// {}\nint main() {{ return 0; }}\n", t.filename().string())}});
        const auto built = [](const e2e::outcome& r) { return e2e::contains(s::text(r), "host tool phasetool:phasetool"); };
        platform("plugin = \"build.mcpp\"\nplugin_phases = [\"pack\"]\n\n"
                 "[build-dependencies]\nphasetool = { path = \"../tool\", tools = [\"phasetool\"] }\n");
        r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "D: build: " << s::text(r);
        expect(fatal(!built(r))) << "D: an ordinary build built a tool of a program it does not run: " << s::text(r);
        r = app.mcpp({"pack"});
        expect(fatal(e2e::succeeded(r) && built(r))) << "D: mcpp pack did not build the program's tool: " << s::text(r);
    };

    "1231 a tool's published program is not taken on a host that builds its tools"_test[s::elf][s::gcc] = [] {
        // SPEC-013 §4.3 v1.24. `published` names the finished program of a tool for a host that starts images itself;
        // no such host is here, so A the tool is built from its package, from the platform's statement and from the
        // project's, and the published payload, which no index has, is never asked for; B the key outside `tools` and
        // C a value that is no payload are refused.
        const auto t = s::case_dir();
        const auto triple = std::format("{}-linux-gnu", host_arch);
        const std::string published = "published = \"xim:published-probe-of-no-index@0.0.1\"";
        s::project(t / "tool", {{"mcpp.toml", "[package]\nname = \"probe\"\nversion = \"0.1.0\"\n\n"
                                              "[targets.probe]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
                                {"src/main.cpp", "int main(int argc, char**) { return argc == 2 ? 0 : 1; }\n"}});
        const auto platform = [&](std::string_view rest) {
            s::project(t / "plat", {{"mcpp.toml", std::format("[package]\nname = \"published-platform\"\nversion = \"0.1.0\"\n\n"
                                                              "[platform]\ntargets = [\"{}\"]\n{}", triple, rest)}});
        };
        const auto app = [&](std::string_view rest) {
            return s::project(t / "app", {{"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n"
                                                                    "[target.{}]\nplatform = {{ path = \"../plat\" }}\n{}", triple, rest)},
                                          {"src/main.cpp", "int main() { return 0; }\n"}});
        };
        const auto seal = std::string("[platform.link]\nseal = [[\"probe\", \"{}\"]]\n");

        // A
        platform(std::format("[platform.tools]\nprobe = {{ path = \"../tool\", {} }}\n", published) + seal);
        auto r = app("").mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "A: the platform's tool: " << s::text(r);
        expect(fatal(s::lacks(s::text(r), "published-probe-of-no-index"))) << "A: the published payload was asked for: " << s::text(r);
        platform(seal);
        app("").remove("target");
        r = app(std::format("\n[target.{}.tools]\nprobe = {{ path = \"../tool\", {} }}\n", triple, published)).mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "A: the project's tool: " << s::text(r);
        expect(fatal(s::lacks(s::text(r), "published-probe-of-no-index"))) << "A: " << s::text(r);

        // B
        platform(std::format("[platform.layers]\nc-abi = {{ path = \"../tool\", {} }}\n", published));
        r = app("").mcpp({"build"});
        expect(fatal(failed(r))) << "B: `published` was taken in layers\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "is accepted in `tools` only"))) << "B: " << s::text(r);

        // C
        platform("[platform.tools]\nprobe = { path = \"../tool\", published = \"probe\" }\n");
        r = app("").mcpp({"build"});
        expect(fatal(failed(r))) << "C: a value that is no payload was taken\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "must be an ecosystem payload"))) << "C: " << s::text(r);
    };
    "1235 a starter beside the image starts it where the environment takes openkal first"_test[s::elf][s::llvm] = [] {
        // SPEC-013 §4.3: where the environment's order begins with openkal and the host does not start images itself,
        // each program's image has the POSIX launcher of `mcpp pack` beside it. A the starter is a product, may be
        // executed, holds no path of the project and starts the image by `okrun` on PATH, also through a link; B a
        // build that states the image's target has it too; C without the declaration none is made, and the one
        // placed before goes; D a runner stated as a path gets none, and the build says so.
        auto app = s::project::scaffold("app");
        const fs::path home = s::case_dir() / "xlings-home", bin = s::case_dir() / "path";
        fs::create_directories(home);
        fs::create_directories(bin);
        const s::options here{.env = {{"XLINGS_HOME", home.string()}, {"XLINGS_ACTIVE_SUBOS", std::nullopt}}};
        const std::string order = "[subos]\nplatforms = [\"openkal\", \"host\"]\n";
        const std::string arch{host_arch}, target = arch + "-openkal";
        app.write("xlings.toml", order);
        // A
        auto r = app.mcpp({"build"}, here);
        expect(fatal(e2e::succeeded(r))) << "A: " << s::text(r);
        const auto placed = s::glob(app.at("target"), target + "/*/bin/app");
        expect(fatal(placed.size() == 1)) << "A: no starter beside the image: " << s::text(r);
        const auto starter = placed.front();
        const auto image = starter.parent_path() / "app.oke";
        expect(fatal(fs::is_regular_file(image))) << "A: no image: " << s::text(r);
        expect(fatal((fs::status(starter).permissions() & fs::perms::owner_exec) != fs::perms::none)) << "A: not executable";
        const auto words = s::read_file(starter);
        expect(words.starts_with("#!/bin/sh\n")) << "A: " << words;
        expect(s::lacks(words, app.dir().string())) << "A: a path of the project: " << words;
        expect(s::lacks(words, ".build")) << "A: a path of the build: " << words;
        const auto records = s::glob(app.at("target"), ".build/*/products.json");
        expect(fatal(!records.empty())) << "A: no record of products";
        // The record names what a product directory holds: `dirs.bin.made`.
        expect(std::ranges::any_of(records, [](const fs::path& f) {
            const auto made = s::json(s::read_file(f))["dirs"]["bin"]["made"];
            return std::ranges::find(made, "app") != made.end();
        })) << "A: the starter is no product";
        s::write_executable(bin / "okrun", "#!/bin/sh\nfor a in \"$@\"; do printf '[%s]' \"$a\"; done\n");
        const auto link = s::case_dir() / "linked";
        fs::create_symlink(starter, link);
        auto ran = s::run(link, {"x y"}, s::case_dir(), {{"PATH", bin.string() + ":" + s::env("PATH").value_or("/usr/bin:/bin")}});
        expect(fatal(e2e::succeeded(ran))) << "A: the starter: " << s::text(ran);
        expect(e2e::contains(ran.out, "[--argv0=" + link.string() + "][" + fs::canonical(image).string() + "][x y]"))
            << "A: " << ran.out;
        // B
        r = app.mcpp({"build", "--target", target}, here);
        expect(fatal(e2e::succeeded(r))) << "B: " << s::text(r);
        expect(fs::is_regular_file(starter)) << "B: the stated target has no starter: " << s::text(r);
        // C
        app.remove("xlings.toml");
        r = app.mcpp({"build", "--target", target}, here);
        expect(fatal(e2e::succeeded(r))) << "C: " << s::text(r);
        expect(fs::is_regular_file(image)) << "C: no image: " << s::text(r);
        expect(!fs::exists(starter)) << "C: a starter without the declaration: " << s::text(r);
        // D
        app.write("xlings.toml", order);
        std::string upper = arch;
        for (auto& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        auto stated = here;
        stated.env.emplace_back("MCPP_TARGET_" + upper + "_OPENKAL_RUNNER", "/usr/bin/env {}");
        e2e::expect_diagnostic("no starter is written beside the images");
        r = app.mcpp({"build"}, stated);
        expect(fatal(e2e::succeeded(r))) << "D: " << s::text(r);
        expect(!fs::exists(starter)) << "D: a starter holds a path: " << s::text(r);
        expect(e2e::contains(s::text(r), "the runner is stated as a path (/usr/bin/env)")) << "D: " << s::text(r);
    };

    "1236 a package of openkal alone is found by a build program, which starts its image"_test[s::elf][s::llvm] = [] {
        // xpkg §4.10: a release of a recipe whose only table is `xpm.openkal` is placed in `<version>+openkal`. A a
        // project on this machine declares that package alone in `[xlings.dependencies]`; its build program is told
        // that directory and the words that start the package's program, the runner's and the image, and starts it
        // with them (protocol 25, SPEC-007 R6.9).
        const auto tmp = s::case_dir();
        const std::string target = std::string(host_arch) + "-openkal";
        s::project image(tmp / "okonly", {{"mcpp.toml", "[package]\nname    = \"okonly\"\nversion = \"0.1.0\"\n"},
                                          {"src/main.cpp", "#include <cstdio>\nint main() { std::puts(\"okonly ran\"); }\n"}});
        auto r = image.mcpp({"build", "--target", target});
        expect(fatal(e2e::succeeded(r))) << "the image: " << s::text(r);
        const auto built = s::glob(image.at("target"), target + "/*/bin/okonly.oke");
        expect(fatal(built.size() == 1)) << "the image: " << s::text(r);

        s::project app(tmp / "app", {
            {"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n"
                          "[xlings.dependencies]\n\"xim:okonly\" = \"1.0.0\"\n"},
            {"src/main.cpp", "int main() { return 0; }\n"},
            {"build.mcpp", R"(import std;
import mcpp;
int main() {
    const std::string report = std::string(mcpp::manifest_dir()) + "/report.txt";
    std::string start;
    {
        std::ofstream out(report);
        out << "dir " << mcpp::xpkg_dir("okonly") << "\n";
        for (const char* word : mcpp::xpkg_command("okonly", "okonly")) {
            out << "word " << word << "\n";
            start += "'" + std::string(word) + "' ";
        }
        out << "none " << mcpp::xpkg_command("xim", "okonly", "absent").size() << "\n";
    }
    if (start.empty()) return 1;
    return std::system((start + ">> '" + report + "' 2>&1").c_str()) == 0 ? 0 : 1;
}
)"}});
        // An install hook sees the project's directory and the home, and nothing else of this case (xlings 2027.1):
        // what the recipe copies lies in the project.
        std::filesystem::copy_file(built.front(), app.at("okonly.oke"));
        s::add_to_index(s::case_home(s::home::inherited), "okonly", std::format(R"(package = {{
    spec = "2",
    name = "okonly",
    description = "a program published for openkal alone",
    licenses = {{"MIT"}},
    type = "package",
    archs = {{"x86_64", "aarch64"}},
    programs = {{"okonly"}},
    xvm_enable = true,
    xpm = {{ openkal = {{ ["1.0.0"] = {{}} }} }},
}}

import("xim.libxpkg.pkginfo")
import("xim.libxpkg.xvm")

function install()
    os.mkdir(path.join(pkginfo.install_dir(), "bin"))
    os.cp("{}", path.join(pkginfo.install_dir(), "bin", "okonly.oke"))
    return os.isfile(path.join(pkginfo.install_dir(), "bin", "okonly.oke"))
end

function config()
    xvm.add("okonly", {{ file = "bin/okonly.oke", format = "ok" }})
    return true
end

function uninstall()
    xvm.remove("okonly")
    return true
end
)", app.at("okonly.oke").generic_string()));
        const s::options here{.where = s::home::inherited};
        r = app.mcpp({"build"}, here);
        expect(fatal(e2e::succeeded(r))) << "A: " << s::text(r) << (app.exists("report.txt") ? app.read("report.txt") : "");
        const auto report = app.read("report.txt");
        expect(e2e::contains(report, "xim-x-okonly/1.0.0+openkal\n")) << "A: the directory: " << report;
        expect(e2e::contains(report, "okrun\nword ")) << "A: the runner's word: " << report;
        expect(e2e::contains(report, "1.0.0+openkal/bin/okonly.oke\n")) << "A: the words: " << report;
        expect(e2e::contains(report, "none 0\n")) << "A: a program the package has not: " << report;
        expect(e2e::contains(report, "okonly ran")) << "A: the image: " << report;
    };

}};

}  // namespace
