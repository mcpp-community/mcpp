// A DEPENDENCY TAKEN PREBUILT (SPEC-004 §21, SPEC-014 §4.11; design 2026-12-25 §5 and §6): the
// index entry of a source package names a library package (`mcpp_prebuilt`), and a project that asks
// `try-prebuilt` links it where it serves the build, else builds from source and says why. The library
// packages here are made by `mcpp pack --from` and placed in the case's store, where a fetch finds them.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

using env_list = std::vector<std::pair<std::string, std::optional<std::string>>>;

const std::string kDigest(64, 'a');
const s::capability aarch64_musl{"aarch64-linux-musl",
                                 {.os = {s::platform::linux}, .test = [] {
                                     return s::newest_payload("xim-x-aarch64-linux-musl-gcc").has_value(); }}};

std::string entry(std::string_view name, std::string_view prebuilt) {
    return std::format(R"(package = {{
    spec = "1",
    namespace = "compat",
    name = "compat.{0}",
    description = "a package of the local index",
    licenses = {{"MIT"}},
    type = "package",
    xpm = {{ linux = {{ ["1.0.0"] = {{ url = "https://example.invalid/{0}.tar.gz",
        sha256 = "{1}"{2} }} }} }},
}}
)", name, kDigest, prebuilt.empty() ? std::string{} : std::format(",\n        mcpp_prebuilt = \"{}\"", prebuilt));
}

// The two source packages: `text` needs `base`; `text` has a feature and an assignable macro.
std::vector<std::pair<std::string, std::string>> sources() {
    return {
        {"compat.base/1.0.0/mcpp.toml",
         "[package]\nnamespace = \"compat\"\nname    = \"base\"\nversion = \"1.0.0\"\n\n[targets.base]\nkind = \"lib\"\n"},
        {"compat.base/1.0.0/include/base.h",
         "#ifdef __cplusplus\nextern \"C\" {\n#endif\nint base_value(void);\n#ifdef __cplusplus\n}\n#endif\n"},
        {"compat.base/1.0.0/src/base.c", "#include \"base.h\"\nint base_value(void) { return 40; }\n"},
        {"compat.text/1.0.0/mcpp.toml",
         "[package]\nnamespace = \"compat\"\nname    = \"text\"\nversion = \"1.0.0\"\n\n[targets.text]\nkind = \"lib\"\n\n"
         "[dependencies]\ncompat.base = \"1.0.0\"\n\n[features]\nwide = []\nloud = { defines = [\"TEXT_LOUD\"] }\nextra = []\n\n"
         "[feature-deps.extra]\ncompat.more = \"1.0.0\"\n\n"
         "[defines.TEXT_WIDTH]\ntype = \"integer\"\ndefault = 1\nscope = \"interface\"\n"},
        {"compat.text/1.0.0/src/text.cppm", "export module text;\nexport int text_value();\n"},
        {"compat.text/1.0.0/src/impl.cpp",
         "module;\n#include <base.h>\nmodule text;\nint text_value() { return base_value() + 2; }\n"},
    };
}

struct Fixture {
    fs::path tmp, home, store;
    s::project index, here;

    s::options options(env_list env = {}) const {
        return {.where = s::home::inherited, .env = std::move(env)};
    }
    fs::path package(std::string_view name) const { return store / std::format("xim-x-{}", name) / "1.0.0"; }
};

// The index, a project that packs from it, and the two library packages in the case's store.
Fixture make_fixture() {
    const auto tmp = s::case_dir();
    Fixture f{tmp, s::case_home(s::home::inherited), {},
              s::project(tmp / "index", {{"pkgs/c/compat.base.lua", entry("base", "xim:base@1.0.0")},
                                         {"pkgs/c/compat.text.lua", entry("text", "xim:text@1.0.0")}}),
              s::project(tmp / "here", {{"mcpp.toml", "[package]\nname    = \"here\"\nversion = \"0.1.0\"\n\n"
                                                      "[indices]\ncompat = { path = \"../index\" }\n"}})};
    f.store = f.home / "registry/data/xpkgs";
    for (auto const& [path, text] : sources()) f.here.write(".mcpp/.xlings/data/xpkgs/" + path, text);
    for (std::string_view name : {"base", "text"}) {
        const auto out = f.package(name);
        fs::create_directories(out.parent_path());
        const auto packed = f.here.mcpp({"pack", "--from", std::format("compat.{}@1.0.0", name), "--pkg-format", "dir",
                                         "-o", out.string()}, f.options());
        expect(fatal(e2e::succeeded(packed))) << "pack failed\n" << s::text(packed);
    }
    return f;
}

void put(const fs::path& file, std::string_view text) {
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
}

// The package `name` 1.0.0, whose file is `archive`, in the provider's own index of the case's home.
void add_to_index(const Fixture& f, std::string_view name, const fs::path& archive) {
    const auto index = f.home / "registry/data/xim-pkgindex";
    const auto letter = std::string(name.substr(0, 1));
    // Each directory on the way to the new file is one of the case's, its other entries links to the machine's.
    for (const auto& at : {index / "pkgs", index / "pkgs" / letter}) {
        const auto machine = fs::canonical(at);
        fs::remove(at);
        fs::create_directories(at);
        for (const auto& e : fs::directory_iterator(machine)) fs::create_symlink(e.path(), at / e.path().filename());
    }
    fs::remove(index / ".xlings-index-cache.json");   // what was read of the index without it
    put(index / "pkgs" / letter / std::format("{}.lua", name), std::format(R"(package = {{
    spec = "1",
    name = "{0}",
    description = "a library package of the case",
    licenses = {{"MIT"}},
    type = "package",
    archs = {{"x86_64", "aarch64"}},
    xpm = {{ linux = {{ ["1.0.0"] = {{ url = "https://example.invalid/{1}", sha256 = "{2}" }} }} }},
}}

import("xim.libxpkg.path")
import("xim.libxpkg.pkginfo")

function install()
    os.tryrm(pkginfo.install_dir())
    os.mv(path.join(path.directory(pkginfo.install_file()), "{3}"), pkginfo.install_dir())
    return os.isfile(path.join(pkginfo.install_dir(), "mcpp.toml"))
end
)", name, archive.filename().string(), s::sha256(s::read_file(archive)), archive.stem().stem().string()));
}

s::project consumer(const Fixture& f, std::string_view name, std::string_view dependency, std::string_view extra = {}) {
    s::project app{f.tmp / name, {
        {"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n"
                                  "[indices]\ncompat = {{ path = \"../index\" }}\n\n[targets.app]\nkind = \"bin\"\n"
                                  "main = \"src/main.cpp\"\n\n[dependencies]\n{}\n{}", dependency, extra)},
        {"src/main.cpp", "import text;\nint main() { return text_value() == 42 ? 0 : 1; }\n"}}};
    for (auto const& [path, text] : sources()) app.write(".mcpp/.xlings/data/xpkgs/" + path, text);
    return app;
}

constexpr std::string_view kAsked = "compat.text = { version = \"1.0.0\", try-prebuilt = true }";

// The `[distribution]` of the library package `name`, one line replaced.
void restate(const Fixture& f, std::string_view name, const std::string& prefix, const std::string& line) {
    const auto file = f.package(name) / "mcpp.toml";
    std::istringstream in{s::read_file(file)};
    std::string out;
    bool done = false;
    for (std::string l; std::getline(in, l);) {
        if (!done && l.starts_with(prefix)) { out += line + "\n"; done = true; }
        else out += l + "\n";
    }
    expect(fatal(done)) << "no line begins with " << prefix << " in " << file.string();
    put(file, out);
}

// Whether a link of the project takes the object of the source `stem`: a build from source does, whether
// it compiled it or staged it from the cache, and a build over the library package does not.
bool linked_from_source(const s::project& app, std::string_view stem) {
    const auto object = std::format("/{}.o", stem);
    for (auto const& entry : fs::recursive_directory_iterator(app.at("target")))
        if (entry.path().filename() == "build.ninja" && s::read_file(entry.path()).contains(object)) return true;
    return false;
}

E2E prebuilt{"prebuilt", s::home_fixture, [] {
    "a covered package and what it needs are linked from their library packages"_test[s::gcc][s::fresh_sandbox] = [] {
        const auto f = make_fixture();
        auto source = consumer(f, "source", "compat.text = \"1.0.0\"");
        auto r = source.mcpp({"run"}, f.options());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(linked_from_source(source, "impl")) << "a build from source links the implementation";

        auto app = consumer(f, "app", kAsked);
        r = app.mcpp({"run"}, f.options());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), R"(Prebuilt text 1\.0\.0  native, libstdc\+\+; with 1 it needs)")) << s::text(r);
        expect(!linked_from_source(app, "impl")) << s::text(r);
        expect(!linked_from_source(app, "base")) << s::text(r);
        // The lock file is that of a build from source.
        expect(app.read("mcpp.lock") == source.read("mcpp.lock")) << app.read("mcpp.lock") << "---\n" << source.read("mcpp.lock");
        // What was taken is in the metadata, and in `why`.
        r = app.mcpp({"why", "features", "--format", "json"}, f.options());
        expect(e2e::contains(s::text(r), "\"xim:text@1.0.0\"")) << s::text(r);
        r = app.mcpp({"why"}, f.options());
        expect(e2e::contains(s::text(r), "native, libstdc++ from xim:text@1.0.0")) << s::text(r);

        // An mcpp from before the key reads the manifest and the index entry, and builds from source;
        // asked where $MCPP_BOOT names a released mcpp of another version.
        const auto boot = s::env("MCPP_BOOT");
        if (boot && !boot->empty() && fs::is_regular_file(*boot)) {
            auto old = consumer(f, "old-client", kAsked);
            const auto version = [&](const std::string& program) {
                return s::run(program, {"--version"}, old.dir()).out;
            };
            if (version(*boot) != version(s::mcpp_path())) {
                const auto built = s::run(*boot, {"run"}, old.dir(), {{"MCPP_HOME", f.home.string()}});
                expect(e2e::succeeded(built)) << s::text(built);
                expect(linked_from_source(old, "impl")) << s::text(built);
            }
        }

        // A value written on a package it needs is that package's own.
        auto mixed = consumer(f, "mixed", kAsked, "compat.base = { version = \"1.0.0\", try-prebuilt = false }\n");
        r = mixed.mcpp({"run"}, f.options());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), R"(Prebuilt text 1\.0\.0  native, libstdc\+\+$)")) << s::text(r);
        expect(linked_from_source(mixed, "base")) << s::text(r);
        expect(!linked_from_source(mixed, "impl")) << s::text(r);
    };

    "the library of a package stands before those of what it needs, however the project lists them"_test[s::gcc][s::fresh_sandbox] = [] {
        // `text` calls `base`. The project names both, `base` first, and a static library answers only what
        // stands before it on the line; the same holds of the two packages taken by their paths.
        const auto f = make_fixture();
        auto app = consumer(f, "app", "compat.base = { version = \"1.0.0\", try-prebuilt = true }", std::string(kAsked) + "\n");
        auto r = app.mcpp({"run"}, f.options());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), R"(Prebuilt base 1\.0\.0  native$)")) << s::text(r);
        expect(s::has_line(s::text(r), R"(Prebuilt text 1\.0\.0  native, libstdc\+\+)")) << s::text(r);
        auto paths = consumer(f, "paths", std::format("compat.base = {{ path = \"{}\" }}", f.package("base").generic_string()),
                              std::format("compat.text = {{ path = \"{}\" }}\n", f.package("text").generic_string()));
        r = paths.mcpp({"run"}, f.options());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
    };

    "what a source states of its place in the graph holds when its library package is taken"_test[s::gcc][s::fresh_sandbox] = [] {
        // SPEC-014 §4.8 and §4.11: `lexer` provides `textual` and claims it, asks a capability of the
        // machine, ships the program `textgen`, and places its licence and a directory of words beside a program,
        // which lie there whether the library is built or taken. A feature that requires `textual` is served whether the
        // library is built or taken; a build that takes the program builds the source; the package itself
        // states what it provides, and the pack names what it does not carry.
        auto f = make_fixture();
        f.index.write("pkgs/c/compat.lexer.lua", entry("lexer", "xim:lexer@1.0.0"));
        const std::vector<std::pair<std::string, std::string>> added{
            {"compat.lexer/1.0.0/mcpp.toml",
             "[package]\nnamespace = \"compat\"\nname      = \"lexer\"\nversion   = \"1.0.0\"\nprovides  = [\"textual\"]\n"
             "exclusive = [\"textual\"]\n\n[build]\nsources = [\"src/lexer.c\"]\n\n[runtime]\ncapabilities = [\"demo.display\"]\n"
             "deploy = [{ from = \"LICENSE.txt\", to = \"licenses/lexer\", name = \"licence\" }, { from = \"data/**\", to = \"words\" }]\n\n"
             "[targets.lexer]\nkind = \"lib\"\n\n[targets.textgen]\nkind = \"bin\"\nmain = \"tools/textgen.c\"\n"},
            {"compat.lexer/1.0.0/src/lexer.c", "int lexer_value(void) { return 7; }\n"},
            {"compat.lexer/1.0.0/LICENSE.txt", "as is\n"},
            {"compat.lexer/1.0.0/data/en/all.txt", "a\n"},
            {"compat.lexer/1.0.0/tools/textgen.c", "int main(void) { return 0; }\n"}};
        const auto add_sources = [&](s::project& p) {
            for (auto const& [path, text] : added) p.write(".mcpp/.xlings/data/xpkgs/" + path, text);
        };
        add_sources(f.here);
        const auto out = f.package("lexer");
        fs::create_directories(out.parent_path());
        const auto packed = f.here.mcpp({"pack", "--from", "compat.lexer@1.0.0", "--pkg-format", "dir", "-o", out.string()},
                                        f.options());
        expect(fatal(e2e::succeeded(packed))) << "pack failed\n" << s::text(packed);
        expect(s::has_line(s::text(packed), R"(the package does not carry what lexer states in \[runtime\] capabilities$)")) << s::text(packed);
        const auto manifest = s::read_file(out / "mcpp.toml");
        expect(e2e::contains(manifest, "provides  = [\"textual\"]\nexclusive = [\"textual\"]\n")) << manifest;
        expect(e2e::contains(manifest, "deploy = [{ from = \"deploy/licenses/lexer/licence\", to = \"licenses/lexer\" }, "
                                       "{ from = \"deploy/words/en/all.txt\", to = \"words/en\" }]\n")) << manifest;

        const auto app_of = [&](std::string_view name, std::string_view dependency) {
            s::project app{f.tmp / name, {
                {"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[indices]\n"
                                          "compat = {{ path = \"../index\" }}\n\n[features]\ndefault = [\"speak\"]\n"
                                          "speak = {{ requires = [\"textual\"] }}\n\n[targets.app]\nkind = \"bin\"\n"
                                          "main = \"src/main.c\"\n\n[dependencies]\n{}\n", dependency)},
                {"src/main.c", "int lexer_value(void);\nint main(void) { return lexer_value() == 7 ? 0 : 1; }\n"}}};
            add_sources(app);
            return app;
        };
        const auto uses = [&](std::string_view name, std::string_view dependency) {
            const auto app = app_of(name, dependency);
            const auto r = app.mcpp({"run"}, f.options());
            expect(fatal(e2e::succeeded(r))) << name << "\n" << s::text(r);
            for (const std::string file : {"licenses/lexer/licence", "words/en/all.txt"})
                expect(eq(s::glob(app.at("target"), "*/*/bin/" + file).size(), std::size_t{1})) << name << ": " << file;
            return s::text(r);
        };
        uses("source", "compat.lexer = \"1.0.0\"");
        const auto taken = uses("taken", "compat.lexer = { version = \"1.0.0\", try-prebuilt = true }");
        expect(s::has_line(taken, R"(Prebuilt lexer 1\.0\.0  native$)")) << taken;
        uses("itself", std::format("compat.lexer = {{ path = \"{}\" }}", out.generic_string()));
        const auto program = uses("program", "compat.lexer = { version = \"1.0.0\", try-prebuilt = true, tools = [\"textgen\"] }");
        expect(s::has_line(program, R"(Source lexer 1\.0\.0  this build takes its program 'textgen'$)")) << program;

        // The tools it names: one for a run is asked for, as with the source, and one for its build is not.
        for (const std::string when : {"build", "run"}) {
            const auto app = app_of("tool-" + when, "compat.lexer = { version = \"1.0.0\", try-prebuilt = true }");
            const std::string source = ".mcpp/.xlings/data/xpkgs/compat.lexer/1.0.0/mcpp.toml";
            app.write(source, s::read_file(app.at(source))
                      + std::format("\n[xlings.dependencies]\n\"xim:no-such-tool\" = {{ version = \"1.0.0\", when = \"{}\" }}\n", when));
            const auto r = app.mcpp({"run"}, f.options({{"MCPP_OFFLINE", "1"}}));
            expect(eq(r.status == 0, when == "build")) << when << "\n" << s::text(r);
            expect(eq(s::text(r).contains("no-such-tool"), when == "run")) << when << "\n" << s::text(r);
        }
    };

    "a cross build takes the library package of the target's system"_test[s::gcc][s::fresh_sandbox][aarch64_musl] = [] {
        // The files are fetched as that system's packages are: from an archive of the index entry, here one an
        // archive directory holds, into the provider's home of that system beneath this one.
        const auto f = make_fixture();
        const auto archives = f.tmp / "archives";
        fs::create_directories(archives);
        const auto packed = f.here.mcpp({"pack", "--from", "compat.base@1.0.0", "--target", "aarch64-linux-musl",
                                         "--pkg-format", "tar", "-o", archives.string() + "/"}, f.options());
        expect(fatal(e2e::succeeded(packed))) << "pack failed\n" << s::text(packed);
        const auto archive = fs::directory_iterator(archives)->path();
        add_to_index(f, "base", archive);
        s::project app{f.tmp / "cross", {
            {"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ncompat = { path = \"../index\" }\n\n"
                          "[targets.app]\nkind = \"bin\"\nmain = \"src/main.c\"\n\n[dependencies]\n"
                          "compat.base = { version = \"1.0.0\", try-prebuilt = true }\n"},
            {"src/main.c", "#include <base.h>\nint main(void) { return base_value() == 40 ? 0 : 1; }\n"}}};
        for (auto const& [path, text] : sources()) app.write(".mcpp/.xlings/data/xpkgs/" + path, text);
        const auto offline = f.options({{"MCPP_OFFLINE", "1"}, {"MCPP_ARCHIVES", archives.string()}});
        auto r = app.mcpp({"build", "--target", "aarch64-linux-musl"}, f.options({{"MCPP_OFFLINE", "1"}}));
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), "offline, and xim:base@1.0.0 is not in the store")) << s::text(r);
        expect(linked_from_source(app, "base")) << s::text(r);

        app.remove("target");
        r = app.mcpp({"build", "--target", "aarch64-linux-musl"}, offline);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), R"(Prebuilt base 1\.0\.0  native$)")) << s::text(r);
        expect(!linked_from_source(app, "base")) << s::text(r);
        const auto payload = f.home / "registry/systems/linux-aarch64/data/xpkgs/xim-x-base/1.0.0";
        expect(fs::is_regular_file(payload / "mcpp.toml"));
        // Nothing of it is registered where this machine's programs are.
        expect(!fs::exists(f.home / "registry/subos/default/bin/base"));

        // A payload left by an install that did not finish has its manifest and is not there: it is fetched again,
        // and offline with nothing to ask the package is built from source.
        const auto unfinished = [&] {
            fs::remove_all(payload / "lib");
            put(payload / ".xpkg-install.json", "{\"version\": \"1.0.0\", \"incomplete\": true}\n");
            app.remove("target");
        };
        unfinished();
        r = app.mcpp({"build", "--target", "aarch64-linux-musl"}, f.options({{"MCPP_OFFLINE", "1"}}));
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), "offline, and xim:base@1.0.0 is not in the store")) << s::text(r);
        unfinished();
        r = app.mcpp({"build", "--target", "aarch64-linux-musl"}, offline);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), R"(Prebuilt base 1\.0\.0  native$)")) << s::text(r);
        expect(fs::is_directory(payload / "lib")) << s::text(r);
    };

    "a dependency only one leg has is stated for its target, and a consumer of that leg resolves and checks it"_test[s::gcc][s::musl][s::fresh_sandbox] = [] {
        // SPEC-014 §4.8 and §4.11: `cdlib` needs `helper` on musl alone. The package states it for the
        // musl leg's target, and the version that leg was made with in the leg's table.
        auto f = make_fixture();
        f.index.write("pkgs/c/compat.cdlib.lua", entry("cdlib", "xim:cdlib@1.0.0"));
        f.index.write("pkgs/c/compat.helper.lua", entry("helper", ""));
        const std::vector<std::pair<std::string, std::string>> added{
            {"compat.helper/1.0.0/mcpp.toml",
             "[package]\nnamespace = \"compat\"\nname    = \"helper\"\nversion = \"1.0.0\"\n\n[targets.helper]\nkind = \"lib\"\n"},
            {"compat.helper/1.0.0/src/helper.c", "int helper_value(void) { return 2; }\n"},
            {"compat.cdlib/1.0.0/mcpp.toml",
             "[package]\nnamespace = \"compat\"\nname    = \"cdlib\"\nversion = \"1.0.0\"\n\n[targets.cdlib]\nkind = \"lib\"\n\n"
             "[target.'cfg(env = \"musl\")'.dependencies]\ncompat.helper = \"1.0.0\"\n\n"
             "[target.'cfg(env = \"musl\")'.build]\ncflags = [\"-DWITH_HELPER\"]\n"},
            {"compat.cdlib/1.0.0/src/cdlib.c",
             "#ifdef WITH_HELPER\nint helper_value(void);\nint cd_value(void) { return 5 + helper_value(); }\n"
             "#else\nint cd_value(void) { return 7; }\n#endif\n"},
        };
        const auto add_sources = [&](s::project& p) {
            for (auto const& [path, text] : added) p.write(".mcpp/.xlings/data/xpkgs/" + path, text);
        };
        add_sources(f.here);
        const auto out = f.package("cdlib");
        fs::create_directories(out.parent_path());
        const auto packed = f.here.mcpp({"pack", "--from", "compat.cdlib@1.0.0", "--target", "x86_64-linux-musl",
                                         "--target", "x86_64-linux-gnu", "--pkg-format", "dir", "-o", out.string()},
                                        f.options());
        expect(fatal(e2e::succeeded(packed))) << "pack failed\n" << s::text(packed);
        const auto manifest = s::read_file(out / "mcpp.toml");
        expect(!e2e::contains(manifest, "\n[dependencies]\n")) << manifest;
        expect(e2e::contains(manifest, "env = \"musl\"))'.dependencies]\ncompat.helper = \"1.0.0\"\n")) << manifest;
        expect(e2e::contains(manifest, "dependencies = [\"compat.helper@1.0.0\"]")) << manifest;

        const auto uses = [&](std::string_view name, std::string_view dependency) {
            s::project app{f.tmp / name, {
                {"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[indices]\n"
                                          "compat = {{ path = \"../index\" }}\n\n[targets.app]\nkind = \"bin\"\n"
                                          "main = \"src/main.c\"\n\n[dependencies]\n{}\n", dependency)},
                {"src/main.c", "int cd_value(void);\nint main(void) { return cd_value() == 7 ? 0 : 1; }\n"}}};
            add_sources(app);
            return app;
        };
        const auto built = [&](s::project& app, std::string_view target) {
            app.remove("target");
            const auto r = app.mcpp({"run", "--target", std::string(target)}, f.options());
            expect(e2e::succeeded(r)) << target << "\n" << s::text(r);
            return s::text(r);
        };
        auto asked = uses("asked", "compat.cdlib = { version = \"1.0.0\", try-prebuilt = true }");
        for (std::string_view target : {"x86_64-linux-musl", "x86_64-linux-gnu"}) {
            const auto said = built(asked, target);
            expect(s::has_line(said, R"(Prebuilt cdlib 1\.0\.0  native)")) << said;
            expect(!linked_from_source(asked, "cdlib")) << said;
            expect(linked_from_source(asked, "helper") == target.ends_with("musl")) << said;
        }
        auto taken = uses("taken", std::format("compat.cdlib = {{ path = \"{}\" }}", out.generic_string()));
        built(taken, "x86_64-linux-musl");
        expect(linked_from_source(taken, "helper"));
        built(taken, "x86_64-linux-gnu");
        expect(!linked_from_source(taken, "helper"));
        auto source = uses("from-source", "compat.cdlib = \"1.0.0\"");
        built(source, "x86_64-linux-musl");

        // The leg's own version is checked by the consumer of that leg, and by no other.
        restate(f, "cdlib", "dependencies = ", "dependencies = [\"compat.helper@1.1.0\"]");
        const auto musl = built(asked, "x86_64-linux-musl");
        expect(s::has_line(musl, R"(Source cdlib 1\.0\.0  the prebuilt was made with compat\.helper 1\.1\.0, this build has 1\.0\.0$)")) << musl;
        const auto gnu = built(asked, "x86_64-linux-gnu");
        expect(s::has_line(gnu, R"(Prebuilt cdlib 1\.0\.0  native)")) << gnu;
    };

    "a library package that does not serve the build is built from source, and the build says why"_test[s::gcc][s::fresh_sandbox] = [] {
        const auto f = make_fixture();
        const auto original = s::read_file(f.package("text") / "mcpp.toml");
        auto app = consumer(f, "app", kAsked);
        // What a package of the store states does not change under one version, so a change made here is
        // planned from a build directory that has nothing.
        const auto says = [&](const std::string& why, std::string_view what, s::project& project) {
            project.remove("target");
            const auto r = project.mcpp({"run"}, f.options());
            expect(e2e::succeeded(r)) << what << "\n" << s::text(r);
            expect(s::has_line(s::text(r), "Source text 1\\.0\\.0  " + why + "$")) << what << "\n" << s::text(r);
            expect(linked_from_source(project, "impl")) << what;
            put(f.package("text") / "mcpp.toml", original);
        };
        const auto restated = [&](const std::string& prefix, const std::string& line, const std::string& why) {
            restate(f, "text", prefix, line);
            says(why, line, app);
        };
        restated("format", "format        = 2", "it needs a newer mcpp");
        restated("source_sha256", std::format("source_sha256 = \"{}\"", std::string(64, 'b')),
                 "the prebuilt was made from another source");
        restated("dependencies", "dependencies  = [\"compat.base@1.1.0\"]",
                 R"(the prebuilt was made with compat\.base 1\.1\.0, this build has 1\.0\.0)");
        restated("requires", "requires = [\"glibc >=99\"]", "it needs glibc >=99, this build has [0-9.]+");
        restated("requires", "requires = [\"libstdc++ >=99\"]", R"(it needs libstdc\+\+ >=99, this build has [0-9]+)");
        restated("requires", "requires = [\"msvc >=19\"]", "it needs msvc >=19, this build has no msvc");
        restated("requires", "requires = [\"msvc-crt ==mt\"]", "it needs msvc-crt ==mt, this build has no msvc-crt");
        restated("requires", "requires = [\"c++ >=26\"]", "it needs c\\+\\+ >=26, this build has 23");
        restated("requires", "requires = [\"macos >=14\"]",
                 "it needs macos >=14, this build has no rule for that name in this mcpp");
        put(f.package("text") / "mcpp.toml", original.substr(0, original.find("[distribution]")));
        says("it states no \\[distribution\\]", "a package that no `mcpp pack` wrote", app);
        restated("features", "features      = [\"loud\"]", "the prebuilt has feature 'loud', which defines TEXT_LOUD");
        restated("features", "features      = [\"extra\"]", "the prebuilt has feature 'extra', which needs compat\\.more");
        put(f.package("text") / "mcpp.toml", "no manifest\n");
        says("xim:text@1\\.0\\.0 is no library package: .*", "a file that is no manifest", app);
        {
            // What the source states for a program of the consumer is in no library package (SPEC-004 §22); the table
            // of its interface is the packer's own.
            const std::string at = ".mcpp/.xlings/data/xpkgs/compat.text/1.0.0/mcpp.toml";
            auto stated = consumer(f, "stated", kAsked);
            const auto manifest = stated.read(at) + "\n[package.metadata.interface]\nheaders = [\"a.h\"]\n";
            stated.write(at, manifest);
            const auto taken = stated.mcpp({"run"}, f.options());
            expect(s::has_line(s::text(taken), R"(Prebuilt text 1\.0\.0  native)")) << s::text(taken);
            stated.write(at, manifest + "\n[package.metadata.demo]\nword = \"a\"\n");
            says("the prebuilt does not hold its metadata 'demo'", "a table that a build program reads", stated);
        }
        restated("requires", "requires = [\"frob >=1\"]",
                 "it needs frob >=1, this build has no rule for that name in this mcpp");
        {
            const auto leg = s::read_file(f.package("text") / "mcpp.toml");
            auto renamed = leg;
            const auto at = renamed.find("[distribution.legs.");
            expect(fatal(at != std::string::npos)) << leg;
            renamed.replace(at, renamed.find(']', at) - at, "[distribution.legs.\"aarch64-linux-gnu\"");
            put(f.package("text") / "mcpp.toml", renamed);
            says("the prebuilt has no x86_64-linux", "another target's leg", app);
        }

        auto wide = consumer(f, "wide", "compat.text = { version = \"1.0.0\", try-prebuilt = true, features = [\"wide\"] }");
        says("the prebuilt has no feature 'wide'", "a feature the package lacks", wide);
        auto defines = consumer(f, "defines",
                                "compat.text = { version = \"1.0.0\", try-prebuilt = true, defines = { TEXT_WIDTH = 2 } }");
        says("this build defines TEXT_WIDTH for it", "another value of its macro", defines);
        auto dialect = consumer(f, "dialect", kAsked, "\n[build]\ndialect_cxxflags = [\"-fno-operator-names\"]\n");
        says("this build compiles the whole graph with -fno-operator-names", "a flag of the whole graph", dialect);
        auto patched = consumer(f, "patched",
                                "compat.text = { version = \"1.0.0\", try-prebuilt = true, patches = [\"patches/one.patch\"] }");
        patched.write("patches/one.patch", "--- a/src/impl.cpp\n+++ b/src/impl.cpp\n@@ -1,4 +1,5 @@\n module;\n"
                                           " #include <base.h>\n module text;\n int text_value() { return base_value() + 2; }\n"
                                           "+// patched\n");
        says("this build patches it", "a patch of the dependency", patched);

        // A package of images alone, for a program of this system (SPEC-014 §4.10): each condition of its
        // interface that fails is the reason. `base` has nothing below it, so one condition fails at a time.
        const auto baseOriginal = s::read_file(f.package("base") / "mcpp.toml");
        auto cbase = consumer(f, "cbase", "compat.base = { version = \"1.0.0\", try-prebuilt = true }");
        cbase.write("src/main.cpp", "#include <base.h>\nextern \"C\" int base_alias(void);\n"
                                    "int main() { return base_value() == 40 && base_alias() == 40 ? 0 : 1; }\n");
        // The source built then links with what it states: the refusal of its images took its flags with it.
        const std::string source = ".mcpp/.xlings/data/xpkgs/compat.base/1.0.0/mcpp.toml";
        cbase.write(source, cbase.read(source) + "\n[build]\nldflags = [\"-Wl,--defsym=base_alias=base_value\"]\n");
        const auto images = [&](std::string_view completeOn, std::string_view image, std::string_view compiler,
                                std::string_view requires_, const std::string& why) {
            auto manifest = baseOriginal;
            for (std::size_t at; (at = manifest.find("x86_64-linux-gnu")) != std::string::npos;)
                manifest.replace(at, std::string_view("x86_64-linux-gnu").size(), "x86_64-openkal");
            if (!requires_.empty()) {
                const auto at = manifest.find("\nrequires", manifest.find("[distribution.legs."));
                expect(fatal(at != std::string::npos)) << manifest;
                manifest.replace(at + 1, manifest.find('\n', at + 1) - at - 1, std::format("requires = [{}]", requires_));
            }
            manifest += std::format("\n[distribution.interface]\nleg          = \"openkal\"\ninclude_dirs = [\"include\"]\n"
                                    "sources      = []\nimages       = [\"shared/{}\"]\n"
                                    "carrier      = {{ name = \"carrier\", version = \"^1.0.0\" }}\n"
                                    "complete_on  = [\"{}\"]\ncompilers    = [\"{}\"]\n", image, completeOn, compiler);
            put(f.package("base") / "mcpp.toml", manifest);
            cbase.remove("target");
            const auto r = cbase.mcpp({"run"}, f.options());
            expect(e2e::succeeded(r)) << why << "\n" << s::text(r);
            expect(s::has_line(s::text(r), "Source base 1\\.0\\.0  " + why + "$")) << why << "\n" << s::text(r);
            put(f.package("base") / "mcpp.toml", baseOriginal);
        };
        fs::create_directories(f.package("base") / "lib/x86_64-openkal/shared");
        put(f.package("base") / "lib/x86_64-openkal/shared/libbase.okso", "an image\n");
        images("windows", "libbase.okso", "gcc", "", "its interface is not complete on linux");
        images("linux", "libnone.okso", "gcc", "", "it has no image for x86_64");
        images("linux", "libbase.okso", "clang", "", "its interface is compiled by clang, and this build uses gcc");
        images("linux", "libbase.okso", "gcc", "\"c++ >=26\"",
               "its interface is c\\+\\+ >=26 and this build is c\\+\\+23");

        // A library it uses that has no interface keeps a package from its own.
        {
            auto manifest = original;
            for (std::size_t at; (at = manifest.find("x86_64-linux-gnu")) != std::string::npos;)
                manifest.replace(at, std::string_view("x86_64-linux-gnu").size(), "x86_64-openkal");
            manifest += "\n[distribution.interface]\nleg          = \"openkal\"\ninclude_dirs = [\"interface\"]\n"
                        "sources      = []\nimages       = [\"shared/libtext.okso\"]\n"
                        "carrier      = { name = \"carrier\", version = \"^1.0.0\" }\ncomplete_on  = [\"linux\"]\n";
            put(f.package("text") / "mcpp.toml", manifest);
            fs::create_directories(f.package("text") / "lib/x86_64-openkal/shared");
            put(f.package("text") / "lib/x86_64-openkal/shared/libtext.okso", "an image\n");
            says("it needs compat\\.base@1\\.0\\.0, which has no interface for programs of a system",
                 "a library below without an interface", app);
        }

        // The index names none.
        f.index.write("pkgs/c/compat.text.lua", entry("text", ""));
        auto none = consumer(f, "none", kAsked);
        says("the index names no prebuilt of it", "no key", none);
        const auto facts = none.mcpp({"why", "features", "--format", "json"}, f.options());
        expect(e2e::contains(s::text(facts), "the index names no prebuilt of it")) << s::text(facts);
        f.index.write("pkgs/c/compat.text.lua", entry("text", "xim:text@1.0.0"));

        // A `path` dependency has no index entry to name a prebuilt: the build says so, and the packages it needs
        // are still taken. One that is a library package itself has nothing to take in its place.
        s::project local{f.tmp / "local", {
            {"mcpp.toml", "[package]\nname    = \"local\"\nversion = \"0.1.0\"\n\n[targets.local]\nkind = \"lib\"\n\n"
                          "[dependencies]\ncompat.text = \"1.0.0\"\n"},
            {"src/local.cpp", "int local_value() { return 1; }\n"}}};
        auto bypath = consumer(f, "bypath", "local = { path = \"../local\", try-prebuilt = true }\ncompat.text = \"1.0.0\"");
        const auto said = bypath.mcpp({"run"}, f.options());
        expect(fatal(e2e::succeeded(said))) << s::text(said);
        expect(s::has_line(s::text(said), R"(Source local 0\.1\.0  it is a path dependency, which no index names a prebuilt of$)"))
            << s::text(said);
        expect(s::has_line(s::text(said), R"(Prebuilt text 1\.0\.0  native)")) << s::text(said);
        const auto why = bypath.mcpp({"why", "features", "--format", "json"}, f.options());
        expect(e2e::contains(s::text(why), "it is a path dependency")) << s::text(why);
        auto packaged = consumer(f, "packaged", std::format("compat.base = {{ path = \"{}\", try-prebuilt = true }}",
                                                            f.package("base").generic_string()));
        packaged.write("src/main.cpp", "#include <base.h>\nint main() { return base_value() == 40 ? 0 : 1; }\n");
        const auto taken = packaged.mcpp({"run"}, f.options());
        expect(fatal(e2e::succeeded(taken))) << s::text(taken);
        expect(s::no_line(s::text(taken), "Source base ")) << s::text(taken);

        // Offline, and not in the store.
        fs::remove_all(f.package("text"));
        auto offline = consumer(f, "offline", kAsked);
        const auto r = offline.mcpp({"run"}, f.options({{"MCPP_OFFLINE", "1"}}));
        expect(e2e::succeeded(r)) << s::text(r);
        expect(s::has_line(s::text(r), R"(Source text 1\.0\.0  offline, and xim:text@1\.0\.0 is not in the store)")) << s::text(r);
    };

    "a program that links a packaged shared library with a C++ interface takes the process's C++ run-time"_test[s::gcc][s::fresh_sandbox] = [] {
        const auto f = make_fixture();
        f.index.write("pkgs/c/compat.shout.lua", entry("shout", "xim:shout@1.0.0"));
        f.here.write(".mcpp/.xlings/data/xpkgs/compat.shout/1.0.0/mcpp.toml",
                     "[package]\nnamespace = \"compat\"\nname    = \"shout\"\nversion = \"1.0.0\"\n\n"
                     "[targets.shout]\nkind = \"shared\"\n");
        f.here.write(".mcpp/.xlings/data/xpkgs/compat.shout/1.0.0/src/shout.cppm",
                     "export module shout;\nexport int shout_value() { return 42; }\n");
        const auto out = f.package("shout");
        fs::create_directories(out.parent_path());
        const auto packed = f.here.mcpp({"pack", "--from", "compat.shout@1.0.0", "--pkg-format", "dir", "-o", out.string()},
                                        f.options());
        expect(fatal(e2e::succeeded(packed))) << "pack failed\n" << s::text(packed);

        s::project app{f.tmp / "shouting", {
            {"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ncompat = { path = \"../index\" }\n\n"
                          "[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n[dependencies]\n"
                          "compat.shout = { version = \"1.0.0\", try-prebuilt = true }\n"},
            {"src/main.cpp", "import shout;\nint main() { return shout_value() == 42 ? 0 : 1; }\n"}}};
        for (auto const* file : {"mcpp.toml", "src/shout.cppm"}) {
            const auto at = std::string(".mcpp/.xlings/data/xpkgs/compat.shout/1.0.0/") + file;
            app.write(at, f.here.read(at));
        }
        const auto r = app.mcpp({"run"}, f.options());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), R"(Prebuilt shout 1\.0\.0  native, libstdc\+\+)")) << s::text(r);
        std::vector<fs::path> programs;
        for (auto const& entry : fs::recursive_directory_iterator(app.at("target")))
            if (entry.is_regular_file() && entry.path().filename() == "app") programs.push_back(entry.path());
        expect(fatal(!programs.empty())) << s::text(r);
        expect(std::ranges::contains(s::read_header(programs.front()).needed, "libstdc++.so.6")) << s::text(r);

        // A library that holds a copy of the run-time of its own leaves the program as it was.
        f.here.write(".mcpp/.xlings/data/xpkgs/compat.shout/1.0.0/mcpp.toml",
                     "[package]\nnamespace = \"compat\"\nname    = \"shout\"\nversion = \"1.0.0\"\n\n"
                     "[targets.shout]\nkind = \"shared\"\n\n[build]\ncxx_runtime = { shared = \"self-contained\" }\n");
        fs::remove_all(out);
        const auto own = f.here.mcpp({"pack", "--from", "compat.shout@1.0.0", "--pkg-format", "dir", "-o", out.string()},
                                     f.options());
        expect(fatal(e2e::succeeded(own))) << "pack failed\n" << s::text(own);
        app.remove("target");
        const auto again = app.mcpp({"run"}, f.options());
        expect(fatal(e2e::succeeded(again))) << s::text(again);
        for (auto const& entry : fs::recursive_directory_iterator(app.at("target")))
            if (entry.is_regular_file() && entry.path().filename() == "app")
                expect(!std::ranges::contains(s::read_header(entry.path()).needed, "libstdc++.so.6")) << s::text(again);
    };

    "what a package states for itself stays where a replaced source published the same"_test[s::gcc][s::fresh_sandbox] = [] {
        const auto f = make_fixture();
        // `other` uses nothing of `text`, and states what `base`'s source publishes: its headers.
        const auto headers = (f.tmp / "stated/.mcpp/.xlings/data/xpkgs/compat.base/1.0.0/include").generic_string();
        constexpr std::string_view uses = "#include <base.h>\n#ifndef SHARED_WORD\n#error \"the word this package states is gone\"\n#endif\n";
        const auto build = std::format("\n[build]\ninclude_dirs = [\"{}\"]\ncflags = [\"-DSHARED_WORD\"]\ncxxflags = [\"-DSHARED_WORD\"]\n", headers);
        s::project other{f.tmp / "other", {
            {"mcpp.toml", "[package]\nname    = \"other\"\nversion = \"0.1.0\"\n\n[targets.other]\nkind = \"lib\"\n" + build},
            {"src/other.c", std::string(uses) + "int other_value(void) { return 1; }\n"}}};
        auto app = consumer(f, "stated", std::string(kAsked) + "\nother = { path = \"../other\" }", build);
        app.write("src/main.cpp", std::string(uses) + "import text;\nint main() { return text_value() == 42 ? 0 : 1; }\n");
        const auto r = app.mcpp({"run"}, f.options());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), R"(Prebuilt text 1\.0\.0  native)")) << s::text(r);
    };

    "a library package taken by path is held to the ranges of the leg it links"_test[s::gcc][s::fresh_sandbox] = [] {
        const auto f = make_fixture();
        s::project app{f.tmp / "by-path", {
            {"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\n"
                                      "main = \"src/main.c\"\n\n[dependencies]\ncompat.base = {{ path = \"{}\" }}\n",
                                      f.package("base").generic_string())},
            {"src/main.c", "#include <base.h>\nint main(void) { return base_value() == 40 ? 0 : 1; }\n"}}};
        auto r = app.mcpp({"run"}, f.options());
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        restate(f, "base", "requires", "requires = [\"glibc >=99\"]");
        app.remove("target");
        r = app.mcpp({"build"}, f.options());
        expect(!e2e::succeeded(r) && e2e::contains(s::text(r), "no prebuilt artifact matches")
               && s::has_line(s::text(r), "glibc +needs >=99, this build has")) << s::text(r);
    };
}};

}  // namespace
