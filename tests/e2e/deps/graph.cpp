// The dependency graph as a whole: a miss anywhere in it asks for a refresh, an upgrade restages,
// one name in two namespaces, merges and overrides (formerly tests/e2e/945, 948, 980, 1018, 1066,
// 1071).
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

bool failed(const e2e::outcome& r) { return r.started && r.status != 0; }

E2E graph{"graph", s::home_fixture, [] {
    "945 a miss anywhere in the graph asks for a refresh"_test[s::gcc][s::fresh_sandbox] = [] {
        // A request by version the local index cannot answer asks for a refresh wherever it is
        // in the graph, not only in the root's [dependencies]: declined offline, declined inside
        // the debounce window, and the refusal names the selector and the index.
        const auto index = s::case_home(s::home::inherited) / "indices/mcpplibs";
        fs::create_directories(index / "pkgs/w");
        s::project idx{index, {{".xlings-index-version", "abc1234\n"}, {".mcpp-index-updated", ""}}};
        fs::last_write_time(idx.at(".mcpp-index-updated"), fs::file_time_type::clock::now() - std::chrono::days{30});
        const auto tmp = s::case_dir();
        s::project{tmp / "mid", {{"mcpp.toml", "[package]\nname    = \"mid\"\nversion = \"0.1.0\"\n[targets.mid]\nkind = \"lib\"\n[dependencies]\nabsentpkg = \"1.0.0\"\n"},
                                 {"src/mid.cppm", "export module mid;\nexport int mid_value() { return 1; }\n"}}};
        s::project app{tmp / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n[dependencies]\nmid = { path = \"../mid\" }\n"},
                                     {"src/main.cpp", "int main() { return 0; }\n"}}};
        auto a = app.mcpp({"build"}, {.where = s::home::inherited, .env = {{"MCPP_VERBOSE", "1"}, {"MCPP_OFFLINE", "1"}}});
        expect(fatal(failed(a))) << "A: the build resolved a package no index carries";
        expect(s::has_line(s::text(a), R"(skip refresh for absentpkg@1\.0\.0: offline mode)")) << "A: the miss in a path dependency did not reach the refresh policy";
        // A constraint no version of the local copy meets is a miss like an absent package's.
        idx.write("pkgs/w/widget.lua", R"lua(package = { spec = "1", namespace = "mcpplibs", name = "widget", type = "package",
    xpm = { linux = { ["1.2.0"] = {} }, macosx = { ["1.2.0"] = {} }, windows = { ["1.2.0"] = {} } } }
)lua");
        s::project ranged{tmp / "ranged", {{"mcpp.toml", "[package]\nname    = \"ranged\"\nversion = \"0.1.0\"\n[targets.ranged]\nkind = \"lib\"\n[dependencies]\nwidget = \"^9\"\n"},
                                           {"src/ranged.cppm", "export module ranged;\n"}}};
        s::project over{tmp / "over", {{"mcpp.toml", "[package]\nname    = \"over\"\nversion = \"0.1.0\"\n[targets.over]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n[dependencies]\nranged = { path = \"../ranged\" }\n"},
                                       {"src/main.cpp", "int main() { return 0; }\n"}}};
        auto c = over.mcpp({"build"}, {.where = s::home::inherited, .env = {{"MCPP_VERBOSE", "1"}, {"MCPP_OFFLINE", "1"}}});
        expect(fatal(failed(c))) << "D: the build resolved a version no index carries";
        expect(s::has_line(s::text(c), R"(skip refresh for widget@\^9: offline mode)")) << "D: the constraint in a path dependency did not reach the refresh policy: " << s::text(c);
        idx.write(".mcpp-index-updated", "");
        auto b = app.mcpp({"build"}, {.where = s::home::inherited, .env = {{"MCPP_VERBOSE", "1"}}});
        expect(fatal(failed(b))) << "B: the build resolved a package no index carries";
        expect(s::has_line(s::text(b), R"(skip refresh for absentpkg@1\.0\.0: index was just refreshed)")) << "B: the debounce did not decide the miss in a path dependency";
        expect(s::no_line(s::text(b), "Refreshing +package index")) << "B: a sync inside the debounce window";
        expect(e2e::contains(s::text(b), "dependency 'absentpkg': no package found for exact selector")) << "C: the refusal does not name the selector";
        expect(e2e::contains(s::text(b), "index: local index abc1234")) << "C: the refusal does not name the index";
    };

    "948 an upgraded dependency is restaged at the same size"_test[s::gcc][s::fresh_sandbox] = [] {
        // A dependency upgraded to a version the build cache already holds is staged over the
        // previous version's files, whatever their size (here the BMI's size does not change).
        const auto tmp = s::case_dir();
        const s::options inherited{.where = s::home::inherited};
        s::project{tmp / "local-index", {{"pkgs/c/constant.lua", R"cpp(package = {
    spec = "1",
    name = "constant",
    description = "One constant",
    licenses = {"MIT"},
    type = "package",
    xpm = {
        linux = {
            ["1.0.0"] = {
                url = "https://example.invalid/constant-1.0.0.tar.gz",
                sha256 = "0000000000000000000000000000000000000000000000000000000000000000",
            },
            ["1.0.1"] = {
                url = "https://example.invalid/constant-1.0.1.tar.gz",
                sha256 = "0000000000000000000000000000000000000000000000000000000000000000",
            },
        },
    },
    mcpp = {
        language = "c++23",
        import_std = true,
        sources = { "src/**/*.cppm" },
        targets = { ["constant"] = { kind = "lib" } },
        deps = {},
    },
}
)cpp"}}};
        auto make_project = [&](std::string_view dir, std::string_view version) {
            s::project p{tmp / dir, {{"src/main.cpp", "import std;\nimport constant;\nint main() { std::println(\"{} {}\", value, stated()); return 0; }\n"}}};
            for (auto [v, n] : {std::pair{"1.0.0", 41}, std::pair{"1.0.1", 42}})
                p.write(std::format(".mcpp/.xlings/data/xpkgs/local-dev.constant/{}/src/constant.cppm", v),
                        std::format("export module constant;\nexport constexpr int value = {};\nexport int stated() {{ return value; }}\n", n));
            p.write("mcpp.toml", std::format("[package]\nname = \"{0}\"\nversion = \"0.1.0\"\n[indices]\nlocal-dev = {{ path = \"{1}\" }}\n[dependencies]\n\"local-dev.constant\" = \"{2}\"\n[targets.{0}]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", dir, (tmp / "local-index").generic_string(), version));
            return p;
        };
        auto prints = [](const s::project& p, std::string_view name) {
            auto bins = s::glob(p.at("target"), std::format("*/*/bin/{}", name));
            expect(fatal(!bins.empty())) << name << " built no program";
            auto out = s::run(bins.front()).out;
            while (!out.empty() && out.back() == '\n') out.pop_back();
            return out;
        };
        auto omega = make_project("omega", "1.0.1");
        expect(fatal(e2e::succeeded(omega.mcpp({"build"}, inherited)))) << "omega did not build";
        expect(fatal(eq(prints(omega, "omega"), std::string{"42 42"}))) << "omega's output";
        auto alpha = make_project("alpha", "1.0.0");
        expect(fatal(e2e::succeeded(alpha.mcpp({"build"}, inherited)))) << "alpha did not build";
        expect(fatal(eq(prints(alpha, "alpha"), std::string{"41 41"}))) << "alpha's output";
        std::optional<fs::path> bmi;
        for (const auto& f : s::find_files(alpha.at("target"), "constant\\.gcm"))
            if (!bmi && f.generic_string().find("gcm.cache") != std::string::npos) bmi = f;
        expect(fatal(bmi.has_value())) << "no BMI of the dependency in the build directory";
        const auto before = fs::file_size(*bmi);
        alpha.write("mcpp.toml", std::format("[package]\nname = \"alpha\"\nversion = \"0.1.0\"\n[indices]\nlocal-dev = {{ path = \"{}\" }}\n[dependencies]\n\"local-dev.constant\" = \"1.0.1\"\n[targets.alpha]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", (tmp / "local-index").generic_string()));
        auto up = alpha.mcpp({"build"}, inherited);
        expect(fatal(e2e::succeeded(up))) << "the upgraded build failed";
        expect(fatal(s::has_line(s::text(up), R"(Cached local-dev\.constant v1\.0\.1)"))) << "1.0.1 was not served from the cache, so nothing here is staged";
        expect(fatal(eq(fs::file_size(*bmi), before))) << "the BMI's size changed; the case is not the same-size one";
        expect(eq(prints(alpha, "alpha"), std::string{"42 42"})) << "alpha's output after the upgrade";
        std::optional<fs::path> cached;
        for (const auto& f : s::find_files(s::case_home(s::home::inherited) / "build-cache", "constant\\.gcm"))
            if (!cached && f.generic_string().find("constant@1.0.1") != std::string::npos) cached = f;
        expect(cached.has_value() && s::read_file(*bmi) == s::read_file(*cached)) << "the staged BMI is not 1.0.1's";
    };

    "980 an ambiguous dependency name is no packages"_test[s::elf][s::gcc] = [] {
        // Two dependencies whose manifests both say `rules`: the bare name is no package's — not
        // published, not warned about on every run, MCPP_DEP_AMBIGUOUS_RULES names both — and
        // each qualified name still reaches its own directory; dep_dir("rules") is refused.
        const auto tmp = s::case_dir();
        for (std::string_view ns : {"openmui", "gongfu"}) {
            s::project rules{tmp / std::format("{}-rules", ns), {}};
            rules.write("mcpp.toml", std::format("[package]\nnamespace = \"{}\"\nname      = \"rules\"\nversion   = \"0.1.0\"\n[modules]\nsources = [\"src/**/*.cpp\"]\n[targets.rules]\nkind = \"lib\"\n", ns));
            rules.write("src/r.cpp", std::format("int {}_rules_touch() {{ return 1; }}\n", ns));
        }
        s::project app{tmp / "app", {{"src/main.cpp", "import std;\nextern const char* seen();\nint main() { std::println(\"{}\", seen()); }\n"},
                                     {"build.mcpp", R"cpp(#include <cstdio>
#include <cstdlib>
#include <string>
import mcpp;
int main() {
    auto env = [](const char* n) { const char* v = std::getenv(n); return std::string(v ? v : "<unset>"); };
    std::string line = "bare=" + env("MCPP_DEP_RULES_DIR")
        + " ambiguous=" + env("MCPP_DEP_AMBIGUOUS_RULES")
        + " openmui=" + env("MCPP_DEP_OPENMUI_RULES_DIR")
        + " gongfu=" + env("MCPP_DEP_GONGFU_RULES_DIR");
    std::string out = "src/seen.cpp";
    std::FILE* f = std::fopen(out.c_str(), "w");
    std::fprintf(f, "const char* seen() { return R\"(%s)\"; }\n", line.c_str());
    std::fclose(f);
    mcpp::generated("src/seen.cpp");
    return 0;
}
)cpp"},
                                     {"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n[modules]\nsources = [\"src/**/*.cpp\"]\n[dependencies]\nopenmui.rules = { path = \"../openmui-rules\" }\ngongfu.rules  = { path = \"../gongfu-rules\" }\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}}};
        auto b = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(b))) << "build failed";
        expect(s::lacks(s::text(b), "collides on")) << "an ambiguous name still warns";
        const auto seen = s::last_line(app.mcpp({"run"}).out);
        expect(e2e::contains(seen, "bare=<unset>")) << "the bare name is bound: " << seen;
        expect(e2e::contains(seen, "ambiguous=gongfu.rules,openmui.rules") || e2e::contains(seen, "ambiguous=openmui.rules,gongfu.rules")) << "MCPP_DEP_AMBIGUOUS_RULES does not name both: " << seen;
        expect(s::has_line(seen, "openmui=.*openmui-rules")) << "openmui.rules lost its directory: " << seen;
        expect(s::has_line(seen, "gongfu=.*gongfu-rules")) << "gongfu.rules lost its directory: " << seen;
        app.write("build.mcpp", "import mcpp;\nint main() { return mcpp::dep_dir(\"rules\")[0] ? 0 : 1; }\n");
        app.remove("src/seen.cpp");
        auto ask = app.mcpp({"build"});
        expect(fatal(failed(ask))) << "dep_dir(\"rules\") answered";
        expect(e2e::contains(s::text(ask), "dep_dir(\"rules\") names more than one dependency")) << "the program did not say the name is ambiguous";
        expect(e2e::contains(s::text(ask), "openmui.rules") && e2e::contains(s::text(ask), "gongfu.rules")) << "the refusal does not name both packages";
    };

    "1018 a package and a namespaced package of one name both link"_test = [] {
        // `foo` and `ns.foo` are two packages, each reached by the edge that names it (mcpp#896).
        s::project ws{{{"mcpp.toml", "[workspace]\nmembers = [\"foo\", \"nsfoo\", \"app\"]\n"},
                       {"foo/mcpp.toml", "[package]\nname = \"foo\"\nversion = \"0.1.0\"\n[targets.foo]\nkind = \"lib\"\n[build]\nsources = [\"src/*.cppm\", \"src/*.cpp\"]\n"},
                       {"nsfoo/mcpp.toml", "[package]\nnamespace = \"ns\"\nname = \"foo\"\nversion = \"0.1.0\"\n[targets.ns-foo]\nkind = \"lib\"\n[build]\nsources = [\"src/*.cppm\", \"src/*.cpp\"]\n"},
                       {"app/mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n[dependencies]\nfoo = { path = \"../foo\" }\nns.foo = { path = \"../nsfoo\" }\n"},
                       {"foo/src/foo.cppm", "export module foo;\nexport namespace foo { int one(); }\n"},
                       {"foo/src/foo.cpp", "module foo;\nnamespace foo { int one() { return 1; } }\n"},
                       {"nsfoo/src/foo.cppm", "export module ns.foo;\nexport namespace ns::foo { int two(); }\n"},
                       {"nsfoo/src/foo.cpp", "module ns.foo;\nnamespace ns::foo { int two() { return 2; } }\n"},
                       {"app/src/main.cpp", "import std;\nimport foo;\nimport ns.foo;\nint main() { std::println(\"sum {}\", foo::one() + ns::foo::two()); }\n"}}};
        auto r = ws.mcpp({"run", "-p", "app"});
        expect(fatal(e2e::succeeded(r))) << "the member reaching foo and ns.foo did not link and run";
        expect(e2e::contains(s::text(r), "sum 3")) << "the program's output";
    };

    "1066 a merged version withdraws its requests"_test = [] {
        // The app asks for mcpplibs.os ^0.4.1 (the newest, over a newer openkal; any 0.4.x above
        // 0.4.1, 0.4.10 included); a path library pins 0.4.1 (over openkal 0.24). The merge takes os
        // down to 0.4.1, and the requests the newer version made leave the graph with it.
        const auto tmp = s::case_dir();
        s::project{tmp / "anchor", {{"mcpp.toml", "[package]\nname    = \"anchor\"\nversion = \"0.1.0\"\n[targets.anchor]\nkind = \"lib\"\n[dependencies]\nmcpplibs.os = \"0.4.1\"\n"},
                                    {"src/anchor.cppm", "export module anchor;\nexport int anchor_answer() { return 1; }\n"}}};
        s::project app{tmp / "app", {{"src/main.cpp", "import anchor;\nint main() { return anchor_answer() == 1 ? 0 : 1; }\n"}}};
        app.write("mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n[dependencies]\nmcpplibs.os = \"^0.4.1\"\nanchor = {{ path = \"{}/anchor\" }}\n", tmp.generic_string()));
        auto plan = app.mcpp({"build", "--configure-only"});
        expect(fatal(e2e::succeeded(plan))) << "the merged graph was refused";
        expect(s::lacks(s::text(plan), "irreconcilable")) << "a request of a replaced version was kept";
        expect(s::has_line(s::text(plan), R"(Merged mcpplibs\.os 0\.4\.(?:[2-9]|[1-9][0-9]+) ⨯ 0\.4\.1 → v0\.4\.1)")) << "os was not merged down to the pinned version";
        // `grep -A2 '^[package."<name>"]' mcpp.lock`: the header and the two lines after it.
        const auto lock = app.read("mcpp.lock");
        auto entry = [&](std::string_view name) {
            std::string out;
            std::istringstream in{lock};
            int left = 0;
            for (std::string line; std::getline(in, line);) {
                if (line == std::format("[package.\"{}\"]", name)) left = 3;
                if (left > 0) { out += line + "\n"; --left; }
            }
            return out;
        };
        expect(e2e::contains(entry("openkal"), "version = \"0.24.0\"")) << "openkal is not the 0.24 the pinned os asks for";
        for (auto [name, series] : {std::pair{"openkal-linux", "0.26"}, std::pair{"openkal-macos", "0.23"}, std::pair{"openkal-windows", "0.21"}})
            expect(s::lacks(entry(name), std::format("version = \"{}.", series))) << name << " " << series << " of the replaced version is in the graph";
    };

    "1071 the root overrides a dependency for the whole graph"_test = [] {
        // Two requests no merge reconciles are refused naming the override line; the root's
        // `override = true` chooses one version for the whole graph, names the replaced request
        // once, is locked and checked by --locked; a library's override is ignored, reported.
        const auto tmp = s::case_dir();
        s::project anchor{tmp / "anchor", {{"mcpp.toml", "[package]\nname    = \"anchor\"\nversion = \"0.1.0\"\n[targets.anchor]\nkind = \"lib\"\n[dependencies]\nmcpplibs.os = \"0.4.1\"\n"},
                                           {"src/anchor.cppm", "export module anchor;\nexport int anchor_answer() { return 1; }\n"}}};
        s::project app{tmp / "app", {{"src/main.cpp", "import anchor;\nint main() { return anchor_answer() == 1 ? 0 : 1; }\n"}}};
        auto write_app = [&](std::string_view os) {
            app.write("mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n[dependencies]\nmcpplibs.os = {}\nanchor = {{ path = \"{}/anchor\" }}\n", os, tmp.generic_string()));
        };
        // The locked version of mcpplibs.os, and " override" when the entry says so (python3 read
        // it for the script): the entry is the text up to the next `[`.
        auto locked_os = [&] {
            const auto lock = app.read("mcpp.lock");
            const auto at = lock.find("[package.\"mcpplibs.os\"]");
            if (at == std::string::npos) return std::string{};
            const auto start = at + std::string_view{"[package.\"mcpplibs.os\"]"}.size();
            const auto body = lock.substr(start, lock.find('[', start) - start);
            std::smatch v;
            std::string out = std::regex_search(body, v, std::regex{R"re(version\s*=\s*"([^"]+)")re"}) ? v[1].str() : "";
            if (s::has_line(body, R"(^override\s*=\s*true)")) out += " override";
            return out;
        };
        write_app("\"^0.4.4\"");
        auto a = app.mcpp({"build", "--configure-only"});
        expect(fatal(failed(a))) << "A: two requests no merge reconciles were accepted";
        expect(e2e::contains(s::text(a), "irreconcilable versions")) << "A: the refusal does not name the conflict";
        expect(s::has_line(s::text(a), R"(mcpplibs\.os = \{ version = "[0-9.]*", override = true \})")) << "A: the refusal does not name the override";
        write_app("{ version = \"0.4.4\", override = true }");
        auto b = app.mcpp({"build", "--configure-only"});
        expect(fatal(e2e::succeeded(b))) << "B: the override was refused";
        expect(s::has_line(s::text(b), R"(Overrode +mcpplibs\.os 0\.4\.1 \(requested by [^)]*anchor[^)]*\) -> 0\.4\.4 \(\[dependencies\] of app\))")) << "B: the replaced request is not named";
        expect(eq(s::count_lines(s::text(b), "Overrode"), std::size_t{1})) << "B: the replaced request is named more than once";
        expect(eq(locked_os(), std::string{"0.4.4 override"})) << "B: mcpp.lock does not record the override";
        write_app("{ version = \"0.4.4\", override = true }");
        expect(fatal(e2e::succeeded(app.mcpp({"build", "--configure-only"})))) << "C: the override was refused";
        {
            std::istringstream in{app.read("mcpp.lock")};
            std::string out;
            for (std::string line; std::getline(in, line);) out += (line == "override = true" ? "" : line) + "\n";
            app.write("mcpp.lock", out);
        }
        auto c3 = app.mcpp({"build", "--configure-only", "--locked"});
        expect(failed(c3)) << "C: --locked accepted a lock without the override";
        expect(e2e::contains(s::text(c3), "mcpplibs.os 0.4.4 -> 0.4.4 (override)")) << "C: the drift does not name the override";
        anchor.write("mcpp.toml", "[package]\nname    = \"anchor\"\nversion = \"0.1.0\"\n[targets.anchor]\nkind = \"lib\"\n[dependencies]\nmcpplibs.os = { version = \"0.4.1\", override = true }\n");
        auto d = app.mcpp({"build", "--configure-only"});
        expect(fatal(e2e::succeeded(d))) << "D: the build failed";
        expect(e2e::contains(s::text(d), "`override` on 'mcpplibs.os' is ignored")) << "D: a library's override is not reported";
    };

    "1088 two build programs take their own versions of one package"_test[s::gcc] = [] {
        // A build dependency is a library of a build program, and two programs are two links
        // (design 2026-11-19 §21, mcpp#972). A: the project's program and its dependency's program
        // take the two versions they request, in two build programs' graphs, and both run; the lock
        // records the second version as an entry of its own that names its program. B: a second
        // build compiles neither program again. C: two requests of one program that no merge
        // reconciles are refused naming the program, both requesters and the override line; the
        // rename was not tried (N29). D: a development dependency's program does not move the
        // project's to another graph.
        const auto tmp = s::case_dir();
        s::project tooling{tmp / "tooling", {{"mcpp.toml", "[package]\nname    = \"tooling\"\nversion = \"0.1.0\"\n[targets.tooling]\nkind = \"lib\"\n[build-dependencies]\nmcpplibs.os = \"0.4.1\"\n"},
                                             {"build.mcpp", "import mcpp;\nint main() { return 0; }\n"},
                                             {"src/tooling.cppm", "export module tooling;\nexport int tooling_answer() { return 1; }\n"}}};
        const auto app_manifest = [&](std::string_view extra) {
            return std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n[build-dependencies]\nmcpplibs.os = \"^0.4.4\"\n{}[dependencies]\ntooling = {{ path = \"{}/tooling\" }}\n", extra, tmp.generic_string());
        };
        s::project app{tmp / "app", {{"mcpp.toml", app_manifest("")},
                                     {"build.mcpp", "import mcpp;\nint main() { return 0; }\n"},
                                     {"src/main.cpp", "import tooling;\nint main() { return tooling_answer() == 1 ? 0 : 1; }\n"}}};
        auto r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "A: two programs that request two versions were refused\n" << s::text(r);
        for (std::string_view p : {"app", "tooling"})
            expect(fatal(s::has_line(s::text(r), std::format(R"(^ *build\.mcpp ([a-z]+\.)?{} .* ran )", p)))) << "A: the program of " << p << " did not run\n" << s::text(r);
        // A build dependency that has a build program of its own (mcpplibs.openkal from 0.27.1)
        // builds in a depth-suffixed sibling directory (`<group>.<depth>`, host_graph.cpp); this
        // case counts the project's own top-level build-program graphs.
        auto top_level_graphs = [](const fs::path& hostDir) {
            auto all = s::glob(hostDir, "*/programs.json");
            std::erase_if(all, [](const fs::path& p) {
                return p.parent_path().filename().generic_string().contains('.');
            });
            return all;
        };
        const auto graphs = top_level_graphs(app.at("target/.build-mcpp/host"));
        expect(fatal(graphs.size() == 2u)) << "A: " << graphs.size() << " build programs' graphs for two programs that disagree (want 2)\n" << s::text(r);
        std::set<std::string> pinned;
        for (const auto& g : graphs) {
            std::smatch v;
            const auto marker = s::read_file(g.parent_path() / ".mcpp-build-programs");
            if (std::regex_search(marker, v, std::regex{R"(pin=mcpplibs\.os=([0-9.]+))"})) pinned.insert(v[1].str());
        }
        // `^0.4.4` is the newest 0.4 release the index serves: the test names the one it pins.
        expect(fatal(pinned.size() == 2u && pinned.contains("0.4.1"))) << "A: the graphs do not take one version each\n" << s::text(r);
        const auto lock = app.read("mcpp.lock");
        expect(fatal(s::has_line(lock, R"re(^\[package\."(mcpplibs\.)?os"\])re"))) << "A: the lock has no entry for the first version\n" << lock;
        expect(fatal(s::has_line(lock, R"re(^\[package\."(mcpplibs\.)?os\+b[0-9a-f]{12}"\])re"))) << "A: the lock has no entry for the second version\n" << lock;
        expect(fatal(s::has_line(lock, R"re(^programs = \["build:[^"]*tooling@[^"]*"\])re"))) << "A: the second version's entry does not name its program\n" << lock;

        r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "B: the second build failed\n" << s::text(r);
        expect(fatal(s::no_line(s::text(r), R"(^ *build\.mcpp .* (compiling|compiled))"))) << "B: a program was compiled again\n" << s::text(r);

        s::project{tmp / "helper", {{"mcpp.toml", "[package]\nname    = \"helper\"\nversion = \"0.1.0\"\n[targets.helper]\nkind = \"lib\"\n[dependencies]\nmcpplibs.os = \"0.4.1\"\n"},
                                    {"src/helper.cppm", "export module helper;\nexport int helper_answer() { return 1; }\n"}}};
        app.write("mcpp.toml", app_manifest(std::format("helper = {{ path = \"{}/helper\" }}\n", tmp.generic_string())));
        r = app.mcpp({"build", "--configure-only"});
        expect(fatal(failed(r))) << "C: two requests of one program that no merge reconciles were accepted\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "build dependency 'mcpplibs.os' has irreconcilable versions in the build program of app@0.1.0"))) << "C: the refusal does not name the program\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "helper") && e2e::contains(s::text(r), "app"))) << "C: the refusal does not name both requesters\n" << s::text(r);
        expect(fatal(s::lacks(s::text(r), "mangl"))) << "C: the rename was tried\n" << s::text(r);
        expect(s::has_line(s::text(r), R"(mcpplibs\.os = \{ version = "[0-9.]*", override = true \})")) << "C: the refusal does not name the override\n" << s::text(r);

        // D: a development dependency's program that disagrees with the project's is a graph
        // of its own under `mcpp test`, and the project's program stays in the graph `mcpp build`
        // put it in: it is not compiled again (§21 A2).
        s::project{tmp / "devtool", {{"mcpp.toml", "[package]\nname    = \"devtool\"\nversion = \"0.1.0\"\n[targets.devtool]\nkind = \"lib\"\n[build-dependencies]\nmcpplibs.os = \"0.4.1\"\n"},
                                     {"build.mcpp", "import mcpp;\nint main() { return 0; }\n"},
                                     {"src/devtool.cppm", "export module devtool;\nexport int devtool_answer() { return 1; }\n"}}};
        s::project solo{tmp / "solo", {{"mcpp.toml", std::format("[package]\nname    = \"solo\"\nversion = \"0.1.0\"\n[build-dependencies]\nmcpplibs.os = \"^0.4.4\"\n[dev-dependencies]\ndevtool = {{ path = \"{}/devtool\" }}\n", tmp.generic_string())},
                                       {"build.mcpp", "import mcpp;\nint main() { return 0; }\n"},
                                       {"src/main.cpp", "int main() { return 0; }\n"},
                                       {"tests/test_answer.cpp", "import devtool;\nint main() { return devtool_answer() == 1 ? 0 : 1; }\n"}}};
        r = solo.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "D: build\n" << s::text(r);
        const auto built = top_level_graphs(solo.at("target/.build-mcpp/host"));
        expect(fatal(built.size() == 1u)) << "D: " << built.size() << " build programs' graphs for one program\n" << s::text(r);
        r = solo.mcpp({"test"});
        expect(fatal(e2e::succeeded(r))) << "D: test\n" << s::text(r);
        expect(fatal(top_level_graphs(solo.at("target/.build-mcpp/host")).size() == 2u)) << "D: the development dependency's program does not have a graph of its own\n" << s::text(r);
        expect(fatal(s::read_file(built.front()).contains("solo"))) << "D: the project's program left the graph `mcpp build` put it in\n" << s::read_file(built.front());
        expect(fatal(s::no_line(s::text(r), R"(^ *build\.mcpp solo .* (compiling|compiled))"))) << "D: the project's program was compiled again under `mcpp test`\n" << s::text(r);
    };

    "972 a version a merge replaces takes its build program with it"_test[s::unix_shell][s::gcc][s::fresh_sandbox] = [] {
        // Design 2026-11-19 §21 A1. acme.gen 1.1.0 and 1.0.0 have build programs that ask for
        // different releases of acme.fam (=1.2.0 and =1.0.0). The project asks for gen ^1.0.0
        // (1.1.0), and a library of it for gen =1.0.0: the merge puts 1.0.0 in gen's slot, and
        // the build program resolved is 1.0.0's, which takes fam 1.0.0. The program of the
        // version that left resolves nothing: fam 1.2.0 is in no resolution and not in the lock.
        const auto tmp = s::case_dir();
        const s::options inherited{.where = s::home::inherited};
        s::project proj(tmp / "proj", {{"local-index/pkgs/a/acme.gen.lua", R"(package = {
    spec = "1", namespace = "acme", name = "acme.gen",
    description = "merged-version fixture", licenses = {"MIT"}, type = "package",
    mcpp = "mcpp.toml",
    xpm = {
        linux  = { ["1.1.0"] = { url = "u", sha256 = "0" }, ["1.0.0"] = { url = "u", sha256 = "0" } },
        macosx = { ["1.1.0"] = { url = "u", sha256 = "0" }, ["1.0.0"] = { url = "u", sha256 = "0" } },
    },
}
)"},
                                       {"local-index/pkgs/a/acme.fam.lua", R"(package = {
    spec = "1", namespace = "acme", name = "acme.fam",
    description = "merged-version fixture", licenses = {"MIT"}, type = "package",
    xpm = {
        linux  = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.0.0"] = { url = "u", sha256 = "0" } },
        macosx = { ["1.2.0"] = { url = "u", sha256 = "0" }, ["1.0.0"] = { url = "u", sha256 = "0" } },
    },
    mcpp = { language = "c++23", import_std = false, sources = { "src/fam.cppm" },
             targets = { ["fam"] = { kind = "lib" } }, deps = {} },
}
)"},
                                       {"src/main.cpp", "import gen;\nint main() { return gen_value() == 100 ? 0 : 1; }\n"},
                                       {"mcpp.toml", "[package]\nname    = \"proj\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { path = \"local-index\" }\n\n[dependencies.acme]\ngen = \"^1.0.0\"\n\n[dependencies]\nmid = { path = \"../mid\" }\n\n[targets.proj]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"}});
        for (auto [version, fam, value] : {std::tuple{"1.0.0", "1.0.0", 100}, std::tuple{"1.1.0", "1.2.0", 110}}) {
            proj.write(std::format(".mcpp/.xlings/data/xpkgs/acme.gen/{}/mcpp.toml", version),
                       std::format("[package]\nnamespace = \"acme\"\nname      = \"gen\"\nversion   = \"{}\"\n\n[build]\nsources = [\"src/gen.cppm\"]\n\n[targets.gen]\nkind = \"lib\"\n\n[build-dependencies.acme]\nfam = \"={}\"\n", version, fam));
            proj.write(std::format(".mcpp/.xlings/data/xpkgs/acme.gen/{}/src/gen.cppm", version),
                       std::format("export module gen;\nexport int gen_value() {{ return {}; }}\n", value));
        }
        for (std::string_view version : {"1.0.0", "1.2.0"})
            proj.write(std::format(".mcpp/.xlings/data/xpkgs/acme.fam/{}/src/fam.cppm", version),
                       "export module fam;\nexport int fam_value() { return 0; }\n");
        s::project(tmp / "mid", {{"mcpp.toml", "[package]\nname = \"mid\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { path = \"../proj/local-index\" }\n\n[dependencies.acme]\ngen = \"=1.0.0\"\n\n[build]\nsources = [\"src/mid.cppm\"]\n\n[targets.mid]\nkind = \"lib\"\n"},
                                 {"src/mid.cppm", "export module mid;\nexport int mid_value() { return 1; }\n"}});
        auto r = proj.mcpp({"build", "--configure-only"}, inherited);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(Merged +acme\.gen 1\.1\.0 ⨯ 1\.0\.0 → v1\.0\.0)"))) << "the fixture's merge did not happen: " << s::text(r);
        const auto lock = proj.read("mcpp.lock");
        expect(fatal(s::has_line(lock, R"re(^\[package\."(acme\.)?fam"\])re") && e2e::contains(lock, "version = \"1.0.0\""))) << "the build program of the version kept was not resolved: " << lock;
        expect(fatal(!e2e::contains(lock, "version = \"1.2.0\""))) << "the build program of the version that left was resolved: " << lock;
    };

    // Packages of an index whose entries are here already, and libraries beside the project. A package or a library
    // is a module that imports the modules it asks for.
    struct part { std::string_view name, version, asks; };
    const auto workspace = [](const std::filesystem::path& tmp, std::initializer_list<part> packages, std::initializer_list<part> libraries, std::string_view asks) {
        std::map<std::string, std::string> files;
        const auto imports = [](std::string_view table) {
            std::string out;
            for (const auto line : std::views::split(table, '\n'))
                if (const std::string_view row(line); row.contains(" = ")) {
                    auto name = row.substr(0, row.find(" = "));
                    out += std::format("import {};\n", name.starts_with("acme.") ? name.substr(5) : name);
                }
            return out;
        };
        const auto module = [&](const part& p, std::string_view at, std::string_view manifest) {
            files[std::format("{}/mcpp.toml", at)] = std::format("[package]\n{}name = \"{}\"\nversion = \"{}\"\n\n[targets.{}]\nkind = \"lib\"\n\n{}[dependencies]\n{}", manifest.empty() ? "namespace = \"acme\"\n" : "", p.name, p.version, p.name, manifest, p.asks);
            files[std::format("{}/src/{}.cppm", at, p.name)] = std::format("export module {};\n{}export constexpr const char* {}_version = \"{}\";\n", p.name, imports(p.asks), p.name, p.version);
        };
        std::map<std::string_view, std::string> versions;
        for (const auto& p : packages) {
            versions[p.name] += std::format("[\"{}\"] = {{ url = \"u\", sha256 = \"0\" }}, ", p.version);
            module(p, std::format("proj/.mcpp/.xlings/data/xpkgs/acme.{}/{}", p.name, p.version), "");
        }
        for (const auto& [name, list] : versions)
            files[std::format("proj/local-index/pkgs/a/acme.{}.lua", name)] = std::format(
                "package = {{\n    spec = \"1\", namespace = \"acme\", name = \"acme.{}\", type = \"package\",\n    description = \"merge fixture\", licenses = {{\"MIT\"}},\n"
                "    mcpp = \"mcpp.toml\",\n    xpm = {{ linux = {{ {} }}, macosx = {{ {} }} }},\n}}\n", name, list, list);
        for (const auto& p : libraries) module(p, p.name, "[indices]\nacme = { path = \"../proj/local-index\" }\n\n");
        files["proj/src/main.cpp"] = imports(asks) + "int main() { return 0; }\n";
        files["proj/mcpp.toml"] = std::format("[package]\nname = \"proj\"\nversion = \"0.1.0\"\n\n[indices]\nacme = {{ path = \"local-index\" }}\n\n[dependencies]\n{}", asks);
        s::project all{tmp, {}};
        for (const auto& [at, text] : files) all.write(at, text);
    };
    const s::options inherited{.where = s::home::inherited};

    "a version a merge returns to is built with its dependencies"_test[s::unix_shell][s::gcc][s::fresh_sandbox] = [=] {
        // leaf is 1.1.0 for `aa`, 1.0.0 once low 1.1.0 asks for exactly that, and 1.1.0 again when `mid` puts low 1.0.0
        // in the place of low 1.1.0. What leaf 1.1.0 asks for had been withdrawn with it the first time, and stayed so:
        // it was compiled without the module it imports.
        const auto tmp = s::case_dir();
        workspace(tmp, {{"ground", "1.0.0", ""}, {"leaf", "1.0.0", ""}, {"leaf", "1.1.0", "acme.ground = \"1.0.0\"\n"},
                        {"low", "1.0.0", "acme.leaf = \"^1.0.0\"\n"}, {"low", "1.1.0", "acme.leaf = \"=1.0.0\"\n"}},
                  {{"aa", "0.1.0", "acme.leaf = \"^1.0.0\"\n"}, {"mid", "0.1.0", "acme.low = \"=1.0.0\"\n"}},
                  "aa = { path = \"../aa\" }\nacme.low = \"^1.0.0\"\nmid = { path = \"../mid\" }\n");
        const auto r = s::mcpp({"build"}, tmp / "proj", inherited);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), R"(Merged +acme\.leaf 1\.1\.0 ⨯ 1\.0\.0 → v1\.0\.0)")) << s::text(r);
        expect(s::has_line(s::text(r), R"(Merged +acme\.leaf 1\.0\.0 ⨯ 1\.1\.0 → v1\.1\.0)")) << s::text(r);
    };

    "an exact version stays exact among several requests"_test[s::unix_shell][s::gcc][s::fresh_sandbox] = [=] {
        // Joined with another request it was read as a caret, and a third request then moved the project off it.
        const auto tmp = s::case_dir();
        const std::initializer_list<part> low{{"low", "1.0.0", ""}, {"low", "1.1.0", ""}};
        workspace(tmp / "one", low, {{"aa", "0.1.0", "acme.low = \"^1.0.0\"\n"}, {"mid", "0.1.0", "acme.low = \">=1.0.0\"\n"}},
                  "aa = { path = \"../aa\" }\nacme.low = \"1.0.0\"\nmid = { path = \"../mid\" }\n");
        auto r = s::mcpp({"build", "--configure-only"}, tmp / "one/proj", inherited);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::read_file(tmp / "one/proj/mcpp.lock"), R"re(^version = "1\.0\.0")re")) << s::read_file(tmp / "one/proj/mcpp.lock");
        // Two exact versions that differ: a graph that was built is built, and says who asked for what.
        workspace(tmp / "two", low, {{"aa", "0.1.0", "acme.low = \"^1.0.0\"\n"}, {"mid", "0.1.0", "acme.low = \"1.1.0\"\n"}},
                  "aa = { path = \"../aa\" }\nacme.low = \"1.0.0\"\nmid = { path = \"../mid\" }\n");
        e2e::expect_diagnostic("acme.low is asked for at versions that exclude each other");
        r = s::mcpp({"build", "--configure-only"}, tmp / "two/proj", inherited);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), R"(^warning: acme\.low is asked for at versions that exclude each other; 1\.1\.0 is used:)")) << s::text(r);
        expect(s::has_line(s::text(r), R"('1\.0\.0' by )")) << s::text(r);
        expect(s::has_line(s::text(r), R"('1\.1\.0' by )")) << s::text(r);
    };
}};

}  // namespace
