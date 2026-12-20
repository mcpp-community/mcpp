// A path dependency's identity is its manifest's; the resolved graph is recorded and printed
// (formerly tests/e2e/679, 682).
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

bool failed(const e2e::outcome& r) { return r.started && r.status != 0; }

// The first resolution.json under `root` outside the build programs' trees.
std::optional<fs::path> resolution(const fs::path& root) {
    for (const auto& f : s::find_files(root, "resolution\\.json"))
        if (f.generic_string().find("/.build-mcpp/") == std::string::npos) return f;
    return std::nullopt;
}

E2E identity{"identity", s::home_fixture, [] {
    "679 a path dependency takes its manifests identity"_test = [] {
        // A `path` or `git` dependency's identity is the one its manifest declares, whatever key
        // reached it: one package, compiled once, recorded with both keys; two identities over one
        // source are refused before scanning; a namespace mismatch is one grouped warning.
        const auto tmp = s::case_dir();
        const std::string fw_manifest = "[package]\nnamespace = \"huxdemo\"\nname      = \"fw\"\nversion   = \"0.1.0\"\n[targets.fw]\nkind = \"lib\"\n";
        const std::string fw_module = "export module fw;\nexport int fw_anchor() { return 7; }\n";
        const std::string comp_manifest = "[package]\nnamespace = \"huxdemo\"\nname      = \"comp\"\nversion   = \"0.1.0\"\n[targets.comp]\nkind = \"lib\"\n[dependencies]\nfw = { path = \"../fw\" }\n";
        const std::string comp_module = "export module comp;\nimport fw;\nexport int comp_anchor() { return fw_anchor(); }\n";
        const std::string main = "import fw;\nimport comp;\nint main() { return fw_anchor() + comp_anchor() == 14 ? 0 : 1; }\n";
        s::project{tmp / "fw", {{"mcpp.toml", fw_manifest}, {"src/fw.cppm", fw_module}}};
        s::project comp{tmp / "comp", {{"mcpp.toml", comp_manifest}, {"src/comp.cppm", comp_module}}};
        s::project app{tmp / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n[dependencies]\nhuxdemo.fw   = { path = \"../fw\" }\nhuxdemo.comp = { path = \"../comp\" }\n"},
                                     {"src/main.cpp", main}}};
        auto a = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(a))) << "A: build failed";
        expect(fatal(e2e::succeeded(app.mcpp({"run"})))) << "A: the program did not exit 0";
        expect(s::no_line(s::text(a), "declared identity is used|that identity is used")) << "A: a bare key produced an identity warning";
        // A bare key over another namespace is a deprecated reading (design 2026-12-18 D14).
        expect(e2e::contains(s::text(a), "the bare dependency key `fw` for huxdemo.fw is deprecated since mcpp")) << "A: the bare key's reading was not reported as deprecated";
        expect(e2e::contains(s::text(a), "Write `huxdemo.fw = { path = \"../fw\" }` instead")) << "A: the deprecation does not name the key to write";
        std::size_t units = 0;
        for (const auto& f : s::find_files(app.at("target"), "fw\\.m\\.o"))
            if (f.generic_string().find("/obj/") != std::string::npos) ++units;
        expect(eq(units, std::size_t{1})) << "A: fw.cppm compiled " << units << " times";
        const auto json = resolution(app.at("target"));
        expect(fatal(json.has_value())) << "A: no resolution.json";
        std::string keys;
        {
            const auto doc = s::json_file(*json);
            std::vector<nlohmann::json> fws;
            for (const auto& p : doc["graph"]["packages"])
                if (p["package"]["name"] == "fw") fws.push_back(p);
            keys = std::to_string(fws.size());
            if (!fws.empty()) {
                std::vector<std::string> ks;
                for (const auto& r : fws[0]["requested_by"]) ks.push_back(r["key"].get<std::string>());
                std::ranges::sort(ks);
                keys += " ";
                for (std::size_t i = 0; i < ks.size(); ++i) keys += (i ? " " : "") + ks[i];
            }
        }
        expect(eq(keys, std::string{"1 fw huxdemo.fw"})) << "A: graph record reads '" << keys << "'";

        comp.write("mcpp.toml", "[package]\nnamespace = \"huxdemo\"\nname      = \"comp\"\nversion   = \"0.1.0\"\n[targets.comp]\nkind = \"lib\"\n[dependencies]\nhuxdemo.fw = { path = \"../fw\" }\n");
        app.remove("target");
        auto b = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(b))) << "B: build failed";
        expect(s::lacks(s::text(b), "declared identity is used")) << "B: matching keys produced an identity warning";

        s::project{tmp / "nons/fw", {{"mcpp.toml", "[package]\nname = \"fw\"\nversion = \"0.1.0\"\n[targets.fw]\nkind = \"lib\"\n"}, {"src/fw.cppm", fw_module}}};
        s::project nons{tmp / "nons/app", {{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n[dependencies]\na.fw = { path = \"../fw\" }\nb.fw = { path = \"../fw\" }\n"},
                                           {"src/main.cpp", "import fw;\nint main() { return 0; }\n"}}};
        auto c = nons.mcpp({"build"});
        expect(fatal(failed(c))) << "C: two identities over one source built";
        expect(e2e::contains(s::text(c), "one source is reached as two packages")) << "C: the refusal does not name the two identities";
        expect(s::no_line(s::text(c), "already provided|is provided by package")) << "C: the refusal came from the scanner, not before scanning";

        // D: comp (bare `fw` key again) and fw both reached under acme while they declare huxdemo.
        s::project grp{tmp / "grp/app", {{"libs/fw/mcpp.toml", fw_manifest}, {"libs/fw/src/fw.cppm", fw_module},
                                         {"libs/comp/mcpp.toml", comp_manifest}, {"libs/comp/src/comp.cppm", comp_module},
                                         {"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n[dependencies]\nacme.fw   = { path = \"libs/fw\" }\nacme.comp = { path = \"libs/comp\" }\n"},
                                         {"src/main.cpp", main}}};
        auto d = grp.mcpp({"build"});
        expect(fatal(e2e::succeeded(d))) << "D: build failed";
        const auto warned = s::lines_with(s::text(d), "declared identity is used");
        expect(fatal(eq(warned.size(), std::size_t{1}))) << "D: expected one grouped warning, saw " << warned.size();
        expect(e2e::contains(warned[0], "mcpp.toml names 2 dependencies in namespace acme")) << "D: the warning does not name the manifest by its relative path and the count";
        expect(e2e::contains(warned[0], "declare huxdemo")) << "D: the warning does not name the declared namespace";
        expect(e2e::contains(warned[0], "acme.fw") && e2e::contains(warned[0], "acme.comp")) << "D: the warning does not list the keys";
        expect(e2e::contains(s::text(d), "in namespace huxdemo, for example `huxdemo.comp = { path = \"libs/comp\" }`")) << "D: the hint is not written in TOML";
        expect(s::lacks(s::text(d), "libs/comp/mcpp.toml names")) << "D: the bare key inside libs/comp was reported";
    };

    "682 why deps prints the resolved graph"_test = [] {
        // `resolution.json` records the resolved dependency graph and `mcpp why deps` prints it,
        // path dependencies included.
        const auto tmp = s::case_dir();
        s::project{tmp / "fw", {{"mcpp.toml", "[package]\nnamespace = \"demo\"\nname = \"fw\"\nversion = \"0.1.0\"\n[targets.fw]\nkind = \"lib\"\n"},
                                {"src/fw.cppm", "export module fw;\nexport int fw_anchor() { return 41; }\n"}}};
        s::project app{tmp / "app", {{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n[dependencies]\ndemo.fw = { path = \"../fw\" }\n"},
                                     {"src/main.cpp", "import fw;\nint main() { return fw_anchor() == 41 ? 0 : 1; }\n"}}};
        expect(fatal(e2e::succeeded(app.mcpp({"build"})))) << "build failed";
        auto why = app.mcpp({"why", "deps"});
        expect(fatal(e2e::succeeded(why))) << "A: why deps failed";
        expect(s::has_line(s::text(why), "^dependency graph:")) << "A: no graph section";
        expect(e2e::contains(s::text(why), "demo.fw@0.1.0")) << "A: the path dependency is not listed";
        expect(e2e::contains(s::text(why), "requested by mcpplibs.app@0.1.0 as 'demo.fw' in [dependencies]")) << "A: the request is not listed";
        expect(e2e::contains(s::text(why), "linked static (default)")) << "A: the link form is not listed";
        const auto json = resolution(app.at("target"));
        expect(fatal(json.has_value())) << "B: no resolution.json";
        const auto doc = s::json_file(*json);
        expect(eq(doc["schema_version"].get<int>(), 2)) << "B: schema_version";
        expect(doc.contains("toolchain") && doc.contains("runtime")) << "B: the record lacks toolchain or runtime";
        const auto& pkgs = doc["graph"]["packages"];
        expect(fatal(!pkgs.empty())) << "B: no packages";
        expect(pkgs[0]["root"] == true && pkgs[0]["requested_by"].empty()) << "B: the first package is not the root: " << pkgs[0].dump();
        std::vector<nlohmann::json> fw;
        for (const auto& p : pkgs)
            if (p["package"]["canonical"] == "demo.fw@0.1.0") fw.push_back(p);
        expect(eq(fw.size(), std::size_t{1})) << "B: demo.fw@0.1.0 recorded " << fw.size() << " times";
        expect(!fw.empty() && fw[0]["package"]["source"].get<std::string>().starts_with("path+")) << "B: the path dependency's source is not path+";
    };

    "1088 a key that takes a package by a name two packages bear is refused"_test = [] {
        // mcpp#1088, design 2026-12-18 D14. `i18n = { path = ... }` reaches a manifest declaring
        // xlings.i18n while luban.i18n is in the graph too: the key took the package by the name
        // the two bear, and one of them was lost at the link. The refusal names both identities
        // and the key to write; written as the identity, the graph builds.
        const auto tmp = s::case_dir();
        auto lib = [](const fs::path& dir, std::string_view ns, int value) {
            s::project p{dir, {}};
            p.write("mcpp.toml", std::format("[package]\nnamespace = \"{}\"\nname      = \"i18n\"\nversion   = \"0.1.0\"\n[targets.i18n]\nkind = \"lib\"\n", ns));
            p.write("src/i18n.cppm", std::format("export module {0}.i18n;\nexport int {0}_tr() {{ return {1}; }}\n", ns, value));
        };
        s::project app{tmp / "app", {
            {"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n[dependencies]\ni18n = { path = \"modules/i18n\" }\nluban.i18n = { path = \"base/i18n\" }\n"},
            {"src/main.cpp", "import xlings.i18n;\nimport luban.i18n;\nint main() { return xlings_tr() + luban_tr() == 3 ? 0 : 1; }\n"}}};
        lib(tmp / "app/modules/i18n", "xlings", 1);
        lib(tmp / "app/base/i18n", "luban", 2);
        e2e::expect_diagnostic("\\[dependency-key-identity\\]");
        auto r = app.mcpp({"build"});
        expect(fatal(failed(r))) << "A: a key over a name two packages bear was taken";
        expect(e2e::contains(s::text(r), "[dependency-key-identity]")) << "A: the refusal carries no reason: " << s::text(r);
        expect(e2e::contains(s::text(r), "names mcpplibs.i18n, and the manifest it reaches declares xlings.i18n")) << "A: the refusal does not name both identities: " << s::text(r);
        expect(e2e::contains(s::text(r), "`xlings.i18n = { path = \"modules/i18n\" }`")) << "A: the refusal does not name the key to write: " << s::text(r);
        app.write("mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n[dependencies]\nxlings.i18n = { path = \"modules/i18n\" }\nluban.i18n = { path = \"base/i18n\" }\n");
        auto b = app.mcpp({"run"});
        expect(e2e::succeeded(b)) << "B: the keys written as identities do not build: " << s::text(b);
    };

    "1095 an immutable dependency's headers are system headers and a path dependency's are not"_test[s::gcc][s::fresh_sandbox] = [] {
        // mcpp#1095, design 2026-12-18 D17. A consumer compiling with `-Wall -Werror` does not fail
        // on a header of an index dependency: its directories arrive as `-isystem`, after every
        // `-I`. A path dependency is the project's own code, so the same header there is still
        // diagnosed.
        const auto tmp = s::case_dir();
        (void)s::case_home(s::home::inherited);
        const std::string header = "#pragma once\ninline int noisy() { int unused = 0; return 1; }\n";
        s::project index(tmp / "index", {{"pkgs/n/r1095.noisy.lua", R"(package = {
    spec = "1",
    namespace = "r1095",
    name = "noisy",
    description = "a header that warns",
    licenses = {"MIT"},
    type = "package",
    xpm = {
        linux   = { ["1.0.0"] = { url = "https://example.invalid/noisy-1.0.0.tar.gz", sha256 = "1111111111111111111111111111111111111111111111111111111111111111" } },
        macosx  = { ["1.0.0"] = { url = "https://example.invalid/noisy-1.0.0.tar.gz", sha256 = "1111111111111111111111111111111111111111111111111111111111111111" } },
        windows = { ["1.0.0"] = { url = "https://example.invalid/noisy-1.0.0.tar.gz", sha256 = "1111111111111111111111111111111111111111111111111111111111111111" } },
    },
    mcpp = "noisy-1.0.0/mcpp.toml",
}
)"}});
        const std::string lib = "[package]\nnamespace = \"r1095\"\nname      = \"noisy\"\nversion   = \"1.0.0\"\n[build]\ninclude_dirs = [\"include\"]\n[targets.noisy]\nkind = \"lib\"\n";
        s::project app(tmp / "app", {
            {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\nr1095 = {{ path = \"{}\" }}\n\n[dependencies]\nr1095.noisy = \"1.0.0\"\n\n[build]\ncxxflags = [\"-Wall\", \"-Werror\"]\n", index.dir().generic_string())},
            {"src/main.cpp", "#include <noisy.h>\nint main() { return noisy() == 1 ? 0 : 1; }\n"}});
        app.write(".mcpp/.xlings/data/xpkgs/r1095.noisy/1.0.0/noisy-1.0.0/mcpp.toml", lib);
        app.write(".mcpp/.xlings/data/xpkgs/r1095.noisy/1.0.0/noisy-1.0.0/include/noisy.h", header);
        app.write(".mcpp/.xlings/data/xpkgs/r1095.noisy/1.0.0/noisy-1.0.0/src/noisy.cpp", "int noisy_anchor() { return 0; }\n");
        auto r = app.mcpp({"run"}, {.where = s::home::inherited});
        expect(e2e::succeeded(r)) << "A: the index dependency's header failed the consumer's -Werror: " << s::text(r);

        // The same package by path is the project's own code.
        s::project local(tmp / "local", {{"mcpp.toml", lib}, {"include/noisy.h", header}, {"src/noisy.cpp", "int noisy_anchor() { return 0; }\n"}});
        app.write("mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[dependencies]\nr1095.noisy = { path = \"../local\" }\n\n[build]\ncxxflags = [\"-Wall\", \"-Werror\"]\n");
        e2e::expect_diagnostic("unused variable");
        auto b = app.mcpp({"build"}, {.where = s::home::inherited});
        expect(failed(b)) << "B: the path dependency's header was not diagnosed";
        expect(e2e::contains(s::text(b), "unused")) << "B: " << s::text(b);
    };

    "1098 the members of one index archive are one source in every copy"_test[s::gcc][s::fresh_sandbox] = [] {
        // mcpp#1098, design 2026-12-18 D12. Two index entries name one archive (Form A, one
        // repository) and each is unpacked apart. Inside it, `a` and `b` reach `common` by path,
        // and `b` reaches `a` by path while the application asks for `a` by version. The member is
        // the archive's at a relative path, whichever copy it was read from: no source override is
        // reported, `common` is compiled once, and the request by version and the path edge name
        // one package because the entry of that version is the same archive.
        const auto tmp = s::case_dir();
        (void)s::case_home(s::home::inherited);
        const std::string sha(64, 'a');
        auto descriptor = [&](std::string_view name) {
            return std::format(R"(package = {{
    spec = "1",
    namespace = "r1098",
    name = "{0}",
    description = "a member of one repository's archive",
    licenses = {{"MIT"}},
    type = "package",
    xpm = {{
        linux   = {{ ["1.0.0"] = {{ url = "https://example.invalid/repo-1.0.0.tar.gz", sha256 = "{1}" }} }},
        macosx  = {{ ["1.0.0"] = {{ url = "https://example.invalid/repo-1.0.0.tar.gz", sha256 = "{1}" }} }},
        windows = {{ ["1.0.0"] = {{ url = "https://example.invalid/repo-1.0.0.tar.gz", sha256 = "{1}" }} }},
    }},
    mcpp = "repo-1.0.0/{0}/mcpp.toml",
}}
)", name, sha);
        };
        s::project index(tmp / "index", {{"pkgs/a/r1098.a.lua", descriptor("a")}, {"pkgs/b/r1098.b.lua", descriptor("b")}});
        auto member = [](std::string_view name, std::string_view deps) {
            return std::format("[package]\nnamespace = \"r1098\"\nname      = \"{0}\"\nversion   = \"1.0.0\"\n[targets.{0}]\nkind = \"lib\"\n[dependencies]\n{1}", name, deps);
        };
        s::project app(tmp / "app", {
            {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\nr1098 = {{ path = \"{}\" }}\n\n[dependencies]\nr1098.a = \"1.0.0\"\nr1098.b = \"1.0.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", index.dir().generic_string())},
            {"src/main.cpp", "import r1098.a;\nimport r1098.b;\nint main() { return a_value() == 41 && b_value() == 42 ? 0 : 1; }\n"}});
        // The archive, unpacked once for each entry.
        for (std::string_view entry : {"r1098.a", "r1098.b"}) {
            const auto copy = std::format(".mcpp/.xlings/data/xpkgs/{}/1.0.0/repo-1.0.0", entry);
            app.write(copy + "/common/mcpp.toml", member("common", ""));
            app.write(copy + "/common/src/common.cppm", "export module r1098.common;\nexport int common_value() { return 40; }\n");
            app.write(copy + "/a/mcpp.toml", member("a", "r1098.common = { path = \"../common\" }\n"));
            app.write(copy + "/a/src/a.cppm", "export module r1098.a;\nimport r1098.common;\nexport int a_value() { return common_value() + 1; }\n");
            app.write(copy + "/b/mcpp.toml", member("b", "r1098.common = { path = \"../common\" }\nr1098.a = { path = \"../a\" }\n"));
            app.write(copy + "/b/src/b.cppm", "export module r1098.b;\nimport r1098.a;\nexport int b_value() { return a_value() + 1; }\n");
        }
        auto r = app.mcpp({"run"}, {.where = s::home::inherited});
        expect(fatal(e2e::succeeded(r))) << "the application over two copies of one archive: " << s::text(r);
        expect(s::lacks(s::text(r), "is declared as")) << "a source override was reported: " << s::text(r);
        expect(eq(s::lines_with(s::text(r), "Compiling common v1.0.0").size(), std::size_t{1})) << "common was not compiled once: " << s::text(r);

        // The entry of the version is another archive: the path edge is another source.
        index.write("pkgs/a/r1098.a.lua", [&] {
            auto other = descriptor("a");
            for (auto at = other.find(sha); at != std::string::npos; at = other.find(sha, at)) other.replace(at, sha.size(), std::string(64, 'b'));
            return other;
        }());
        app.remove("target");
        auto o = app.mcpp({"build"}, {.where = s::home::inherited});
        expect(fatal(e2e::succeeded(o))) << "the build over two archives: " << s::text(o);
        expect(e2e::contains(s::text(o), "'r1098.a' is declared as a version dep")) << "a version whose entry is another archive was taken for the path's member: " << s::text(o);
    };
}};

}  // namespace
