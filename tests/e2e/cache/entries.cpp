// The global build cache: an entry shared across projects and keyed by what it was compiled
// against, the cache modes and the maintenance commands, an entry's layout, a hit's std BMI, and
// the age of a std module, and the store's roots a build holds (formerly tests/e2e/172, 174, 184,
// 212, 959, 1029; 1154, 1158).
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

// A descriptor of a local index whose payload the project seeds under `.mcpp/.xlings/data/xpkgs`.
std::string descriptor(std::string_view name, std::string_view description, std::string_view sources, bool import_std) {
    return std::format(R"(package = {{
    spec = "1",
    name = "{0}",
    description = "{1}",
    licenses = {{"MIT"}},
    type = "package",
    xpm = {{
        linux = {{
            ["1.0.0"] = {{
                url = "https://example.invalid/{0}-1.0.0.tar.gz",
                sha256 = "0000000000000000000000000000000000000000000000000000000000000000",
            }},
        }},
    }},
    mcpp = {{
        language = "c++23",
{3}        sources = {{ "{2}" }},
        targets = {{ ["{0}"] = {{ kind = "lib" }} }},
        deps = {{}},
    }},
}}
)",
                       name, description, sources, import_std ? "        import_std = true,\n" : "");
}

// A consumer of the local index at `index` (a path as a manifest spells it: forward slashes).
std::string consumer(std::string_view name, std::string_view version, const fs::path& index, std::string_view deps) {
    return std::format("[package]\nname = \"{0}\"\nversion = \"{1}\"\n[indices]\nlocal-dev = {{ path = \"{2}\" }}\n[dependencies]\n{3}\n[targets.{0}]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n",
                       name, version, index.generic_string(), deps);
}

// The first build.ninja under the project's target, outside the build programs' tree.
std::string graph(const fs::path& project) {
    for (const auto& f : s::find_files(project / "target", R"(build\.ninja)"))
        if (!f.generic_string().contains("/.build-mcpp/")) return s::read_file(f);
    return {};
}
fs::path graph_dir(const fs::path& project) {
    for (const auto& f : s::find_files(project / "target", R"(build\.ninja)"))
        if (!f.generic_string().contains("/.build-mcpp/")) return f.parent_path();
    return {};
}

// What the program `target/*/*/bin/<name>` prints.
std::string output_of(const s::project& p, std::string_view name) {
    const auto bins = s::glob(p.at("target"), std::format("*/*/bin/{}", name));
    expect(fatal(!bins.empty())) << "no program " << name << " under target";
    const auto r = s::run(bins.front());
    expect(fatal(e2e::succeeded(r))) << s::text(r);
    return r.out;
}

std::size_t files_named(const fs::path& root, std::string_view name) {
    return s::find_files(root, name).size();
}

// The files below `root` and `root` itself, written `ago` before now.
void age(const fs::path& root, std::chrono::hours ago) {
    const auto t = fs::file_time_type::clock::now() - ago;
    for (const auto& e : fs::recursive_directory_iterator(root)) fs::last_write_time(e.path(), t);
    fs::last_write_time(root, t);
}

}  // namespace

E2E entries{"entries", s::home_fixture, [] {
    "927 a fresh checkout's units are placed from the unit cache, and a changed header compiles its includers"_test[s::gcc] = [] {
        // Design 2026-11-20 §5.3. A unit whose command and read files hold the contents an earlier
        // compile's did is placed by the compiler executor, and no compiler runs: after `target/`
        // is removed (a fresh checkout), every object edge of the build record is `served` (A). A
        // header changed in content compiles the units that read it, and only those (B).
        s::project p{{"mcpp.toml", "[package]\nname = \"uc\"\nversion = \"0.1.0\"\n\n[targets.uc]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
                     {"src/main.cpp", "#include \"value.h\"\nimport uc.a;\nint main() { return a() + VALUE == 3 ? 0 : 1; }\n"},
                     {"src/value.h", "#define VALUE 2\n"},
                     {"src/a.cppm", "export module uc.a;\nexport int a() { return 1; }\n"}};
        const auto record = [&](std::string_view name) { return s::case_dir() / std::format("{}.ndjson", name); };
        auto objects = [&](std::string_view name) {
            std::map<std::string, bool> served;   // object -> placed
            for (const auto& l : s::json_lines(s::read_file(record(name))))
                if (const auto out = l.value("output", ""); out.ends_with(".o")) served[out] = l.value("served", false);
            return served;
        };
        auto build = [&](std::string_view name) {
            auto r = p.mcpp({"build"}, {.env = {{"MCPP_BUILD_RECORD", record(name).string()}}});
            expect(fatal(e2e::succeeded(r))) << name << ": " << s::text(r);
        };
        build("first");
        p.remove("target");
        build("fresh");
        const auto fresh = objects("fresh");
        expect(fatal(fresh.size() >= 2u)) << "A: the record names no object edges\n" << s::read_file(record("fresh"));
        for (const auto& [object, placed] : fresh) expect(placed) << "A: " << object << " was compiled again";
        expect(e2e::succeeded(p.mcpp({"run"}))) << "A: the program linked from placed objects";
        p.write("src/value.h", "#define VALUE 5\n");
        p.remove("target");
        build("changed");
        for (const auto& [object, placed] : objects("changed"))
            expect(placed == !object.contains("main")) << "B: " << object << (placed ? " was placed" : " was compiled");
    };

    "a home whose store is reached through a link keeps units too"_test[s::gcc] = [] {
        // mcpp#1174: the compiler's path had the link followed and the store's roots had not, so
        // the unit cache took no compile and nothing said so.
        const s::project p{{"mcpp.toml", "[package]\nname = \"linked\"\nversion = \"0.1.0\"\n\n[targets.linked]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
                           {"src/main.cpp", "int main() { return 0; }\n"}};
        expect(fatal(fs::is_symlink(s::case_home(s::home::linked) / "registry"))) << "the case's store is not reached through a link";
        const auto record = s::case_dir() / "record.ndjson";
        for (const bool again : {false, true}) {
            fs::remove(record);
            p.remove("target");
            const auto r = p.mcpp({"build"}, {.where = s::home::linked, .env = {{"MCPP_BUILD_RECORD", record.string()}}});
            expect(fatal(e2e::succeeded(r))) << s::text(r);
            if (!again) continue;
            bool seen = false;
            for (const auto& l : s::json_lines(s::read_file(record)))
                if (const auto out = l.value("output", ""); out.ends_with("main.o")) {
                    seen = true;
                    expect(l.value("served", false)) << out << " was compiled again";
                }
            expect(seen) << "the record names no object of main.cpp\n" << s::read_file(record);
        }
    };

    "172 build cache cross project"_test[s::gcc][s::fresh_sandbox] = [] {
        // The global build cache saves work across projects: a dependency's key carries no
        // consumer identity, and the second project has zero compile edges for it (read from
        // build.ninja, not from a status line), while a new dependency version is compiled again.
        const s::options home{.where = s::home::inherited};
        const auto tmp = s::case_dir();
        const auto index = tmp / "local-index";
        s::project(index, {{"pkgs/s/shared-lib.lua", descriptor("shared-lib", "Shared across projects", "src/**/*.cppm", true)}});
        const auto make = [&](std::string_view name, std::string_view version) {
            return s::project(tmp / name, {{".mcpp/.xlings/data/xpkgs/local-dev.shared-lib/1.0.0/src/lib.cppm", "export module shared.lib;\nexport int shared_value() { return 41; }\n"},
                                           {"src/main.cpp", "import std;\nimport shared.lib;\nint main() { std::println(\"{}\", shared_value() + 1); return 0; }\n"},
                                           {"mcpp.toml", consumer(name, version, index, "\"local-dev.shared-lib\" = \"1.0.0\"")}});
        };
        constexpr std::string_view compile_edges = R"(: (cxx_module|cxx_object|cxx_scan) .*shared-lib)";
        auto one = make("projone", "0.1.0");
        auto r = one.mcpp({"build"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        auto n = graph(one.dir());
        expect(fatal(!n.empty())) << "projone has no build.ninja";
        expect(fatal(s::count_matching(n, compile_edges) > 0u)) << "cold build had no compile edges for the dependency";
        const auto list = s::text(one.mcpp({"cache", "list"}, home));
        expect(fatal(e2e::contains(list, "shared-lib"))) << "cold build did not populate a cache entry\n" << list << s::text(r);

        auto two = make("projtwo", "9.9.9");
        r = two.mcpp({"build", "-v"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        n = graph(two.dir());
        expect(fatal(!n.empty())) << "projtwo has no build.ninja";
        expect(fatal(s::count_matching(n, compile_edges) == 0u)) << "second project recompiled the dependency: the cache key still carries the consumer's identity";
        expect(fatal(s::count_matching(n, R"(^build .* : stage_file .*shared-lib)") > 0u)) << "dependency has neither compile nor stage edges";
        expect(fatal(s::has_line(s::text(r), R"(Cached local-dev\.shared-lib v1\.0\.0 \((index [^,)]+, )?[0-9]+ units?\))"))) << "no 'cached N units' line for the reused dependency\n" << s::text(r);
        expect(fatal(s::has_line(output_of(two, "projtwo"), "^42$"))) << "staged artifacts produced wrong output";

        // The consumer's own version does not invalidate the dependency.
        auto toml = one.read("mcpp.toml");
        toml.replace(toml.find("version = \"0.1.0\""), 17, "version = \"0.2.0\"");
        one.write("mcpp.toml", toml);
        one.remove("target");
        r = one.mcpp({"build"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(s::count_matching(graph(one.dir()), compile_edges) == 0u)) << "bumping the consumer's own version invalidated the dependency";

        // A new dependency version is a different entry, compiled again.
        const auto lua = index / "pkgs/s/shared-lib.lua";
        auto text = s::read_file(lua);
        text.replace(text.find("[\"1.0.0\"]"), 9, "[\"1.0.1\"]");
        std::ofstream(lua, std::ios::binary) << text;
        fs::rename(one.at(".mcpp/.xlings/data/xpkgs/local-dev.shared-lib/1.0.0"), one.at(".mcpp/.xlings/data/xpkgs/local-dev.shared-lib/1.0.1"));
        toml = one.read("mcpp.toml");
        toml.replace(toml.find("\"local-dev.shared-lib\" = \"1.0.0\""), 32, "\"local-dev.shared-lib\" = \"1.0.1\"");
        one.write("mcpp.toml", toml);
        one.remove("target");
        r = one.mcpp({"build"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(s::count_matching(graph(one.dir()), compile_edges) > 0u)) << "a new dependency version was served from the old entry\n" << s::text(r);
    };

    "1140 a payload packaged again is compiled again, and so is what reads its headers"_test[s::gcc][s::fresh_sandbox] = [] {
        // A newer packaging revision replaces a version's files under the same path, and an archive's files keep
        // their times, so only the revision tells. A: the next `mcpp run`, which the fast path would replay, names
        // the payload and uses the files it has now; B: what was built is replayed after that; C: neither the
        // package cache nor the unit cache serves a fresh checkout anything of another revision.
        const s::options home{.where = s::home::inherited};
        const auto index = s::case_dir() / "local-index";
        auto lua = descriptor("held", "Packaged again", "src/held.cpp", false);
        lua.insert(lua.find("        targets ="), "        include_dirs = { \"include\" },\n");
        s::project app(s::case_dir() / "app", {{"mcpp.toml", consumer("app", "0.1.0", index, "\"local-dev.held\" = \"1.0.0\"")},
                                               {"src/main.cpp", "#include <cstdio>\n#include <held.h>\nint main() { std::printf(\"library %d, header %d\\n\", held(), HELD); }\n"}});
        const std::string payload = ".mcpp/.xlings/data/xpkgs/local-dev.held/1.0.0";
        const auto packaged = [&](int value, int revision) {
            auto entry = lua;
            entry.insert(entry.find("sha256 ="), std::format("revision = {},\n                ", revision));
            s::project(index, {{"pkgs/h/held.lua", entry}});
            app.write(payload + "/include/held.h", std::format("#pragma once\n#define HELD {}\nint held();\n", value));
            app.write(payload + "/src/held.cpp", "#include <held.h>\nint held() { return HELD; }\n");
            app.write(payload + "/.xpkg-install.json", std::format("{{\"revision\": {}}}\n", revision));
            age(app.at(payload), std::chrono::hours(24 * 30));
        };
        const auto run = [&](std::string_view what, std::string_view want) {
            const auto r = app.mcpp({"run"}, home);
            expect(fatal(e2e::succeeded(r))) << what << ": " << s::text(r);
            expect(eq(s::last_line(r.out), std::string(want))) << what << ": " << s::text(r);
            return s::text(r);
        };
        packaged(1, 0);
        run("the first build", "library 1, header 1");
        packaged(2, 1);
        expect(e2e::contains(run("A", "library 2, header 2"), "local-dev.held/1.0.0 was packaged again (revision 1, was 0)"));
        const auto again = run("B", "library 2, header 2");
        expect(!e2e::contains(again, "packaged again") && s::no_line(again, "^ *(Compiling|Linking)")) << again;
        app.remove("target");
        run("C: revision 1", "library 2, header 2");
        packaged(1, 0);
        app.remove("target");
        run("C: revision 0", "library 1, header 1");
    };

    "a file a description writes into its payload is compiled again when the description changes"_test[s::gcc][s::fresh_sandbox] = [] {
        // SPEC-001 §10.2: the version and the packaging revision stay, the path stays, and the bytes under it are
        // others. The unit cache took the path for the content, and the program kept the value of before.
        const s::options home{.where = s::home::inherited};
        const auto index = s::case_dir() / "local-index";
        auto lua = descriptor("written", "Written by its description", "src/written.cpp", false);
        s::project app(s::case_dir() / "app", {{"mcpp.toml", consumer("app", "0.1.0", index, "\"local-dev.written\" = \"1.0.0\"")},
                                               {".mcpp/.xlings/data/xpkgs/local-dev.written/1.0.0/src/written.cpp", "#include <written.h>\nint written() { return WRITTEN; }\n"},
                                               {"src/main.cpp", "#include <cstdio>\n#include <written.h>\nint main() { std::printf(\"library %d, header %d\\n\", written(), WRITTEN); }\n"}});
        const auto run = [&](int value) {
            auto entry = lua;
            entry.insert(entry.find("        targets ="), std::format("        include_dirs = {{ \"generated\" }},\n        generated_files = {{ [\"generated/written.h\"] = "
                "\"#define WRITTEN {}\\nint written();\\n\" }},\n", value));
            s::project(index, {{"pkgs/w/written.lua", entry}});
            const auto r = app.mcpp({"run"}, home);
            expect(fatal(e2e::succeeded(r))) << s::text(r);
            expect(eq(s::last_line(r.out), std::format("library {0}, header {0}", value))) << s::text(r);
        };
        run(1);
        run(2);
        app.remove("target");
        run(1);
        run(3);
    };

    "174 cache modes and commands"_test[s::gcc][s::fresh_sandbox] = [] {
        // --cache=global|local|off, --no-cache, MCPP_BUILD_CACHE and [build] cache; the fast path
        // honours the mode; cache dir, list, info, verify, gc (by last use), clean.
        const s::options home{.where = s::home::inherited};
        const auto mcpp_home = s::case_home(s::home::inherited);
        const auto tmp = s::case_dir();
        const auto index = tmp / "local-index";
        s::project(index, {{"pkgs/m/mode-lib.lua", descriptor("mode-lib", "Cache mode fixture", "src/**/*.cppm", true)}});
        const auto base = consumer("app", "0.1.0", index, "\"local-dev.mode-lib\" = \"1.0.0\"");
        s::project app(tmp / "app", {{".mcpp/.xlings/data/xpkgs/local-dev.mode-lib/1.0.0/src/lib.cppm", "export module mode.lib;\nexport int mode_value() { return 5; }\n"},
                                     {"src/main.cpp", "import std;\nimport mode.lib;\nint main() { std::println(\"{}\", mode_value()); return 0; }\n"},
                                     {"mcpp.toml", base}});
        const auto pkg = mcpp_home / "build-cache/v1/pkg";
        const auto stdc = mcpp_home / "build-cache/v1/std";
        const auto entries = [&] { return files_named(pkg, R"(entry\.json)"); };
        constexpr std::string_view compiled = R"(: (cxx_module|cxx_object) .*mode-lib)";
        const auto build = [&](std::vector<std::string> args, const s::options& o) {
            auto r = app.mcpp(std::move(args), o);
            expect(fatal(e2e::succeeded(r))) << s::text(r);
            return r;
        };

        auto r = app.mcpp({"cache", "dir"}, home);
        expect(fatal(s::text(r).starts_with((mcpp_home / "build-cache/v1").string()))) << "cache dir reported '" << s::text(r) << "'";

        // local: nothing read, nothing written; the dependency compiles in the project.
        build({"build", "--cache=local"}, home);
        expect(fatal(entries() == 0u)) << "--cache=local wrote " << entries() << " cache entries";
        expect(fatal(s::count_matching(graph(app.dir()), compiled) > 0u)) << "--cache=local did not compile the dependency locally";
        expect(fatal(s::has_line(output_of(app, "app"), "^5$"))) << "local build produced wrong output";

        // global (the default): writes an entry.
        app.remove("target");
        r = build({"build"}, home);
        expect(fatal(entries() == 1u)) << "default build wrote " << entries() << " entries, expected 1\n" << s::text(r);

        r = app.mcpp({"cache", "list"}, home);
        expect(fatal(e2e::contains(s::text(r), "mode-lib"))) << "list omits the entry\n" << s::text(r);
        r = app.mcpp({"cache", "list", "--json"}, home);
        const auto d = s::json(r.out);
        expect(fatal(d.contains("root") && d.contains("entries"))) << "list --json missing keys: " << r.out;
        nlohmann::json e;
        for (const auto& x : d["entries"])
            if (x["kind"] == "pkg") { e = x; break; }
        expect(fatal(!e.is_null())) << "list --json has no package entries";
        for (std::string_view k : {"kind", "label", "key", "dir", "bytes", "files", "accessed", "complete"})
            expect(fatal(e.contains(k))) << "entry missing '" << k << "': " << e.dump();
        expect(fatal(e["complete"].get<bool>())) << "fresh entry reported incomplete: " << e.dump();
        expect(fatal(e["bytes"].get<long long>() > 0)) << "entry reports " << e["bytes"].dump() << " bytes";
        r = app.mcpp({"cache", "info", "mode-lib"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "inputs"))) << "info omits key inputs\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "opt_level"))) << "info omits the profile axis\n" << s::text(r);
        r = app.mcpp({"cache", "verify"}, home);
        expect(fatal(e2e::succeeded(r))) << "verify failed on a healthy cache\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "all complete"))) << "verify message\n" << s::text(r);
        fs::path victim;
        for (const auto& f : s::find_files(pkg, ".*"))
            if (f.generic_string().contains("/obj/")) { victim = f; break; }
        expect(fatal(!victim.empty())) << "no cached object to remove";
        fs::rename(victim, victim.string() + ".bak");
        r = app.mcpp({"cache", "verify"}, home);
        expect(fatal(!e2e::succeeded(r))) << "verify passed with a missing artifact\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "incomplete"))) << "verify wording\n" << s::text(r);
        fs::rename(victim.string() + ".bak", victim);

        // off: clears this build's directory (not all of target/) and touches no cache.
        const auto marker = graph_dir(app.dir()) / "_off_marker";
        std::ofstream(marker).put('\n');
        const auto before = entries();
        build({"build", "--cache=off"}, home);
        expect(fatal(!fs::exists(marker))) << "--cache=off did not clear the build dir";
        expect(fatal(entries() == before)) << "--cache=off changed the cache (" << before << " -> " << entries() << ")";
        expect(fatal(s::count_matching(graph(app.dir()), compiled) > 0u)) << "--cache=off served the dependency from the cache";
        std::ofstream(marker).put('\n');
        build({"build", "--no-cache"}, home);
        expect(fatal(!fs::exists(marker))) << "--no-cache did not clear the build dir";
        r = app.mcpp({"build", "--cache=bogus", "--strict"}, home);
        expect(fatal(!e2e::succeeded(r))) << "--cache=bogus accepted under --strict\n" << s::text(r);
        expect(fatal(s::contains_nocase(s::text(r), "cache mode"))) << "unhelpful error\n" << s::text(r);

        // MCPP_BUILD_CACHE, then [build] cache, which --cache beats.
        app.remove("target");
        build({"build"}, {.where = s::home::inherited, .env = {{"MCPP_BUILD_CACHE", "local"}}});
        expect(fatal(s::count_matching(graph(app.dir()), compiled) > 0u)) << "MCPP_BUILD_CACHE=local was ignored";
        const auto local = base + "[build]\ncache = \"local\"\n";
        app.write("mcpp.toml", local);
        app.remove("target");
        build({"build"}, home);
        expect(fatal(s::count_matching(graph(app.dir()), compiled) > 0u)) << "[build] cache = local was ignored";
        app.remove("target");
        build({"build", "--cache=global"}, home);
        expect(fatal(s::count_matching(graph(app.dir()), compiled) == 0u)) << "--cache=global did not override [build] cache = local";

        // The fast path honours the declared mode: a global graph is not replayed for a local
        // request (mcpp.toml unchanged between the two builds, so only the recorded mode decides).
        app.remove("target");
        r = build({"build", "--cache=global"}, home);
        expect(fatal(s::count_matching(graph(app.dir()), R"(: stage_file .*mode-lib)") > 0u)) << "--cache=global did not produce stage edges\n" << s::text(r);
        r = build({"build"}, home);
        expect(fatal(s::count_matching(graph(app.dir()), R"(: stage_file .*mode-lib)") == 0u)) << "bare build replayed the global-mode graph: [build] cache = local was bypassed by the fast path\n" << s::text(r);
        expect(fatal(s::count_matching(graph(app.dir()), compiled) > 0u)) << "local mode did not compile the dependency";
        app.write("mcpp.toml", base);
        app.remove("target");
        build({"build"}, home);

        // gc: by last use, not by when the entry was written.
        const auto entry = s::find_files(pkg, R"(entry\.json)").front();
        auto doc = s::json_file(entry);
        doc["accessed"] = "1000";
        std::ofstream(entry, std::ios::binary) << doc.dump(2);
        fs::last_write_time(entry, s::file_time(std::chrono::sys_seconds{std::chrono::seconds{1000}}));
        r = app.mcpp({"cache", "gc", "--older-than", "1s"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(entries() == 0u)) << "gc did not collect a long-unused entry\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "Collected"))) << "gc wording\n" << s::text(r);
        app.remove("target");
        build({"build"}, home);
        build({"build"}, home);  // a hit
        r = app.mcpp({"cache", "gc", "--older-than", "1h"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(entries() == 1u)) << "gc collected an entry that was just used\n" << s::text(r);
        r = app.mcpp({"cache", "gc"}, home);
        expect(fatal(e2e::succeeded(r) && entries() == 1u)) << "gc by the limits of config.toml\n" << s::text(r);
        expect(fatal(fs::is_directory(stdc))) << "no std entries to protect";
        r = app.mcpp({"cache", "gc", "--max-size", "1B"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(entries() == 0u)) << "gc --max-size kept package entries\n" << s::text(r);
        expect(fatal(fs::is_directory(stdc))) << "gc --max-size evicted std entries\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "the cache occupies"))) << "gc does not say what is left\n" << s::text(r);

        // clean --std / --all / --legacy.
        app.remove("target");
        build({"build"}, home);
        expect(fatal(fs::is_directory(stdc))) << "no std cache dir";
        app.mcpp({"cache", "clean", "--std"}, home);
        expect(fatal(!fs::is_directory(stdc))) << "clean --std left the std entries";
        expect(fatal(entries() == 1u)) << "clean --std dropped package entries too";
        app.mcpp({"cache", "clean", "--all"}, home);
        expect(fatal(entries() == 0u)) << "clean --all left package entries";
        s::project(mcpp_home / "bmi/deadbeef/deps/idx/pkg@1.0.0", {{"old.o", "x\n"}});
        r = app.mcpp({"cache", "clean", "--legacy"}, home);
        expect(fatal(!fs::exists(mcpp_home / "bmi"))) << "clean --legacy left " << (mcpp_home / "bmi").string() << "\n" << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "pre-v1"))) << "legacy wording\n" << s::text(r);
    };

    "184 build cache object layout"_test[s::gcc][s::fresh_sandbox] = [] {
        // An entry's object layout excludes the consumer (mcpp#344): two libraries that collide
        // on compress.c, in both orders, and the second project reuses lib-a with zero compile
        // edges and prints 42.
        const s::options home{.where = s::home::inherited};
        const auto mcpp_home = s::case_home(s::home::inherited);
        const auto tmp = s::case_dir();
        const auto index = tmp / "local-index";
        s::project(index, {{"pkgs/l/lib-a.lua", descriptor("lib-a", "collides on compress.c", "src/**/*.c", false)},
                           {"pkgs/l/lib-b.lua", descriptor("lib-b", "collides on compress.c", "src/**/*.c", false)}});
        const auto make = [&](std::string_view name, bool with_b) {
            const auto deps = with_b ? "\"local-dev.lib-a\" = \"1.0.0\"\n\"local-dev.lib-b\" = \"1.0.0\"" : "\"local-dev.lib-a\" = \"1.0.0\"";
            const auto main = with_b ? "import std;\nextern \"C\" int a_value(void);\nextern \"C\" int b_value(void);\nint main() { std::println(\"{}\", a_value() + b_value() + 1); return 0; }\n"
                                     : "import std;\nextern \"C\" int a_value(void);\nint main() { std::println(\"{}\", a_value() + 2); return 0; }\n";
            s::project p(tmp / name, {{".mcpp/.xlings/data/xpkgs/local-dev.lib-a/1.0.0/src/compress.c", "int a_value(void) { return 40; }\n"},
                                      {"src/main.cpp", main},
                                      {"mcpp.toml", consumer(name, "0.1.0", index, deps)}});
            if (with_b) p.write(".mcpp/.xlings/data/xpkgs/local-dev.lib-b/1.0.0/src/compress.c", "int b_value(void) { return 1; }\n");
            return p;
        };
        const auto both = make("both", true);
        const auto onlya = make("onlya", false);
        const auto check = [&](const s::project& p, std::string_view name, bool reuses) {
            p.remove("target");
            auto r = p.mcpp({"build"}, home);
            expect(fatal(e2e::succeeded(r))) << name << " failed to build (" << (reuses ? "reuses" : "cold") << ")\n" << s::text(r);
            const auto n = graph(p.dir());
            expect(fatal(!n.empty())) << name << " has no build.ninja";
            if (reuses) {
                expect(fatal(s::count_matching(n, R"(: (cxx_module|cxx_object|c_object|cxx_scan) .*lib-a)") == 0u)) << name << " recompiled lib-a instead of reusing the entry the other project populated";
                expect(fatal(s::count_matching(n, R"(^build .* : stage_file .*lib-a)") > 0u)) << name << " has neither compile nor stage edges for lib-a";
            }
            expect(fatal(s::has_line(output_of(p, name), "^42$"))) << name << " produced the wrong answer: staged the wrong object?";
        };
        fs::remove_all(mcpp_home / "build-cache");
        check(both, "both", false);
        check(onlya, "onlya", true);
        fs::remove_all(mcpp_home / "build-cache");
        check(onlya, "onlya", false);
        check(both, "both", true);
        const auto r = both.mcpp({"cache", "verify"}, home);
        expect(fatal(e2e::succeeded(r))) << "cache verify reported incomplete entries\n" << s::text(r);
    };

    "212 cached dep std is ordered"_test[s::gcc][s::fresh_sandbox] = [] {
        // mcpp#405: a dependency that imports std, consumed by a project that does not, builds on
        // a cache hit: the staged-cache aggregate names the std BMI. Nothing is deleted between
        // the builds.
        const s::options home{.where = s::home::inherited};
        const auto tmp = s::case_dir();
        const auto index = tmp / "local-index";
        s::project(index, {{"pkgs/s/stdlib-dep.lua", descriptor("stdlib-dep", "A dependency whose module imports std", "src/**/*.cppm", true)}});
        const auto make = [&](std::string_view name) {
            return s::project(tmp / name, {{".mcpp/.xlings/data/xpkgs/local-dev.stdlib-dep/1.0.0/src/lib.cppm", "export module stdlib.dep;\nimport std;\nexport std::string dep_greeting() { return std::string(\"42\"); }\n"},
                                           {"src/main.cpp", "import stdlib.dep;\nextern \"C\" int puts(const char*);\nint main() { puts(dep_greeting().c_str()); return 0; }\n"},
                                           {"mcpp.toml", consumer(name, "0.1.0", index, "\"local-dev.stdlib-dep\" = \"1.0.0\"")}});
        };
        const auto miss = make("projmiss");
        auto r = miss.mcpp({"build"}, home);
        expect(fatal(e2e::succeeded(r))) << "cold build (cache miss) failed: a fixture problem, not #405\n" << s::text(r);
        const auto hit = make("projhit");
        r = hit.mcpp({"build", "-v"}, home);
        expect(fatal(e2e::succeeded(r))) << "second project (cache hit) did not build" << (e2e::contains(s::text(r), "std.gcm") ? " (mcpp#405: the restored BMI's std edge is not in the graph)" : "") << "\n" << s::text(r);
        expect(fatal(s::has_line(s::text(r), R"(Cached local-dev\.stdlib-dep v1\.0\.0 \((index [^,)]+, )?[0-9]+ units?\))"))) << "the second project did not hit the cache, so #405 was not exercised\n" << s::text(r);
        const auto n = graph(hit.dir());
        expect(fatal(!n.empty())) << "projhit has no build.ninja";
        std::string phony;
        for (const auto& l : s::lines_with(n, "build _mcpp_staged_cache : phony"))
            if (l.starts_with("build _mcpp_staged_cache : phony")) { phony = l; break; }
        expect(fatal(!phony.empty())) << "no _mcpp_staged_cache aggregate, so the dependency was not staged";
        expect(fatal(e2e::contains(phony, "std.gcm"))) << "the staged-cache aggregate does not include the std BMI\n" << phony;
        expect(fatal(s::has_line(output_of(hit, "projhit"), "^42$"))) << "staged artifacts produced wrong output";
    };

    "959 a package is keyed by every module it imports"_test[s::gcc][s::fresh_sandbox] = [] {
        // A cached package's key covers every package whose module it imports, declared or not:
        // ex.lib imports ex.api without stating it, and a new ex.api interface compiles ex.lib
        // again rather than serving the entry compiled against the old one.
        const s::options home{.where = s::home::inherited};
        const auto mcpp_home = s::case_home(s::home::inherited);
        const auto tmp = s::case_dir();
        const auto descriptor = [](std::string_view name, std::vector<std::string_view> versions) {
            std::string rows;
            for (auto v : versions)
                rows += std::format("            [\"{0}\"] = {{ url = \"https://example.invalid/{1}-{0}.tar.gz\", sha256 = \"{2}\" }},\n", v, name, std::string(64, '0'));
            return std::format("package = {{\n    spec = \"1\",\n    namespace = \"ex\",\n    name = \"ex.{0}\",\n    description = \"959\",\n    licenses = {{\"MIT\"}},\n    type = \"package\",\n    xpm = {{\n        linux   = {{\n{1}        }},\n        macosx  = {{\n{1}        }},\n        windows = {{\n{1}        }},\n    }},\n    mcpp = {{\n        language = \"c++23\",\n        import_std = false,\n        sources = {{ \"src/{0}.cppm\" }},\n        targets = {{ [\"{0}\"] = {{ kind = \"lib\" }} }},\n        deps = {{}},\n    }},\n}}\n",
                               name, rows);
        };
        s::project(tmp / "index", {{"pkgs/e/ex.api.lua", descriptor("api", {"0.1.0", "0.2.0"})}, {"pkgs/e/ex.lib.lua", descriptor("lib", {"0.1.0"})}});
        s::project app(tmp / "app", {{".mcpp/.xlings/data/xpkgs/ex.api/0.1.0/src/api.cppm", "export module ex.api;\nexport namespace api { inline int value() { return 1; } }\n"},
                                     {".mcpp/.xlings/data/xpkgs/ex.api/0.2.0/src/api.cppm", "export module ex.api;\nexport namespace api { struct Box { int v; }; inline int value() { return Box{2}.v; } }\n"},
                                     {".mcpp/.xlings/data/xpkgs/ex.lib/0.1.0/src/lib.cppm", "export module ex.lib;\nimport ex.api;\nexport namespace lib { inline int twice() { return 2 * api::value(); } }\n"},
                                     {"src/main.cpp", "import ex.lib;\nint main() { return lib::twice() == EXPECT ? 0 : 1; }\n"}});
        const auto manifest = [&](std::string_view api, int expected) {
            app.write("mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n[build]\ncxxflags = [\"-DEXPECT={}\"]\n[dependencies]\n\"ex.api\" = \"={}\"\n\"ex.lib\" = \"=0.1.0\"\n[indices]\nex = {{ path = \"{}\" }}\n",
                                               expected, api, (tmp / "index").generic_string()));
        };
        const auto pkg = mcpp_home / "build-cache/v1/pkg";
        manifest("0.1.0", 2);
        auto r = app.mcpp({"run"}, home);
        expect(fatal(e2e::succeeded(r))) << "A: the project over ex.api 0.1.0\n" << s::text(r);
        expect(fatal(!s::glob(pkg, "*/ex.lib@0.1.0").empty())) << "A: ex.lib was not cached\n" << s::text(r);
        manifest("0.2.0", 4);
        r = app.mcpp({"run"}, home);
        expect(fatal(e2e::succeeded(r))) << "B: the project over ex.api 0.2.0 with the same ex.lib\n" << s::text(r);
        expect(fatal(s::lacks(s::text(r), "CRC mismatch"))) << "B: ex.lib compiled against ex.api 0.1.0 was served";
        const auto keyed = s::glob(pkg, "*/ex.lib@0.1.0/*");
        expect(fatal(std::ranges::count_if(keyed, [](const fs::path& p) { return fs::is_directory(p); }) == 2)) << "B: ex.lib has not one entry per interface it imported\n" << s::text(r);
    };

    "1133 an entry is served only against the interfaces it was compiled with"_test[s::gcc] = [] {
        // SPEC-001 §10.4 item 7: a path dependency `upper` imports `lower`; once `lower`'s entry is
        // gone (as `mcpp cache gc` removes the least used) and the same trees are built at another
        // path, `lower` is compiled again and `upper`, whose entry holds a BMI compiled against the
        // first `lower`, is compiled with it rather than served ("module 'lower' CRC mismatch").
        s::own_home(s::home::inherited);
        const auto pkg = s::case_home(s::home::inherited) / "build-cache/v1/pkg";
        const auto trees = [](const fs::path& at) {
            s::project(at / "lower", {{"mcpp.toml", "[package]\nname = \"lower\"\nversion = \"0.1.0\"\n\n[targets.lower]\nkind = \"lib\"\n"},
                                     {"src/lower.cppm", "export module lower;\nexport int lower_v() { return 4; }\n"}});
            s::project(at / "upper", {{"mcpp.toml", "[package]\nname = \"upper\"\nversion = \"0.1.0\"\n\n[targets.upper]\nkind = \"lib\"\n\n[dependencies]\nlower = { path = \"../lower\" }\n"},
                                    {"src/upper.cppm", "export module upper;\nimport lower;\nexport int upper_v() { return 2 * lower_v(); }\n"}});
            return s::project(at / "app", {{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[dependencies]\nupper = { path = \"../upper\" }\n"},
                                           {"src/main.cpp", "import upper;\nint main() { return upper_v() == 8 ? 0 : 1; }\n"}});
        };
        auto first = trees(s::case_dir() / "first");
        auto r = first.mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << "the first tree\n" << s::text(r);
        const auto lowerEntries = s::glob(pkg, "*/*lower@0.1.0+path.*");
        expect(fatal(!lowerEntries.empty() && !s::glob(pkg, "*/*upper@0.1.0+path.*").empty())) << "the path dependencies were not cached\n" << s::text(r);
        for (auto const& e : lowerEntries) fs::remove_all(e);

        auto second = trees(s::case_dir() / "second");
        r = second.mcpp({"run", "-v"});
        expect(fatal(e2e::succeeded(r))) << "the same trees at another path after lower's entry was removed\n" << s::text(r);
        expect(s::lacks(s::text(r), "CRC mismatch")) << s::text(r);
        expect(s::has_line(s::text(r), R"(cache: \S*upper 0\.1\.0 not served \[upstream-filled\])")) << "upper was not compiled with the lower it imports\n" << s::text(r);

        auto third = trees(s::case_dir() / "third");
        r = third.mcpp({"run", "-v"});
        expect(fatal(e2e::succeeded(r))) << "a third tree over both entries\n" << s::text(r);
        expect(s::no_line(s::text(r), R"(cache: \S*(upper|lower) 0\.1\.0 not served)")) << "an entry filled against its interfaces was not served\n" << s::text(r);
    };

    "an entry of a module serves where the headers it was compiled with are gone"_test[s::llvm] = [] {
        // mcpp#1131 item 1 (SPEC-001 §10.4 item 8). A Clang interface names the headers its module
        // read, and an importer that emits an inline function of one with debug information opens the
        // file. The package lies in the first project's own store, and the entry that project filled
        // serves the second one after the first is removed.
        s::own_home(s::home::inherited);
        const auto tmp = s::case_dir();
        s::project(tmp / "index", {{"pkgs/p/point.lua", descriptor("point", "a module over a header", "src/point.cppm", false)}});
        const auto tree = [&](std::string_view name) {
            return s::project(tmp / name, {{"mcpp.toml", consumer("app", "0.1.0", tmp / "index", "\"local-dev.point\" = \"1.0.0\"")},
                                           {"src/main.cpp", "import point;\nint main() {\n    Point p{1, 1};\n    return inside(&p) ? 0 : 1;\n}\n"},
                                           {".mcpp/.xlings/data/xpkgs/local-dev.point/1.0.0/src/point.h", "#pragma once\nstruct Point { int x, y; };\ninline int inside(const Point* p) { return p->x > 0 && p->y > 0; }\n"},
                                           {".mcpp/.xlings/data/xpkgs/local-dev.point/1.0.0/src/point.cppm", "module;\n#include \"point.h\"\nexport module point;\nexport using ::Point;\nexport using ::inside;\n"}});
        };
        const auto toolchain = "llvm@" + s::llvm_version();
        auto r = tree("first").mcpp({"run", "--toolchain", toolchain});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        fs::remove_all(tmp / "first");
        r = tree("second").mcpp({"run", "--toolchain", toolchain});
        expect(fatal(e2e::succeeded(r))) << "the entry needed a file of the first project\n" << s::text(r);
        expect(s::has_line(s::text(r), R"(Cached local-dev\.point v1\.0\.0)")) << "the second project did not take the entry\n" << s::text(r);
    };

    "an entry whose file was cut short is made again"_test[s::gcc] = [] {
        // mcpp#1132 (SPEC-011 §5.2, item 4). A machine that stopped while an entry was written leaves
        // an empty file under its name. A second project over the same package compiles it again, with a
        // word of why, and the entry it writes serves the third.
        s::own_home(s::home::inherited);
        const auto tmp = s::case_dir();
        s::project(tmp / "lib", {{"mcpp.toml", "[package]\nname = \"seven\"\nversion = \"0.1.0\"\n\n[targets.seven]\nkind = \"lib\"\n"},
                                 {"src/seven.cppm", "export module seven;\nexport int seven_v();\n"},
                                 {"src/seven.cpp", "module seven;\nint seven_v() { return 7; }\n"}});
        const auto app = [&](std::string_view name) {
            return s::project(tmp / name, {{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[dependencies]\nseven = { path = \"../lib\" }\n"},
                                           {"src/main.cpp", "import seven;\nint main() { return seven_v() == 7 ? 0 : 1; }\n"}});
        };
        auto r = app("one").mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto entries = s::glob(s::case_home(s::home::inherited) / "build-cache/v1/pkg", "*/*seven@0.1.0+path.*/*");
        expect(fatal(entries.size() == 1)) << "one entry was expected\n" << s::text(r);
        const auto objects = s::find_files(entries.front() / "obj", R"(.*\.o)");
        expect(fatal(!objects.empty())) << "the entry holds no object";
        for (const auto& f : objects) std::ofstream(f, std::ios::binary | std::ios::trunc);
        r = app("two").mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << "an object with nothing in it was used\n" << s::text(r);
        expect(e2e::contains(s::text(r), "missing or cut short")) << s::text(r);
        r = app("three").mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), R"(Cached \S*seven v0\.1\.0)")) << "the entry was not written again\n" << s::text(r);
    };

    "1029 an unused std module is collected by age"_test = [] {
        // mcpp#874: `cache prune --older-than` and `cache gc --older-than` collect a std module
        // unused for 3 days and keep one used now; `cache gc --max-size 0` keeps std modules.
        const s::options home{.where = s::home::fresh};
        const auto std_dir = s::case_home(s::home::fresh) / "build-cache/v1/std";
        const auto nowhere = s::case_dir();
        const auto seed = [&](std::string_view name, int days) {
            const auto e = std_dir / name;
            fs::create_directories(e / "pcm.cache");
            std::ofstream(e / "std-module.json") << "{\"compiler\":\"gcc\",\"compiler_version\":\"16.1.0\",\"cpp_standard\":\"c++23\",\"stdlib\":\"libstdc++\"}\n";
            std::ofstream(e / "std.o") << "x";
            age(e, std::chrono::hours{24 * days});
        };
        const std::vector<std::vector<std::string>> commands{{"cache", "prune", "--older-than", "1d"}, {"cache", "gc", "--older-than", "1d"}};
        for (const auto& cmd : commands) {
            fs::remove_all(std_dir);
            seed("old", 3);
            seed("fresh", 0);
            const auto r = s::mcpp(cmd, nowhere, home);
            expect(fatal(e2e::succeeded(r))) << r.line << "\n" << s::text(r);
            expect(fatal(!fs::exists(std_dir / "old"))) << r.line << " kept a std module unused for 3 days\n" << s::text(r);
            expect(fatal(fs::exists(std_dir / "fresh"))) << r.line << " removed a std module used now\n" << s::text(r);
        }
        fs::remove_all(std_dir);
        seed("old", 3);
        const auto r = s::mcpp({"cache", "gc", "--max-size", "0"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(fs::exists(std_dir / "old"))) << "a size budget evicted a std module\n" << s::text(r);
    };

    "1154 a build holds its payloads as the store's roots"_test[s::unix_shell][s::fresh_sandbox] = [] {
        // Design 2026-11-22 §3.11: A a build records the store's payloads its graph names
        // (`roots.list`) and holds each as a root, a link to the payload; B the store's collection
        // does not list them; C a root no build used for the period is released first, and a dry
        // run removes nothing. (E: 2026.12.26.1.)
        const s::options home{.where = s::home::inherited};
        const auto mcpp_home = s::case_home(s::home::inherited);
        s::project p({{"mcpp.toml", "[package]\nname    = \"held\"\nversion = \"0.1.0\"\n"},
                      {"src/main.cpp", "import std;\nint main() { std::println(\"held\"); }\n"}});
        auto r = p.mcpp({"build"}, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto lists = s::find_files(p.at("target"), R"(roots\.list)");
        expect(fatal(lists.size() == 1u)) << "A: no roots.list beside the graph";
        const auto roots = mcpp_home / "registry/data/roots/mcpp";
        std::vector<std::string> held;
        std::istringstream lines(s::read_file(lists.front()));
        for (std::string line; std::getline(lines, line);) if (!line.empty()) held.push_back(line);
        expect(fatal(std::ranges::any_of(held, [](const std::string& h) { return h.starts_with("xim-x-gcc/") || h.starts_with("xim-x-llvm/"); })))
            << "A: the toolchain's payload is not among the held: " << s::read_file(lists.front());
        for (const auto& h : held) {
            const auto name = h.substr(0, h.find('/')) + "@" + h.substr(h.find('/') + 1);
            expect(fatal(fs::is_symlink(roots / name) && fs::is_directory(roots / name))) << "A: no root " << name << " that reaches its payload";
        }
        r = p.mcpp({"cache", "gc", "--older-than", "3650d", "--dry-run"}, home);
        expect(fatal(e2e::succeeded(r))) << "B: " << s::text(r);
        for (const auto& h : held)
            expect(fatal(s::lacks(s::text(r), h.substr(0, h.find('/')) + "@" + h.substr(h.find('/') + 1))))
                << "B: the collection lists a held payload " << h << "\n" << s::text(r);
        const auto first = held.front();
        const auto aged = roots / (first.substr(0, first.find('/')) + "@" + first.substr(first.find('/') + 1));
        expect(fatal(e2e::succeeded(e2e::run({.argv = {"touch", "-h", "-t", "200001010000", aged.string()}})))) << "C: the root could not be aged";
        r = p.mcpp({"cache", "gc", "--older-than", "30d", "--dry-run"}, home);
        expect(fatal(e2e::succeeded(r))) << "C: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "Would release the store's root " + aged.filename().string()))) << "C: " << s::text(r);
        expect(fatal(fs::is_symlink(aged))) << "C: a dry run released the root";
        // D: the next build renews the root it holds, so it is no longer unused.
        r = p.mcpp({"build"}, home);
        expect(fatal(e2e::succeeded(r))) << "D: " << s::text(r);
        expect(fatal(s::lacks(s::text(r), "were not registered"))) << "D: " << s::text(r);
        r = p.mcpp({"cache", "gc", "--older-than", "30d", "--dry-run"}, home);
        expect(fatal(e2e::succeeded(r))) << "D: " << s::text(r);
        expect(fatal(s::lacks(s::text(r), "Would release the store's root " + aged.filename().string()))) << "D: " << s::text(r);
        // E: a link that an interrupted build left beside the roots holds its payload as a root does: it is released.
        const auto left = roots / ("." + aged.filename().string() + ".0123abcd");
        fs::create_symlink(fs::read_symlink(aged), left);
        const auto old = e2e::run({.argv = {"touch", "-h", "-t", "200001010000", left.string()}});
        r = p.mcpp({"cache", "gc", "--older-than", "3650d", "--dry-run"}, home);
        fs::remove(left);
        expect(fatal(e2e::succeeded(old) && e2e::succeeded(r))) << "E: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "that interrupted builds left beside the store's roots"))) << "E: " << s::text(r);
    };

    "1158 every build registers its roots, a present root too"_test[s::fresh_sandbox] = [] {
        // Design 2026-11-22 §3.11: a root already present is replaced by the next build's on every
        // system; a rename over a directory's link is refused on Windows, so it is moved aside.
        const s::options home{.where = s::home::inherited};
        s::project p({{"mcpp.toml", "[package]\nname    = \"held\"\nversion = \"0.1.0\"\n"},
                      {"src/main.cpp", "import std;\nint main() { std::println(\"held\"); }\n"}});
        for (int build = 1; build <= 2; ++build) {
            if (build == 2) p.write("src/main.cpp", "import std;\nint main() { std::println(\"held again\"); }\n");
            auto r = p.mcpp({"build"}, home);
            expect(fatal(e2e::succeeded(r))) << "build " << build << ": " << s::text(r);
            expect(fatal(s::lacks(s::text(r), "were not registered"))) << "build " << build << ": " << s::text(r);
        }
    };

    "1165 the work directories of plans are cache entries"_test = [] {
        // mcpp#969: the directories `emit build-database`, `pack --list-formats` and `publish`
        // plan in are listed by `cache list` with the project their record names, collected by
        // `cache prune --older-than`, `cache gc --older-than` and `gc --max-size` by their
        // record's time (a directory from before the record by its own). `cache clean --all`
        // removes them with every other kind of entry; a bare `cache clean` leaves them.
        const s::options home{.where = s::home::fresh};
        const auto cache = s::case_home(s::home::fresh) / "cache";
        const auto nowhere = s::case_dir();
        const auto old = cache / "build-database" / "old";
        const auto fresh = cache / "pack-formats" / "fresh";
        const auto legacy = cache / "publish-plan" / "legacy";
        const auto seed = [&](const fs::path& d, int days, bool record) {
            fs::create_directories(d / "target");
            std::ofstream(d / "target" / "build.ninja") << "# planned\n";
            if (record) std::ofstream(d / ".mcpp-plan", std::ios::binary) << "/projects/" << d.filename().generic_string() << "\n";
            age(d, std::chrono::hours{24 * days});
        };
        const auto seed_all = [&] {
            fs::remove_all(cache);
            seed(old, 3, true);
            seed(fresh, 0, true);
            seed(legacy, 3, false);
        };

        seed_all();
        auto r = s::mcpp({"cache", "list", "--json"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        std::map<std::string, std::string> labels;
        for (const auto& e : s::json(r.out)["entries"])
            if (e["kind"] == "work") labels[e["key"].get<std::string>()] = e["label"].get<std::string>();
        expect(fatal(labels.size() == 3u)) << "cache list does not list the three work directories\n" << r.out;
        expect(fatal(labels["old"] == "emit build-database (work directory of /projects/old)")) << labels["old"];
        expect(fatal(labels["fresh"] == "pack --list-formats (work directory of /projects/fresh)")) << labels["fresh"];
        expect(fatal(labels["legacy"] == "publish (work directory)")) << labels["legacy"];

        const std::vector<std::vector<std::string>> by_age{{"cache", "prune", "--older-than", "1d"}, {"cache", "gc", "--older-than", "1d"}};
        for (const auto& cmd : by_age) {
            seed_all();
            r = s::mcpp(cmd, nowhere, home);
            expect(fatal(e2e::succeeded(r))) << r.line << "\n" << s::text(r);
            expect(fatal(!fs::exists(old))) << r.line << " kept a work directory unused for 3 days\n" << s::text(r);
            expect(fatal(!fs::exists(legacy))) << r.line << " kept a work directory without a record, 3 days old\n" << s::text(r);
            expect(fatal(fs::exists(fresh))) << r.line << " removed a work directory used now\n" << s::text(r);
        }
        r = s::mcpp({"cache", "gc", "--max-size", "1B"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(!fs::exists(fresh))) << "a size budget kept a work directory\n" << s::text(r);

        seed_all();
        r = s::mcpp({"cache", "clean"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(fs::exists(old) && fs::exists(fresh) && fs::exists(legacy))) << "a bare cache clean removed work directories\n" << s::text(r);
        r = s::mcpp({"cache", "clean", "--all"}, nowhere, home);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(!fs::exists(old) && !fs::exists(fresh) && !fs::exists(legacy))) << "clean --all left a work directory\n" << s::text(r);
    };

    "1171 an entry two trees use is kept for one when the other is edited"_test[s::gcc] = [] {
        // mcpp#1025 item 1 (docs/09): two checkouts of one library share its entry; an edit in one
        // writes a new entry and withdraws that checkout from the old one, which the other still
        // uses and builds from; once both are edited, the old entry has no user and is removed.
        const auto root = s::case_dir();
        // A package of this run's own name: the shared home keeps the entries of earlier runs.
        const auto package = std::format("share1171x{:08x}", std::random_device{}());
        auto library = [&](std::string_view tree, int answer) {
            s::project(root / tree, {{"mcpp.toml", std::format("[package]\nname    = \"{0}\"\nversion = \"0.1.0\"\n\n[build]\nsources = [\"src/*.cppm\"]\n\n[targets.{0}]\nkind = \"lib\"\n", package)},
                                     {"src/share1171.cppm", std::format("export module share1171;\nexport int answer() {{ return {}; }}\n", answer)}});
        };
        auto app = [&](std::string_view name, std::string_view tree) {
            return s::project(root / name, {{"mcpp.toml", std::format("[package]\nname    = \"{0}\"\nversion = \"0.1.0\"\n\n[dependencies]\n{2} = {{ path = \"../{1}\" }}\n\n"
                                                                      "[targets.{0}]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", name, tree, package)},
                                            {"src/main.cpp", "import share1171;\nint main() { return answer() > 0 ? 0 : 1; }\n"}});
        };
        library("one", 1);
        library("two", 1);
        auto a = app("appone", "one");
        auto b = app("apptwo", "two");
        auto dir = s::text(a.mcpp({"cache", "dir"}));
        while (!dir.empty() && (dir.back() == '\n' || dir.back() == '\r')) dir.pop_back();
        const fs::path cache{dir};
        auto entries = [&] { return s::glob(cache, std::format("pkg/*/{}@0.1.0+path.*/*/entry.json", package)).size(); };
        expect(fatal(e2e::succeeded(a.mcpp({"build"})))) << "appone: build failed";
        expect(fatal(e2e::succeeded(b.mcpp({"build"})))) << "apptwo: build failed";
        expect(fatal(eq(entries(), std::size_t{1}))) << "two trees of one content did not share one entry under " << cache;
        library("one", 2);
        expect(fatal(e2e::succeeded(a.mcpp({"build"})))) << "appone: the build after the edit failed";
        expect(fatal(eq(entries(), std::size_t{2}))) << "the entry the other tree uses was removed by an edit of this one";
        b.remove("target");
        auto r = b.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "apptwo: a clean build from the kept entry failed\n" << s::text(r);
        library("two", 2);
        expect(fatal(e2e::succeeded(b.mcpp({"build"})))) << "apptwo: the build after the edit failed";
        expect(fatal(eq(entries(), std::size_t{1}))) << "the entry no tree uses was kept";
    };
}};
