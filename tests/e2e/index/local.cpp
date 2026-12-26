// A project's local path index and a home's own index: namespace-aware file names, the name a
// cached dependency is reported by, a payload directory without its payload filled, a
// custom namespace filed under a non-canonical file name (formerly tests/e2e/52, 53, 60, 76), and
// what a fetch says on a terminal and when its download is slow.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

using env_list = std::vector<std::pair<std::string, std::optional<std::string>>>;

bool failed(const e2e::outcome& r) { return r.started && r.status != 0; }

// The home of the case over the machine's payloads (_inherit_toolchain.sh), with `more` set.
s::options inherited(env_list more = {}) { return {.where = s::home::inherited, .env = std::move(more)}; }

// A command of the case once its home reuses the stand-in.
s::options reused(env_list more = {}) {
    more.push_back(s::reusing);
    return inherited(std::move(more));
}

std::string lua_package(std::string_view name, std::string_view version, std::string_view description, std::string_view mcpp_segment) {
    return std::format(R"(package = {{
    spec = "1",
    namespace = "compat",
    name = "{0}",
    description = "{2}",
    licenses = {{"MIT"}},
    type = "package",
    xpm = {{
        linux = {{
            ["{1}"] = {{
                url = "https://example.invalid/{0}-{1}.tar.gz",
                sha256 = "0000000000000000000000000000000000000000000000000000000000000000",
            }},
        }},
    }},{3}
}}
)", name, version, description, mcpp_segment);
}

std::string c_lib_segment(std::string_view source, std::string_view target) {
    return std::format(R"(
    mcpp = {{
        language = "c++23",
        import_std = false,
        sources = {{ "{}" }},
        targets = {{ ["{}"] = {{ kind = "lib" }} }},
        deps = {{}},
    }},)", source, target);
}

// `demo.dep` of a path index: no archive, its install hook writes the source of `dep_value()`.
std::string hooked_package(std::string_view version, int value) {
    return std::format(R"(package = {{
    spec = "1", namespace = "demo", name = "dep", description = "a package of a path index", licenses = {{"MIT"}}, type = "package",
    xpm = {{ linux = {{ ["{0}"] = {{}} }}, macosx = {{ ["{0}"] = {{}} }}, windows = {{ ["{0}"] = {{}} }} }},
    mcpp = {{ language = "c++23", import_std = false, sources = {{ "src/*.c" }}, targets = {{ ["dep"] = {{ kind = "lib" }} }}, deps = {{}} }},
}}
import("xim.libxpkg.pkginfo")
function install()
    local dir = path.join(pkginfo.install_dir(), "src")
    os.mkdir(dir)
    io.writefile(path.join(dir, "value.c"), "int dep_value(void) {{ return {1}; }}\n")
    return true
end
)", version, value);
}

// A package that uses `demo.dep` of the index at `path`, relative to its manifest, and prints the value.
std::string uses_dep(std::string_view name, std::string_view path, std::string_view version) {
    return std::format("[package]\nname = \"{0}\"\nversion = \"0.1.0\"\n\n[targets.{0}]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n"
                       "[indices]\ndemo = {{ path = \"{1}\" }}\n\n[dependencies.demo]\ndep = \"{2}\"\n", name, path, version);
}
constexpr std::string_view prints_dep = "#include <cstdio>\nextern \"C\" int dep_value(void);\n"
                                        "int main() { std::printf(\"dep=%d\\n\", dep_value()); }\n";

E2E local{"local", s::home_fixture, [] {
    "a host tool finds a dependency in the index its manifest places relative to itself"_test[s::gcc][s::fresh_sandbox] = [] {
        // A host tool's sub-build writes into a directory of its own. It registered the index there,
        // with `../idx` relative to that directory, and opened the provider for the package's
        // directory, so the tool's dependency was looked for in the published index.
        const auto tmp = s::case_dir();
        s::project index(tmp / "idx", {{"pkgs/d/demo.dep.lua", hooked_package("1.0.0", 7)}});
        s::project tool(tmp / "tool", {
            {"mcpp.toml", uses_dep("tool", "../idx", "1.0.0")},
            {"src/main.cpp", "#include <cstdio>\nextern \"C\" int dep_value(void);\n"
                             "int main(int, char** v) {\n    FILE* f = std::fopen(v[1], \"w\");\n"
                             "    std::fprintf(f, \"int generated() { return %d; }\\n\", dep_value());\n    return std::fclose(f);\n}\n"}});
        s::project app(tmp / "app", {
            {"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ndemo = { path = \"../idx\" }\n\n"
                          "[build-dependencies]\ntool = { path = \"../tool\", tools = [\"tool\"] }\n"},
            {"build.mcpp", "#include <cstdlib>\n#include <string>\nimport mcpp;\nint main() {\n"
                           "    const std::string out = std::string(mcpp::out_dir()) + \"/gen.cpp\";\n"
                           "    const std::string cmd = std::string(\"\\\"\") + mcpp::dep_bin(\"tool\", \"tool\") + \"\\\" \\\"\" + out + \"\\\"\";\n"
                           "    if (std::system(cmd.c_str()) != 0) return 1;\n    mcpp::generated(out.c_str());\n}\n"},
            {"src/main.cpp", "#include <cstdio>\nint generated();\nint main() { std::printf(\"tool=%d\\n\", generated()); }\n"}});
        auto r = app.mcpp({"run"}, inherited());
        expect(fatal(e2e::succeeded(r))) << "the host tool was not built\n" << s::text(r);
        expect(e2e::contains(r.out, "tool=7")) << s::text(r);
        // The tool package's directory is not written (for a version dependency it is the store's
        // copy), and what the tool was built from stays beside its sub-build's `.mcpp/`.
        expect(!fs::exists(tool.at(".mcpp"))) << "the tool package's directory was written";
        std::error_code ec;
        bool kept = false;
        const auto builds = s::case_home(s::home::inherited) / "build-cache/v1/tool/.build";
        for (auto const& entry : fs::recursive_directory_iterator(builds, ec)) kept |= entry.path().filename() == "value.c";
        expect(kept) << "the package the tool was built from was removed with its sub-build";
    };

    "an index whose path changed is read where it is now"_test[s::gcc][s::fresh_sandbox] = [] {
        // The project's link to the index stayed on the first directory, whose `pkgs/` satisfied the
        // check, and the provider answered from it.
        const auto tmp = s::case_dir();
        s::project first(tmp / "a", {{"pkgs/d/demo.dep.lua", hooked_package("1.0.0", 1)}});
        s::project second(tmp / "b", {{"pkgs/d/demo.dep.lua", hooked_package("2.0.0", 2)}});
        s::project app(tmp / "app", {{"mcpp.toml", uses_dep("app", "../a", "1.0.0")}, {"src/main.cpp", prints_dep}});
        auto r = app.mcpp({"run"}, inherited());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.out, "dep=1")) << s::text(r);
        app.write("mcpp.toml", uses_dep("app", "../b", "2.0.0"));
        r = app.mcpp({"run"}, inherited());
        expect(fatal(e2e::succeeded(r))) << "the index was not read where the manifest places it now\n" << s::text(r);
        expect(e2e::contains(r.out, "dep=2")) << s::text(r);
        expect(fs::is_regular_file(first.at("pkgs/d/demo.dep.lua"))) << "what the old link led to was removed";
    };

    "a tool entry that names its index leaves the project's declaration readable"_test[s::gcc][s::fresh_sandbox] = [] {
        // The generated xlings.toml stated the index on the version (`= "xim:1.0.0"`), which makes the
        // whole file unreadable: the provider knew none of the project's indexes, and answered that no
        // index has demo.dep. The entry is provided on request, so the case installs nothing by it.
        const auto tmp = s::case_dir();
        s::project index(tmp / "idx", {{"pkgs/d/demo.dep.lua", hooked_package("1.0.0", 7)}});
        const auto tool = "\n[xlings.workspace]\n\"xim:mcpp-e2e-absent\" = { version = \"1.0.0\", provision = \"on-request\" }\n";
        s::project app(tmp / "app", {{"mcpp.toml", uses_dep("app", "../idx", "1.0.0") + tool}, {"src/main.cpp", prints_dep}});
        auto r = app.mcpp({"run"}, inherited());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.out, "dep=7")) << s::text(r);
    };

    "52 local path namespaced index"_test[s::gcc][s::fresh_sandbox] = [] {
        // A local path index finds pkgs/c/compat.cfg.lua; the project builds and runs. A clean
        // project installs it through the NDJSON interface with the qualified name
        // compat:compat.cfg@1.0.0, refreshing no builtin index and writing no xim index.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        // A real runtime contract for the reused stand-in's home to hold: the user's, which the case's
        // home names as an upstream; the case's own subos holds one only after an install.
        const auto seed = s::shared_home() / "registry/subos/default/.xlings.json";
        expect(fatal(fs::is_regular_file(seed))) << "the shared home has no default SubOS runtime contract";
        s::project index(tmp / "local-index", {{"pkgs/c/compat.cfg.lua", lua_package("compat.cfg", "1.0.0", "Namespaced local path index package", c_lib_segment("src/*.c", "cfg"))}});
        const auto indices = std::format("[indices]\ncompat = {{ path = \"{}\" }}\n\n[dependencies.compat]\ncfg = \"1.0.0\"\n", index.dir().generic_string());
        s::project app(tmp / "project/app", {
            {".mcpp/.xlings/data/xpkgs/compat.cfg/1.0.0/src/cfg.c", "int cfg_value(void) {\n    return 42;\n}\n"},
            {"src/main.cpp", "extern \"C\" int cfg_value(void);\nint main() {\n    return cfg_value() == 42 ? 0 : 1;\n}\n"},
            {"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n" + indices + "\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}});
        auto r = app.mcpp({"build"}, inherited());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        r = app.mcpp({"run"}, inherited());
        expect(fatal(e2e::succeeded(r))) << s::text(r);

        const auto fake_registry = tmp / "fake-registry";
        s::project(fake_registry / "data", {{"xim-pkgindex/pkgs/p/python.lua", R"(package = {
    spec = "1",
    name = "python",
    xpm = {
        linux = {
            ["3"] = {
                url = "https://example.invalid/python.tar.gz",
                sha256 = "0000000000000000000000000000000000000000000000000000000000000000",
            },
        },
    },
}
)"}});
        if (fs::is_directory(s::shared_home() / "registry/data/xpkgs"))
            fs::create_directory_symlink(s::shared_home() / "registry/data/xpkgs", fake_registry / "data/xpkgs");
        const std::string_view stand_in = R"SH(set -e
if [[ "${1:-}" == "update" || ( "${1:-}" == "interface" && "${2:-}" == "update_packages" ) ]]; then
    printf 'update\n' > "${FAKE_XLINGS_UPDATE_LOG:?}"
    exit 0
fi
if [[ "${1:-}" == "interface" && "${2:-}" == "install_packages" ]]; then
    while [[ $# -gt 0 ]]; do
        if [[ "$1" == "--args" ]]; then
            printf '%s\n' "$2" > "${FAKE_XLINGS_LOG:?}"
            break
        fi
        shift
    done
    if grep -q '"name": "xim"' "${XLINGS_PROJECT_DIR:?}/.xlings.json"; then
        echo "official xim index must NOT be injected into project .xlings.json" >&2
        cat "${XLINGS_PROJECT_DIR:?}/.xlings.json" >&2 2>/dev/null || true
        exit 24
    fi
    if [[ ! -d "${XLINGS_PROJECT_DIR:?}/.xlings/data/compat/pkgs" \
       && ! -d "${XLINGS_PROJECT_DIR:?}/data/compat/pkgs" ]]; then
        echo "missing project local path index link" >&2
        find "${XLINGS_PROJECT_DIR:?}" -maxdepth 4 -type d -print >&2 2>/dev/null || true
        exit 23
    fi
    install_root="${XLINGS_PROJECT_DIR:?}/.xlings/data/xpkgs/compat-x-compat.cfg/1.0.0"
    mkdir -p "$install_root/src"
    cat > "$install_root/src/cfg.c" <<'SRC'
int cfg_value(void) {
    return 42;
}
SRC
    printf '{"kind":"data","dataKind":"download_progress","payload":{"elapsedSec":0.1,"files":[{"name":"compat:compat.cfg@1.0.0","downloadedBytes":0,"totalBytes":0,"started":true,"finished":false}]}}\n'
    printf '{"kind":"data","dataKind":"download_progress","payload":{"elapsedSec":0.3,"files":[{"name":"compat:compat.cfg@1.0.0","downloadedBytes":1024,"totalBytes":1024,"started":true,"finished":true}]}}\n'
    printf '{"kind":"result","exitCode":0}\n'
    exit 0
fi
if [[ "${1:-}" == "install" ]]; then
    printf '%s\n' "$*" > "${FAKE_XLINGS_DIRECT_LOG:?}"
    exit 0
fi
exit 0
)SH";
        s::project(fake_registry / "subos/default", {{".xlings.json", s::read_file(seed)}});
        s::reuse_stand_in(home, fake_registry, stand_in);
        s::project clean(tmp / "project/clean", {
            {"src/clean.cpp", "extern \"C\" int cfg_value(void);\nint clean_value(void) {\n    return cfg_value();\n}\n"},
            {"mcpp.toml", "[package]\nname = \"clean\"\nversion = \"0.1.0\"\n\n" + indices + "\n[targets.clean]\nkind = \"lib\"\n"}});
        const auto log = tmp / "fake-xlings.log", direct = tmp / "fake-xlings-direct.log", update = tmp / "fake-xlings-update.log";
        r = clean.mcpp({"build"}, reused({{"FAKE_XLINGS_LOG", log.string()}, {"FAKE_XLINGS_DIRECT_LOG", direct.string()},
                                          {"FAKE_XLINGS_UPDATE_LOG", update.string()}}));
        expect(fatal(e2e::succeeded(r))) << "clean local path dependency install failed: " << s::text(r);
        expect(fatal(!fs::exists(update))) << "a local path index dependency should not refresh the builtin package index: " << s::text(r);
        expect(fatal(!fs::exists(direct))) << "a project local path install should use the NDJSON interface, not direct xlings install: " << (fs::exists(direct) ? s::read_file(direct) : "");
        expect(fatal(fs::exists(log) && e2e::contains(s::read_file(log), "compat:compat.cfg@1.0.0"))) << "the install target should name the full package: " << (fs::exists(log) ? s::read_file(log) : "(nothing recorded)") << "\n" << s::text(r);
    };

    "1123 a directory with the generated files alone is no payload"_test[s::gcc][s::fresh_sandbox] = [] {
        // The provider makes a version directory before it fills it. A second mcpp took it for the
        // payload of a package with generated files, wrote those into it, and the provider, which
        // takes a directory with files in it for an installed payload, never filled it: every
        // later build failed for a header (Windows, four processes over one empty home). The
        // stand-in answers as the provider does. The directory is filled, the build succeeds, and
        // the next one asks for nothing.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        s::project index(tmp / "local-index", {{"pkgs/c/compat.hdr.lua", lua_package("compat.hdr", "1.0.0", "Headers with a generated source", R"(
    mcpp = {
        language = "c++23",
        import_std = false,
        sources = { "mcpp_generated/anchor.c" },
        include_dirs = { "*/include" },
        generated_files = { ["mcpp_generated/anchor.c"] = "int hdr_anchor(void) { return 0; }\n" },
        targets = { ["hdr"] = { kind = "lib" } },
        deps = {},
    },)")}});
        const auto registry = tmp / "fake-registry";
        s::stand_in_store(registry);
        s::reuse_stand_in(home, registry, R"SH(set -e
if [[ "${1:-}" == "interface" && "${2:-}" == "install_packages" ]]; then
    echo asked >> "${FAKE_XLINGS_LOG:?}"
    root="${XLINGS_PROJECT_DIR:?}/.xlings/data/xpkgs/compat-x-compat.hdr/1.0.0"
    if [[ -z "$(ls -A "$root" 2>/dev/null)" ]]; then
        mkdir -p "$root/hdr-1.0/include"
        echo '#define HDR_VALUE 42' > "$root/hdr-1.0/include/hdr.h"
    fi
    printf '{"kind":"result","exitCode":0}\n'
fi
exit 0
)SH");
        s::project app(tmp / "project/app", {
            {".mcpp/.xlings/data/xpkgs/compat-x-compat.hdr/1.0.0/mcpp_generated/anchor.c", "int hdr_anchor(void) { return 0; }\n"},
            {"src/main.cpp", "#include <hdr.h>\nint main() { return HDR_VALUE == 42 ? 0 : 1; }\n"},
            {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ncompat = {{ path = \"{}\" }}\n\n"
                                      "[dependencies.compat]\nhdr = \"1.0.0\"\n", index.dir().generic_string())}});
        const auto log = tmp / "asked.log";
        auto r = app.mcpp({"build"}, reused({{"FAKE_XLINGS_LOG", log.string()}}));
        expect(fatal(e2e::succeeded(r))) << "the directory was taken for the payload: " << s::text(r);
        expect(fatal(s::read_file(log) == "asked\n")) << s::read_file(log);
        fs::remove_all(app.at("target"));
        r = app.mcpp({"build"}, reused({{"FAKE_XLINGS_LOG", log.string()}}));
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::read_file(log) == "asked\n") << "a payload that is there was asked for again";
    };

    "1115 a payload whose install hook failed is not installed"_test[s::gcc][s::fresh_sandbox] = [] {
        // mcpp#1115: the first build stopped at a package's install hook. Its files were there, so the
        // next build took it for installed and built without what the hook was to make. The provider
        // records such an install in the payload; it is asked again, and fails again until it succeeds.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        s::project index(tmp / "local-index", {{"pkgs/c/compat.hook.lua", lua_package("compat.hook", "1.0.0", "a package with an install hook", c_lib_segment("src/*.c", "hook"))}});
        const auto registry = tmp / "xlings";
        s::stand_in_store(registry);
        s::reuse_stand_in(home, registry, R"SH(if [[ "${1:-}" == "interface" && "${2:-}" == "install_packages" ]]; then
    echo asked >> "${FAKE_XLINGS_LOG:?}"
    if [[ -e "${HOOK_FAILS:?}" ]]; then
        printf '{"kind":"error","code":"E_INTERNAL","message":"install hook failed"}\n{"kind":"result","exitCode":1}\n'
        exit 1
    fi
    echo '{"revision": 0}' > "${XLINGS_PROJECT_DIR:?}/.xlings/data/xpkgs/compat.hook/1.0.0/.xpkg-install.json"
    printf '{"kind":"result","exitCode":0}\n'
fi
exit 0
)SH");
        const std::string payload = ".mcpp/.xlings/data/xpkgs/compat.hook/1.0.0/";
        s::project app(tmp / "project/app", {
            {payload + ".xpkg-install.json", "{\n  \"incomplete\": true,\n  \"revision\": 0\n}\n"},
            {payload + "src/hook.c", "int hook_value(void) {\n    return 3;\n}\n"},
            {"src/main.cpp", "extern \"C\" int hook_value(void);\nint main() {\n    return hook_value() == 3 ? 0 : 1;\n}\n"},
            {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ncompat = {{ path = \"{}\" }}\n\n[dependencies.compat]\nhook = \"1.0.0\"\n\n"
                                      "[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", index.dir().generic_string())}});
        const auto log = tmp / "asked.log", fails = tmp / "fails";
        s::project(tmp, {{"fails", ""}});
        const env_list env{{"FAKE_XLINGS_LOG", log.string()}, {"HOOK_FAILS", fails.string()}};
        for (const int build : {1, 2}) {
            const auto r = app.mcpp({"build"}, reused(env));
            expect(fatal(failed(r))) << "build " << build << " passed without the hook: " << s::text(r);
            expect(eq(std::ranges::count(s::read_file(log), '\n'), build)) << "the provider was not asked in build " << build;
        }
        fs::remove(fails);
        for (int build = 0; build < 2; ++build) {
            fs::remove_all(app.at("target"));
            const auto r = app.mcpp({"build"}, reused(env));
            expect(fatal(e2e::succeeded(r))) << s::text(r);
        }
        expect(eq(std::ranges::count(s::read_file(log), '\n'), 3)) << "an installed payload was asked for again";
    };

    "53 namespaced cache label"_test[s::gcc][s::fresh_sandbox] = [] {
        // A local path index dependency refreshes no builtin index and shows no xlings update
        // output; rebuilt from the cache, it is reported as compat.widget.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        s::project index(tmp / "local-index", {{"pkgs/c/compat.widget.lua", lua_package("compat.widget", "1.0.0", "Namespaced cache label package", "")}});
        const auto pkg = std::string(".mcpp/.xlings/data/xpkgs/compat.widget/1.0.0/widget-1.0.0/");
        s::project app(tmp / "project/app", {
            {pkg + "mcpp.toml", "[package]\nnamespace = \"compat\"\nname = \"widget\"\nversion = \"1.0.0\"\n\n[build]\nsources = [\"src/*.c\"]\n\n[targets.widget]\nkind = \"lib\"\n"},
            {pkg + "src/widget.c", "int widget_value(void) {\n    return 7;\n}\n"},
            {"src/main.cpp", "extern \"C\" int widget_value(void);\nint main() {\n    return widget_value() == 7 ? 0 : 1;\n}\n"},
            {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ncompat = {{ path = \"{}\" }}\n\n[dependencies.compat]\nwidget = \"1.0.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", index.dir().generic_string())}});
        auto r = app.mcpp({"build"}, inherited());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(s::no_line(s::text(r), R"(^\[[0-9]+/[0-9]+\] )"))) << "automatic index refresh should not expose xlings update output: " << s::text(r);
        expect(fatal(!fs::exists(home / "indices/mcpplibs/.mcpp-index-updated"))) << "a local path index dependency should not refresh the builtin mcpplibs index: " << s::text(r);
        fs::remove_all(app.at("target"));
        r = app.mcpp({"build", "-v"}, inherited());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(Cached compat\.widget v1\.0\.0 \((index [^,)]+, )?[0-9]+ units?\))"))) << "the cached namespaced dependency should be reported as compat.widget: " << s::text(r);
    };

    "960 what publish writes is what a consumer reads"_test[s::gcc][s::fresh_sandbox] = [] {
        // mcpp#960, SPEC-001 §3.5. `mcpp publish` writes the pointer form of the descriptor's
        // `mcpp` field; `mcpp xpkg parse` reads the file it wrote; a project that names the
        // package through a local index builds against the published archive and runs. The
        // table the command wrote before, which names a manifest, is refused with the line to
        // write in its place.
        const auto tmp = s::case_dir();
        (void)s::case_home(s::home::inherited);
        const auto git = s::on_path("git");
        if (!git) skip("git is not installed");
        s::project lib(tmp / "lib", {
            {"mcpp.toml", "[package]\nnamespace = \"probe\"\nname = \"sdk\"\nversion = \"0.1.0\"\ndescription = \"probe\"\nlicense = \"MIT\"\nrepo = \"https://github.com/example/probe\"\n\n[targets.sdk]\nkind = \"lib\"\n"},
            {"src/sdk.cppm", "export module probe.sdk;\nexport int sdk_value() { return 42; }\n"}});
        for (std::vector<std::string> args : {std::vector<std::string>{"init", "-q", "-b", "main", "."}, {"add", "-A"},
                                              {"-c", "user.email=e2e@example.invalid", "-c", "user.name=e2e", "commit", "-qm", "init"}}) {
            auto g = s::run(*git, args, lib.dir());
            expect(fatal(e2e::succeeded(g))) << "git failed: " << s::text(g);
        }
        auto r = lib.mcpp({"publish", "--dry-run"}, inherited());
        expect(fatal(e2e::succeeded(r))) << "publish failed: " << s::text(r);
        const auto lua = lib.at("target/dist/probe.sdk.lua");
        const auto archive = lib.at("target/dist/probe.sdk-0.1.0.tar.gz");
        expect(fatal(fs::is_regular_file(lua) && fs::is_regular_file(archive))) << "publish wrote no descriptor or no archive: " << s::text(r);
        const auto written = s::read_file(lua);
        expect(fatal(e2e::contains(written, "mcpp = \"*/mcpp.toml\""))) << "the descriptor is not in the pointer form:\n" << written;
        expect(fatal(!e2e::contains(written, "manifest ="))) << "the descriptor names a manifest in a table:\n" << written;
        r = lib.mcpp({"xpkg", "parse", lua.string()}, inherited());
        expect(fatal(e2e::succeeded(r))) << "the descriptor publish wrote does not parse: " << s::text(r);

        s::project index(tmp / "local-index", {{"pkgs/p/probe.sdk.lua", written}});
        s::project app(tmp / "project/app", {
            {"src/main.cpp", "import std;\nimport probe.sdk;\nint main() { std::println(\"v={}\", sdk_value()); }\n"},
            {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\nprobe = {{ path = \"{}\" }}\n\n[dependencies.probe]\nsdk = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", index.dir().generic_string())}});
        fs::create_directories(app.at(".mcpp/.xlings/data/xpkgs/probe.sdk/0.1.0"));
        s::tar_extract(archive, app.at(".mcpp/.xlings/data/xpkgs/probe.sdk/0.1.0"));
        r = app.mcpp({"run"}, inherited());
        expect(fatal(e2e::succeeded(r))) << "a consumer of the published descriptor does not build: " << s::text(r);
        expect(fatal(e2e::contains(r.out, "v=42"))) << s::text(r);

        // What the command wrote before: a summary and `manifest = "mcpp.toml"`.
        auto before = written;
        const std::string_view pointer = "mcpp = \"*/mcpp.toml\",";
        before.replace(before.find(pointer), pointer.size(), "mcpp = { schema = \"0.1\", language = \"c++23\", import_std = true, manifest = \"mcpp.toml\" },");
        s::project older(tmp / "older", {{"probe.sdk.lua", before}});
        r = older.mcpp({"xpkg", "parse", "probe.sdk.lua"}, inherited());
        expect(fatal(r.started && r.status != 0)) << "a table that names a manifest was accepted: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "mcpp = \"*/mcpp.toml\""))) << "the refusal does not state the line to write: " << s::text(r);
    };

    "1080 an overlay index adds packages to its namespace"_test[s::gcc][s::fresh_sandbox] = [] {
        // mcpp#1080, design 2026-12-18 D18. A project stages `compat.staged` in a path index and
        // uses `compat.zlib` from the published one. As a plain path index the directory serves the
        // whole namespace and `compat.zlib` is not found; with `overlay = true` it serves what it
        // holds and the published index the rest. A package both serve is refused, naming the
        // overlay. `overlay` belongs to a path index, and a key an index entry lacks is reported.
        (void)s::case_home(s::home::inherited);
        const auto staged = R"lua(package = {
    spec = "1",
    namespace = "compat",
    name = "staged",
    description = "a descriptor staged before the index publishes it",
    licenses = {"MIT"},
    type = "package",
    xpm = {
        linux   = { ["1.0.0"] = { url = "https://example.invalid/staged.tar.gz" } },
        macosx  = { ["1.0.0"] = { url = "https://example.invalid/staged.tar.gz" } },
        windows = { ["1.0.0"] = { url = "https://example.invalid/staged.zip" } },
    },
    mcpp = {
        language = "c++23",
        import_std = false,
        sources = { "src/staged.cppm" },
        targets = { ["staged"] = { kind = "lib" } },
        deps = {},
    },
}
)lua";
        s::project app({{"idx/pkgs/s/compat.staged.lua", staged},
                        {".mcpp/.xlings/data/xpkgs/compat.staged/1.0.0/src/staged.cppm",
                         "export module staged;\nexport int staged_value() { return 7; }\n"},
                        {"src/main.cpp", "#include <zlib.h>\nimport staged;\nint main() { return staged_value() == 7 && zlibVersion() ? 0 : 1; }\n"}});
        auto manifest = [&](std::string_view entry) {
            app.write("mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ncompat = {}\n\n"
                                               "[dependencies]\ncompat.staged = \"1.0.0\"\ncompat.zlib = \"1.3.2\"\n", entry));
        };
        manifest(R"({ path = "idx" })");
        auto plain = app.mcpp({"build"}, inherited());
        expect(failed(plain)) << "A: a plain path index served a package it does not hold";

        manifest(R"({ path = "idx", overlay = true })");
        auto overlay = app.mcpp({"run"}, inherited());
        expect(fatal(e2e::succeeded(overlay))) << "B: the overlay did not leave compat.zlib to the published index: " << s::text(overlay);

        app.write("idx/pkgs/z/compat.zlib.lua", std::regex_replace(std::string(staged), std::regex(R"(name = "staged")"), R"(name = "zlib")"));
        auto both = app.mcpp({"build"}, inherited());
        expect(failed(both)) << "C: a package both indices serve was taken";
        expect(e2e::contains(s::text(both), "[indices] compat is an overlay, and it holds compat.zlib")) << "C: " << s::text(both);
        app.remove("idx/pkgs/z/compat.zlib.lua");

        manifest(R"({ url = "https://example.invalid/idx.git", overlay = true })");
        auto git = app.mcpp({"build"}, inherited());
        expect(failed(git) && e2e::contains(s::text(git), "`overlay = true` is a property of a `path` index")) << "D: " << s::text(git);
        manifest(R"({ path = "idx", overlay = true, mirror = "x" })");
        auto unknown = app.mcpp({"build"}, inherited());
        expect(e2e::contains(s::text(unknown), "[indices].compat has the key 'mirror', which is not a key of an index")) << "E: " << s::text(unknown);
    };

    "1081 a project index's environment is on the run-time search"_test[s::gcc][s::elf][s::fresh_sandbox] = [] {
        // mcpp#1081. A package of the project's own index is installed through the project's
        // environment, and so are its run-time dependencies; that environment's library view
        // follows the machine's on the run-time search the link writes (and the validation reads).
        (void)s::case_home(s::home::inherited);
        s::project app({{"idx/pkgs/w/acme.wdg.lua", R"lua(package = {
    spec = "1",
    namespace = "acme",
    name = "wdg",
    description = "a package of the project's own index",
    licenses = {"MIT"},
    type = "package",
    xpm = { linux = { ["1.0.0"] = { url = "https://example.invalid/wdg.tar.gz" } } },
    mcpp = {
        language = "c++23",
        import_std = false,
        sources = { "src/wdg.cppm" },
        targets = { ["wdg"] = { kind = "lib" } },
        deps = {},
    },
}
)lua"},
                        {".mcpp/.xlings/data/xpkgs/acme.wdg/1.0.0/src/wdg.cppm", "export module wdg;\nexport int wdg_value() { return 3; }\n"},
                        {".mcpp/.xlings/subos/_/lib/.keep", ""},
                        {"src/main.cpp", "import wdg;\nint main() { return wdg_value() == 3 ? 0 : 1; }\n"},
                        {"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { path = \"idx\" }\n\n"
                                      "[dependencies]\nacme.wdg = \"1.0.0\"\n"}});
        auto r = app.mcpp({"build"}, inherited());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto binary = s::find_file(app.at("target"), "app");
        expect(fatal(binary.has_value())) << "no program";
        const auto runpath = s::read_header(*binary).runpath;
        expect(e2e::contains(runpath, "/.mcpp/.xlings/subos/_/lib")) << "the project environment's library view is not on the run-time search: " << runpath;
    };

    "60 stale xpkg cache reinstall"_test[s::gcc][s::fresh_sandbox] = [] {
        // A payload directory without its marker is installed again (through the interface,
        // never direct), mcpp writes no marker into the payload, and the program runs on the
        // reinstalled source.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        s::project index(tmp / "local-index", {{"pkgs/c/compat.stale.lua", lua_package("compat.stale", "1.0.0", "stale cache reinstall test package", c_lib_segment("src/stale.c", "stale"))}});
        const std::string_view stand_in = R"SH(set -e
if [[ "${1:-}" == "update" || ( "${1:-}" == "interface" && "${2:-}" == "update_packages" ) ]]; then
    exit 0
fi
if [[ "${1:-}" == "interface" && "${2:-}" == "install_packages" ]]; then
    while [[ $# -gt 0 ]]; do
        if [[ "$1" == "--args" ]]; then printf '%s\n' "$2" > "${FAKE_INSTALL_LOG:?}"; break; fi
        shift
    done
    install_root="${XLINGS_PROJECT_DIR:?}/.xlings/data/xpkgs/compat-x-compat.stale/1.0.0"
    mkdir -p "$install_root/src"
    cat > "$install_root/src/stale.c" <<'SRC'
int stale_value(void) {
    return 42;
}
SRC
    printf '{"kind":"data","dataKind":"download_progress","payload":{"elapsedSec":0.2,"files":[{"name":"compat:compat.stale@1.0.0","downloadedBytes":2048,"totalBytes":2048,"started":true,"finished":true}]}}\n'
    printf '{"kind":"result","exitCode":0}\n'
    exit 0
fi
if [[ "${1:-}" == "install" ]]; then
    echo "direct install should not be used for project path indices" >&2
    exit 31
fi
exit 0
)SH";
        // The sandbox's tools before the home reuses the stand-in: the case's home installs them
        // from its upstreams on its first build, which the stand-in cannot do.
        auto primer = s::project::scaffold("primer");
        expect(fatal(e2e::succeeded(primer.mcpp({"build"}, inherited())))) << "the case's home did not bootstrap";
        s::reuse_stand_in(home, home / "registry", stand_in);
        const std::string payload = ".mcpp/.xlings/data/xpkgs/compat-x-compat.stale/1.0.0";
        s::project app(tmp / "project/app", {
            {payload + "/stale-1.0.0/src/stale.c", "int stale_value(void) {\n    return 13;\n}\n"},
            {"src/main.cpp", "extern \"C\" int stale_value(void);\nint main() {\n    return stale_value() == 42 ? 0 : 1;\n}\n"},
            {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ncompat = {{ path = \"{}\" }}\n\n[dependencies.compat]\nstale = \"1.0.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", index.dir().generic_string())}});
        const auto log = tmp / "fake-install.log";
        auto r = app.mcpp({"build"}, reused({{"FAKE_INSTALL_LOG", log.string()}}));
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(fs::exists(log) && e2e::contains(s::read_file(log), "compat:compat.stale@1.0.0"))) << "a stale unmarked xpkg directory should trigger reinstall: " << s::text(r);
        expect(fatal(!app.exists(payload + "/.mcpp_ok"))) << "mcpp wrote a marker into the payload";
        r = app.mcpp({"run"}, reused({{"FAKE_INSTALL_LOG", log.string()}}));
        expect(fatal(e2e::succeeded(r))) << s::text(r);
    };

    "76 qualified custom ns noncanonical filename"_test[s::gcc][s::fresh_sandbox] = [] {
        // aimol.tensorvia-cpu, filed as pkgs/t/tensorvia-cpu.lua in the home's mcpplibs index,
        // resolves by its identity and is locked under namespace aimol (no mcpplibs.aimol);
        // mcpplibs.tensorvia-cpu does not resolve.
        const auto home = s::case_home(s::home::inherited);
        s::project(home / "indices/mcpplibs", {{".mcpp-index-updated", "ok\n"}, {"pkgs/t/tensorvia-cpu.lua", R"(package = {
    spec = "1",
    namespace = "aimol",
    name = "tensorvia-cpu",
    description = "Custom-namespace package filed under a non-canonical filename",
    licenses = {"MIT"},
    type = "package",
    xpm = {
        linux = {
            ["0.1.1"] = {
                url = "https://example.invalid/tensorvia-cpu-0.1.1.tar.gz",
                sha256 = "0000000000000000000000000000000000000000000000000000000000000000",
            },
        },
    },
    mcpp = {
        language = "c++23",
        import_std = false,
        sources = { "src/tensorvia.cppm" },
        targets = { ["tensorvia-cpu"] = { kind = "lib" } },
        deps = {},
    },
}
)"}});
        s::project(home / "registry/data/xpkgs/aimol-x-tensorvia-cpu/0.1.1", {
            {"src/tensorvia.cppm", "export module tensorvia.cpu;\nexport int tensorvia_value() {\n    return 42;\n}\n"}, {".mcpp_ok", "ok\n"}});
        const auto manifest = [](std::string_view dep) {
            return std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[dependencies]\n{} = \"0.1.1\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", dep);
        };
        s::project app(s::case_dir() / "project/app", {{"src/main.cpp", "import tensorvia.cpu;\nint main() {\n    return tensorvia_value() == 42 ? 0 : 1;\n}\n"},
                                                       {"mcpp.toml", manifest("aimol.tensorvia-cpu")}});
        auto r = app.mcpp({"build"}, inherited());
        expect(fatal(e2e::succeeded(r))) << "aimol.tensorvia-cpu did not resolve (identity-first regression): " << s::text(r);
        r = app.mcpp({"run"}, inherited());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto lock = app.read("mcpp.lock");
        expect(fatal(e2e::contains(lock, "namespace = \"aimol\""))) << "the lock must record the resolved namespace aimol: " << lock;
        expect(fatal(s::lacks(lock, "mcpplibs.aimol"))) << "the front candidate mcpplibs.aimol leaked into the lock: " << lock;
        app.write("mcpp.toml", manifest("mcpplibs.tensorvia-cpu"));
        app.remove("mcpp.lock");
        r = app.mcpp({"build"}, inherited());
        expect(fatal(r.started && r.status != 0)) << "mcpplibs.tensorvia-cpu must NOT resolve (the package is aimol-namespaced): " << s::text(r);
    };

    "1180 dependencies fetched in one call leave one line each on a terminal"_test[s::gcc][s::fresh_sandbox][s::unix_shell] = [] {
        // Design 2026-11-27 §3.11.2 items 5 and 9. The two dependencies the first step of the
        // resolution knows are fetched by one call of the provider (`batch-fetch`). On a terminal
        // the screen the bytes leave holds one `Downloading` line for each, under its manifest
        // name, and no frame of the live region (a download's bar, or the `Planning` line drawn
        // before the first bar), although the provider writes lines of its own to its standard
        // error before its first frame and while it downloads. What a package's hook said to the
        // user (`install_notices`, protocol 1.20) is one note. A second build calls no provider.
        // Under `[build] batch_fetch = "each"` a call names one dependency.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        s::project index(tmp / "local-index", {
            {"pkgs/c/compat.one.lua", lua_package("compat.one", "1.0.0", "first of a wave", c_lib_segment("src/one.c", "one"))},
            {"pkgs/c/compat.two.lua", lua_package("compat.two", "1.0.0", "second of a wave", c_lib_segment("src/two.c", "two"))}});
        const std::string_view stand_in = R"SH(set -e
if [[ "${1:-}" == "update" || ( "${1:-}" == "interface" && "${2:-}" == "update_packages" ) ]]; then
    exit 0
fi
if [[ "${1:-}" == "interface" && "${2:-}" == "install_packages" ]]; then
    while [[ $# -gt 0 ]]; do
        if [[ "$1" == "--args" ]]; then printf '%s\n' "$2" >> "${FAKE_INSTALL_LOG:?}"; break; fi
        shift
    done
    for n in one two; do
        root="${XLINGS_PROJECT_DIR:?}/.xlings/data/xpkgs/compat-x-compat.$n/1.0.0"
        mkdir -p "$root/src"
        printf 'int %s_value(void) { return 1; }\n' "$n" > "$root/src/$n.c"
    done
    frame() {
        printf '{"kind":"data","dataKind":"download_progress","payload":{"elapsedSec":%s,"files":[{"name":"compat:compat.one@1.0.0","downloadedBytes":%s,"totalBytes":%s,"started":true,"finished":%s},{"name":"compat:compat.two@1.0.0","downloadedBytes":%s,"totalBytes":%s,"started":true,"finished":%s}]}}\n' "$@"
    }
    echo "Source compat:compat.two@1.0.0 example.invalid (attempt 1)" >&2
    frame 0.1 0 0 false 0 0 false
    echo "Source compat:compat.one@1.0.0 example.invalid (attempt 1)" >&2
    frame 0.4 512 1024 false 0 0 false
    frame 0.7 1024 1024 true 512 1024 false
    frame 1.0 1024 1024 true 1024 1024 true
    printf '{"kind":"data","dataKind":"install_notices","payload":{"packages":[{"package":"compat:compat.one@1.0.0","notices":[{"level":"warn","text":"a word for its user","hook":"install"}],"logs":[]}]}}\n'
    printf '{"kind":"result","exitCode":0}\n'
    exit 0
fi
if [[ "${1:-}" == "install" ]]; then
    echo "direct install should not be used for project path indices" >&2
    exit 31
fi
exit 0
)SH";
        // The sandbox's tools before the home reuses the stand-in (see 60).
        auto primer = s::project::scaffold("primer");
        expect(fatal(e2e::succeeded(primer.mcpp({"build"}, inherited())))) << "the case's home did not bootstrap";
        s::reuse_stand_in(home, home / "registry", stand_in);
        s::project app(tmp / "project/app", {
            {"src/main.cpp", "extern \"C\" int one_value(void);\nextern \"C\" int two_value(void);\nint main() { return one_value() + two_value() == 2 ? 0 : 1; }\n"},
            {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ncompat = {{ path = \"{}\" }}\n\n"
                                      "[dependencies.compat]\none = \"1.0.0\"\ntwo = \"1.0.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n",
                                      index.dir().generic_string())}});
        const auto log = tmp / "fake-install.log";
        auto c = s::mcpp_command({"build"}, app.dir(), reused({{"FAKE_INSTALL_LOG", log.string()}}));
        s::spawn sp{.argv = c.argv, .cwd = app.dir(), .env = c.env};
        sp.out = sp.err = s::stream::terminal;
        sp.session = true;
        sp.cols = 100;
        auto build = s::process::start(std::move(sp));
        const int rc = build.wait();
        expect(fatal(rc == 0)) << "the build on a terminal failed (" << rc << "):\n" << build.terminal();
        const auto calls = s::read_file(log);
        expect(fatal(e2e::contains(calls, "compat:compat.one@1.0.0") && e2e::contains(calls, "compat:compat.two@1.0.0")
                     && s::count_lines(calls, "{") == 1))
            << "the two dependencies were not fetched by one call:\n" << calls;
        std::string shown;
        for (const auto& row : s::screen_of(build.terminal())) shown += row + "\n";
        for (std::string_view dep : {"compat.one v1.0.0", "compat.two v1.0.0"})
            expect(s::count_matching(shown, std::format("Downloading +{}", dep)) == 1u) << "not one line for " << dep << ":\n" << shown;
        expect(s::no_line(shown, "connecting|\\[[=> -]+\\]|Planning")) << "a frame of the live region was left on the screen:\n" << shown;
        for (std::string_view dep : {"compat.one@1.0.0", "compat.two@1.0.0"})
            expect(s::count_lines(shown, std::format("{} example.invalid (attempt 1)", dep)) <= 1u)
                << "the provider's line for " << dep << " was written more than once:\n" << shown;
        expect(s::count_lines(shown, "note: compat:compat.one@1.0.0: a word for its user (its install hook)") == 1u)
            << "what the package's hook said was not stated once:\n" << shown;

        auto again = app.mcpp({"build"}, reused({{"FAKE_INSTALL_LOG", log.string()}}));
        expect(fatal(e2e::succeeded(again))) << s::text(again);
        expect(s::count_lines(s::read_file(log), "{") == 1u) << "the second build called the provider:\n" << s::read_file(log);
        expect(s::lacks(s::text(again), "Downloading")) << "the second build fetched: " << s::text(again);

        // `[build] batch_fetch = "each"` turns the entry off: a call of the provider names one
        // dependency.
        s::project each(tmp / "project/each", {
            {"src/main.cpp", app.read("src/main.cpp")},
            {"mcpp.toml", app.read("mcpp.toml") + "\n[build]\nbatch_fetch = \"each\"\n"}});
        const auto eachLog = tmp / "fake-install-each.log";
        auto one = each.mcpp({"build"}, reused({{"FAKE_INSTALL_LOG", eachLog.string()}}));
        expect(fatal(e2e::succeeded(one))) << s::text(one);
        const auto eachCalls = s::read_file(eachLog);
        expect(fatal(s::count_lines(eachCalls, "{") >= 1u)) << "the dependencies were not fetched:\n" << eachCalls;
        expect(s::count_lines(eachCalls, "compat.one@") + s::count_lines(eachCalls, "compat.two@")
               == s::count_lines(eachCalls, "{"))
            << "a call named both dependencies under batch_fetch = \"each\":\n" << eachCalls;
    };

    "a download below 100 KB/s for 30 s is advised once and goes on"_test[s::gcc][s::fresh_sandbox][s::unix_shell] = [] {
        // Design 2026-11-27 §3.13.2 items 10 to 13. The provider's frames state a download that
        // gains 20 KB a second for 32 s of its time (`elapsedSec`, the clock the window is judged
        // on). The build is not interrupted; one warning states the rate, with the advice that
        // names the command and the mirror in effect and chooses none; one closing `tip:` is the
        // last line; `mcpp explain` answers the code a JSON reader is given.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        s::project index(tmp / "local-index", {
            {"pkgs/c/compat.slow.lua", lua_package("compat.slow", "1.0.0", "a slow download", c_lib_segment("src/slow.c", "slow"))}});
        const std::string_view stand_in = R"SH(set -e
if [[ "${1:-}" == "interface" && "${2:-}" == "install_packages" ]]; then
    root="${XLINGS_PROJECT_DIR:?}/.xlings/data/xpkgs/compat-x-compat.slow/1.0.0"
    mkdir -p "$root/src"
    printf 'int slow_value(void) { return 1; }\n' > "$root/src/slow.c"
    for s in $(seq 0 32); do
        printf '{"kind":"data","dataKind":"download_progress","payload":{"elapsedSec":%s,"files":[{"name":"compat:compat.slow@1.0.0","downloadedBytes":%s,"totalBytes":1048576,"started":true,"finished":false}]}}\n' "$s" "$((s * 20480))"
    done
    printf '{"kind":"data","dataKind":"download_progress","payload":{"elapsedSec":33,"files":[{"name":"compat:compat.slow@1.0.0","downloadedBytes":1048576,"totalBytes":1048576,"started":true,"finished":true}]}}\n'
    printf '{"kind":"result","exitCode":0}\n'
    exit 0
fi
exit 0
)SH";
        auto primer = s::project::scaffold("primer");
        expect(fatal(e2e::succeeded(primer.mcpp({"build"}, inherited())))) << "the case's home did not bootstrap";
        s::reuse_stand_in(home, home / "registry", stand_in);
        s::project app(tmp / "project/app", {
            {"src/main.cpp", "extern \"C\" int slow_value(void);\nint main() { return slow_value() == 1 ? 0 : 1; }\n"},
            {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ncompat = {{ path = \"{}\" }}\n\n"
                                      "[dependencies.compat]\nslow = \"1.0.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n",
                                      index.dir().generic_string())}});
        auto r = app.mcpp({"build"}, reused());
        expect(fatal(e2e::succeeded(r))) << "a slow download interrupted the build: " << s::text(r);
        expect(s::count_lines(r.err, "warning: downloads are slow: ") == 1u) << "not one warning: " << r.err;
        // The home reuses the machine's xlings, and the mirror is that xlings' (D25): the advice names its command.
        expect(s::count_lines(r.err, "help: check the network or proxy, or choose a mirror: xlings config --mirror <CN|GLOBAL> (now GLOBAL)") == 1u)
            << "the advice does not name the command and the mirror in effect: " << r.err;
        std::string last;
        for (auto&& part : std::views::split(std::string_view(r.err), '\n'))
            if (!part.empty()) last.assign(part.begin(), part.end());
        expect(fatal(last.starts_with("tip: this run met a network problem: check the network or proxy")))
            << "the closing tip is not the last line: " << r.err;
        expect(s::count_lines(r.err, "tip: this run met a network problem") == 1u) << r.err;
        auto explained = s::mcpp({"explain", "MCPP_NETWORK_SLOW"}, tmp);
        expect(fatal(e2e::succeeded(explained) && e2e::contains(explained.out, "--mirror CN (GitCode)"))) << s::text(explained);
    };
}};

}  // namespace
