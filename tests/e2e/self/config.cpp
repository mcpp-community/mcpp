// A home's configuration: `self env` and `self init`, what `self config` shows, the mirror chosen
// by where the user is and set without a bootstrap, the index migrated and healed in config.toml and the registry's .xlings.json, and a project's
// xlings environment materialised, with a package it names at another version than the toolchain
// said once (formerly tests/e2e/10, 38, 39, 46, 88, 151).
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

// A home of the case that does not exist yet (the scripts' `$TMP/mcpp-home`) and mcpp run in it.
struct cold_home {
    fs::path dir = s::case_dir() / "mcpp-home";
    s::options o{.env = {{"MCPP_HOME", dir.string()}}};
    e2e::outcome mcpp(std::vector<std::string> args) const { return s::mcpp(std::move(args), s::case_dir(), o); }
    std::string read(std::string_view rel) const { return fs::exists(dir / rel) ? s::read_file(dir / rel) : ""; }
};

nlohmann::json mcpplibs_entry(const fs::path& xj) {
    for (const auto& r : s::json_file(xj)["index_repos"])
        if (r["name"] == "mcpplibs") return r;
    fail("no mcpplibs entry in " + xj.string());
}

E2E config{"config", s::home_fixture, [] {
    "10 env command"_test = [] {
        // `self env` does not initialise a cold home; `self init --offline` lays it out (bin,
        // registry, build-cache/v1, cache, config.toml, mcpp's record of the registry's statement
        // with mcpplibs and no awesome) and places no xlings program: the registry is written by
        // the libxlings mcpp links (design 2026-12-18 D4) when an operation first needs it, online;
        // `self env` names MCPP_HOME, that provider, mcpplibs.
        const cold_home h;
        const auto env = h.mcpp({"self", "env"});
        expect(fatal(!fs::exists(h.dir))) << "self env initialized a cold home";
        auto r = h.mcpp({"--offline", "self", "init"});
        expect(fatal(r.started && (r.status == 0 || r.status == 1))) << s::text(r);
        for (std::string_view d : {"bin", "registry", "build-cache/v1", "cache"})
            expect(fatal(fs::is_directory(h.dir / d))) << "missing " << d << "/";
        expect(fatal(fs::is_regular_file(h.dir / "config.toml"))) << "missing config.toml";
        expect(fatal(fs::is_regular_file(h.dir / "registry/.mcpp-registry.json"))) << "missing the registry's record";
        expect(fatal(!fs::exists(h.dir / s::exe("registry/bin/xlings")))) << "an xlings program was placed in the registry";
        const auto xj = h.read("registry/.mcpp-registry.json");
        expect(fatal(e2e::contains(xj, "\"name\": \"mcpplibs\""))) << "the record misses mcpplibs: " << xj;
        expect(fatal(s::lacks(xj, "\"name\": \"awesome\""))) << "the record should NOT contain awesome: " << xj;
        for (std::string_view w : {"MCPP_HOME", "builtin (libxlings", "mcpplibs"})
            expect(fatal(e2e::contains(s::text(env), w))) << "no " << w << " in env output: " << s::text(env);
    };

    "38 self config mirror"_test = [] {
        // Reading the configuration initialises nothing; auto writes the region mcpp infers, never
        // `auto`, with its basis beside it; GLOBAL and cn are written as stated and remove the
        // basis; an invalid mirror is refused.
        const cold_home h;
        auto r = h.mcpp({"self", "config"});
        expect(fatal(e2e::succeeded(r))) << "reading a fresh configuration failed: " << s::text(r);
        expect(fatal(!fs::exists(h.dir))) << "reading configuration initialized the home";
        r = h.mcpp({"self", "config", "--mirror", "auto"});
        expect(fatal(e2e::succeeded(r))) << "self config --mirror auto failed: " << s::text(r);
        // The registry is made when an operation first needs it; until then mcpp's record of its
        // statement holds the mirror it is made with.
        const auto inferred = s::json_file(h.dir / "registry/.mcpp-registry.json").value("mirror", "");
        expect(fatal(inferred == "CN" || inferred == "GLOBAL")) << "auto wrote " << inferred << ": " << h.read("registry/.mcpp-registry.json");
        expect(fatal(h.read("registry/.mcpp-mirror").starts_with(inferred + ": "))) << "no basis for the inferred value: " << h.read("registry/.mcpp-mirror");
        expect(fatal(e2e::contains(s::text(r), std::format("xlings mirror = {} (", inferred)))) << s::text(r);
        for (auto [arg, want] : {std::pair{"GLOBAL", "GLOBAL"}, {"cn", "CN"}}) {
            r = h.mcpp({"self", "config", "--mirror", arg});
            expect(fatal(e2e::succeeded(r))) << "self config --mirror " << arg << " failed: " << s::text(r);
            expect(fatal(e2e::contains(h.read("registry/.mcpp-registry.json"), std::format("\"mirror\": \"{}\"", want)))) << "mirror should be " << want << ": " << h.read("registry/.mcpp-registry.json");
            expect(fatal(!fs::exists(h.dir / "registry/.mcpp-mirror"))) << "a stated mirror kept the inferred basis";
        }
        r = h.mcpp({"self", "config"});
        expect(fatal(e2e::contains(r.out, "mirror              = CN (stated with mcpp self config --mirror)"))) << s::text(r);
        r = h.mcpp({"self", "config", "--mirror", "BAD"});
        expect(fatal(r.started && r.status != 0)) << "an invalid mirror unexpectedly succeeded: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "invalid mirror"))) << "invalid mirror diagnostic missing: " << s::text(r);
    };

    "self config shows mcpp's configuration and the provider it chooses, not the provider's record"_test = [] {
        // `mcpp self config` is the configuration a run of the home is given: mcpp's keys and the
        // provider they choose, as mcpp resolved them, on standard output; `--format json` is the
        // same as `mcpp.config`. The provider's own record (its install state, the paths of the
        // user's projects) is named by its path and never shown, however much it holds.
        const cold_home h;
        auto r = h.mcpp({"--offline", "self", "init"});
        expect(fatal(r.started && (r.status == 0 || r.status == 1))) << s::text(r);
        // The registry as the provider made it: the mirror mcpp stated, and what the provider keeps
        // of its own.
        const auto record = h.dir / "registry/.xlings.json";
        nlohmann::json doc{{"mirror", s::json_file(h.dir / "registry/.mcpp-registry.json").value("mirror", "")}};
        doc["knownProjects"] = {{"/a/private/project", {{"lastSeen", "2026-12-05T00:00:00Z"}}}};
        doc["versions"] = {{"xim:a-payload", {{"versions", {"1.0.0"}}}}};
        s::project(h.dir, {{"registry/.xlings.json", doc.dump(2)}});

        r = h.mcpp({"self", "config"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        for (std::string_view key : {"config ", "mirror ", "index ", "cache.unused_days ", "cache.max_size ", "build.keep_days ", "provider ",
                                     "provider binary ", "provider home ", "upstreams ", "archives ", "provider state "})
            expect(e2e::contains(r.out, std::string(key))) << "no " << key << "line: " << r.out;
        expect(fatal(s::lacks(r.out, "/a/private/project") && s::lacks(r.out, "xim:a-payload") && s::lacks(r.out, "knownProjects")))
            << "the provider's record was shown: " << r.out;
        expect(fatal(r.out.size() < 4096u)) << "the configuration is " << r.out.size() << " bytes: " << r.out;
        expect(fatal(e2e::contains(r.out, record.filename().string() + " (the provider's own record; not shown)"))) << r.out;

        r = h.mcpp({"self", "config", "--format", "json"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto env = s::json(r.out);
        expect(fatal(env.value("kind", "") == "mcpp.config")) << r.out;
        const auto& d = env["data"];
        const auto mirror = d["mirror"].value("value", "");
        expect(fatal(mirror == "CN" || mirror == "GLOBAL")) << r.out;
        expect(fatal(!d["mirror"].value("reason", "").empty())) << r.out;
        expect(fatal(d["indices"].is_array() && !d["indices"].empty() && d["indices"][0].value("name", "") == "mcpplibs")) << r.out;
        expect(fatal(d["retention"].value("cacheUnusedDays", -1) == 30 && d["retention"].value("buildKeepDays", -1) == 3)) << r.out;
        const auto& p = d["provider"];
        expect(fatal(p.value("binaryMode", "") == "bundled" && p.value("borrowed", true) == false)) << r.out;
        expect(fatal(p.value("installed", false) && !p.value("version", "").empty())) << r.out;
        expect(fatal(s::lacks(r.out, "/a/private/project"))) << "the provider's record reached the document: " << r.out;

        r = h.mcpp({"self", "config", "--format", "json", "--mirror", "CN"});
        expect(fatal(r.started && r.status == 2)) << "--format with a change was accepted: " << s::text(r);
    };

    "a home's mirror follows where the user is"_test[s::tz_environment] = [] {
        // Design 2026-11-27 §3.13.2: a home made without --mirror is given CN where the time zone
        // is mainland China's and GLOBAL where another zone states the place; where the zone says
        // nothing (UTC) the locale's region decides. The basis is written beside the value, shown
        // by `self config` and never said while the network is not in the way; a home from before
        // that states `auto` is given the inferred value once.
        struct place { std::string_view tz, lang, mirror, basis; };
        const auto at = [](std::string_view name, std::string_view tz, std::string_view lang) {
            cold_home h;
            h.dir = s::case_dir() / name;
            h.o.env = {{"MCPP_HOME", h.dir.string()}, {"TZ", std::string(tz)}, {"LANG", std::string(lang)},
                       {"LC_ALL", std::nullopt}, {"LC_MESSAGES", std::nullopt}};
            return h;
        };
        for (const auto& [tz, lang, mirror, basis] : {place{"Asia/Shanghai", "en_US.UTF-8", "CN", "time zone Asia/Shanghai"},
                                                      place{"America/New_York", "zh_CN.UTF-8", "GLOBAL", "time zone America/New_York"},
                                                      place{"UTC", "zh_CN.UTF-8", "CN", "region CN (time zone UTC)"},
                                                      place{"UTC", "en_US.UTF-8", "GLOBAL", "region US (time zone UTC)"}}) {
            const auto h = at(std::format("home-{}-{}", tz.substr(tz.find('/') + 1), lang.substr(0, 5)), tz, lang);
            auto r = h.mcpp({"--offline", "self", "init"});
            expect(fatal(r.started && (r.status == 0 || r.status == 1))) << s::text(r);
            expect(fatal(s::json_file(h.dir / "registry/.mcpp-registry.json").value("mirror", "") == mirror))
                << tz << ", " << lang << ": " << h.read("registry/.mcpp-registry.json");
            expect(fatal(h.read("registry/.mcpp-mirror") == std::format("{}: {}\n", mirror, basis))) << h.read("registry/.mcpp-mirror");
            expect(fatal(s::lacks(s::text(r), "self config --mirror"))) << "the choice was advised without a problem: " << s::text(r);
            r = h.mcpp({"self", "config"});
            expect(fatal(e2e::contains(r.out, std::format("mirror              = {} ({})", mirror, basis)))) << s::text(r);
        }
        const auto before = at("home-before", "Asia/Shanghai", "en_US.UTF-8");
        s::project(before.dir, {{"registry/.xlings.json", R"({"index_repos": [], "lang": "en", "mirror": "auto"})"}});
        auto r = before.mcpp({"--offline", "self", "init"});
        expect(fatal(r.started && (r.status == 0 || r.status == 1))) << s::text(r);
        expect(fatal(s::json_file(before.dir / "registry/.xlings.json").value("mirror", "") == "CN")) << before.read("registry/.xlings.json");
        expect(fatal(before.read("registry/.mcpp-mirror") == "CN: time zone Asia/Shanghai; was auto\n")) << before.read("registry/.mcpp-mirror");
    };

    "39 xlings index migration"_test = [] {
        // A home naming the legacy mcpp-index has its config.toml and .xlings.json migrated to
        // mcpplibs by `self config --mirror auto`, and `self config` shows mcpplibs only.
        const auto home = s::case_home(s::home::inherited);
        const s::options o{.where = s::home::inherited};
        s::project(home, {{"config.toml", "[xlings]\nbinary = \"bundled\"\nhome   = \"\"\n\n[index]\ndefault = \"mcpp-index\"\n\n[index.repos.\"mcpp-index\"]\nurl = \"https://github.com/mcpp-community/mcpp-index.git\"\n\n[cache]\nsearch_ttl_seconds = 3600\n\n[build]\ndefault_jobs    = 0\n"},
                          {"registry/.xlings.json", R"({
  "activeSubos": "default",
  "index_repos": [
    {
      "name": "mcpp-index",
      "url": "https://github.com/mcpp-community/mcpp-index.git"
    }
  ],
  "lang": "en",
  "mirror": "GLOBAL",
  "subos": {
    "default": {
      "dir": ""
    }
  }
}
)"}});
        auto r = s::mcpp({"self", "config", "--mirror", "auto"}, s::case_dir(), o);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto cfg = s::read_file(home / "config.toml");
        expect(fatal(e2e::contains(cfg, "default = \"mcpplibs\""))) << "config.toml default index was not migrated: " << cfg;
        expect(fatal(e2e::contains(cfg, "[index.repos.\"mcpplibs\"]"))) << "config.toml repo table was not migrated: " << cfg;
        expect(fatal(s::lacks(cfg, "default = \"mcpp-index\"") && s::lacks(cfg, "[index.repos.\"mcpp-index\"]"))) << "config.toml still contains a legacy index key: " << cfg;
        const auto xj = s::read_file(home / "registry/.xlings.json");
        expect(fatal(e2e::contains(xj, "\"name\": \"mcpplibs\""))) << ".xlings.json repo name was not migrated: " << xj;
        expect(fatal(s::lacks(xj, "\"name\": \"mcpp-index\""))) << ".xlings.json still contains the legacy index name: " << xj;
        r = s::mcpp({"self", "config"}, s::case_dir(), o);
        expect(fatal(e2e::succeeded(r) && e2e::contains(r.out, "index               = mcpplibs "))) << "self config did not show mcpplibs: " << s::text(r);
        expect(fatal(s::lacks(r.out, "mcpp-index "))) << "self config still shows the legacy index: " << r.out;
    };

    "46 self config mirror no bootstrap"_test = [] {
        // On a fresh home, `self config --mirror GLOBAL` states the mirror without making the
        // registry, a bootstrap or a sandbox: the registry is made when an operation first needs
        // it (design 2026-12-18 §5.13), with the mirror stated, so its first fetch goes there. CN
        // round-trips.
        const cold_home h;
        expect(fatal(!fs::exists(h.dir / "registry/.xlings.json"))) << "precondition: registry/.xlings.json already exists";
        auto r = h.mcpp({"self", "config", "--mirror", "GLOBAL"});
        expect(fatal(e2e::succeeded(r))) << "'self config --mirror GLOBAL' exited non-zero on a fresh MCPP_HOME: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "xlings mirror = GLOBAL"))) << s::text(r);
        expect(fatal(s::no_line(s::text(r), "Initialize|Bootstrap|Fetching"))) << "mirror selection attempted a bootstrap: " << s::text(r);
        expect(fatal(!fs::exists(h.dir / "registry/.xlings.json") && !fs::exists(h.dir / "registry/subos/default")))
            << "mirror selection made the registry";
        r = h.mcpp({"self", "config", "--mirror", "CN"});
        expect(fatal(e2e::succeeded(r))) << "switching back to CN failed: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "xlings mirror = CN"))) << s::text(r);
        expect(fatal(e2e::contains(h.read("registry/.mcpp-registry.json"), "\"mirror\": \"CN\"")))
            << "the mirror the registry is to be made with is not recorded: " << h.read("registry/.mcpp-registry.json");
    };

    "88 xlings environment"_test = [] {
        // A project's [xlings] deps and subos and its [xlings.workspace] are declared once in the
        // generated .mcpp/xlings.toml (design 2026-12-18 D24: no envs, no mirror -- the home's
        // applies -- and no .mcpp/.xlings.json), with an advisory naming [xlings.workspace]. The
        // environment the declaration names is there, as a bootstrapped one is.
        s::project app(s::case_dir() / "app", {
            {"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[xlings]\ndeps = [\"ninja@1.12.1\"]\nsubos = \"dev\"\n\n[xlings.workspace]\nninja = \"1.12.1\"\n"},
            {"src/main.cpp", "int main() { return 0; }\n"},
            {".mcpp/.xlings/subos/_/.xlings.json", s::read_file(s::shared_home() / "registry/subos/default/.xlings.json")}});
        auto r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "build errored: " << s::text(r);
        expect(fatal(app.exists(".mcpp/xlings.toml"))) << ".mcpp/xlings.toml was not written";
        expect(fatal(!app.exists(".mcpp/.xlings.json"))) << "the provider's state file was written by mcpp";
        const auto j = app.read(".mcpp/xlings.toml");
        for (std::string_view w : {"[subos]", "name = \"dev\"", "[dependencies]", "ninja = \"1.12.1\""})
            expect(fatal(e2e::contains(j, w))) << "not declared: " << w << "\n" << j;
        expect(fatal(s::lacks(j, "envs") && s::lacks(j, "mirror"))) << "a project states envs or a mirror: " << j;
        expect(fatal(s::count_lines(j, "ninja = ") == 1u)) << "the same statement was declared more than once:\n" << j;
        expect(fatal(e2e::contains(s::text(r), "[xlings.workspace]"))) << "no advisory for [xlings] deps: " << s::text(r);
    };

    "a package the toolchain and the environment name at two versions is said once"_test[s::gcc] = [] {
        // Design 2026-11-27 D8: `[toolchain]` names the compiler of the build and
        // `[xlings.workspace]` a package on the PATH of the programs it starts. The same version, or
        // a prefix of it, says nothing; another version is said once per project, with the key as
        // written. The entry is provided on request, so the case installs no second compiler.
        const auto gcc = s::gcc_version();
        const std::string other = gcc.starts_with("15.") ? "16.1.0" : "15.1.0";
        s::project app(s::case_dir() / "app", {{"src/main.cpp", "int main() { return 0; }\n"}});
        auto manifest = [&](std::string_view version) {
            app.write("mcpp.toml", std::format(
                "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[toolchain]\ndefault = \"gcc@{}\"\n\n"
                "[xlings.workspace]\n\"xim:gcc\" = {{ version = \"{}\", provision = \"on-request\" }}\n", gcc, version));
        };
        manifest(gcc.substr(0, gcc.find('.')));
        auto r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::lacks(s::text(r), "is named twice")) << "a version the toolchain's begins with was said: " << s::text(r);
        manifest(other);
        r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), std::format("gcc is named twice: [toolchain] uses gcc@{}", gcc))
               && e2e::contains(s::text(r), std::format("names \"xim:gcc\" = \"{}\"", other)))
            << "the two versions were not said as written: " << s::text(r);
        app.write("src/main.cpp", "int main() { return 0; }\n// edit\n");
        r = app.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::lacks(s::text(r), "is named twice")) << "the note was said again: " << s::text(r);
    };

    "151 index url artifact migration"_test[s::python3] = [] {
        // A fresh seed names the new index url and its region artifact in both files; an old org
        // url is healed (idempotently, unrelated keys kept); a compact legacy entry is renamed and
        // gains both artifact halves; a flat default artifact becomes the region table; a user's
        // own artifact base is kept as written.
        const cold_home h;
        const std::string new_url = "https://github.com/mcpplibs/mcpp-index.git", old_url = "https://github.com/mcpp-community/mcpp-index.git";
        const std::string art = "https://github.com/xlings-res/mcpp-index", art_cn = "https://gitcode.com/xlings-res/mcpp-index";
        const nlohmann::json region{{"GLOBAL", art}, {"CN", art_cn}};
        const auto cfg = h.dir / "config.toml", xj = h.dir / "registry/.xlings.json";
        const auto heal = [&] {
            auto r = h.mcpp({"self", "config", "--mirror", "auto"});
            expect(fatal(e2e::succeeded(r))) << s::text(r);
        };
        heal();
        // A registry not made yet is stated in mcpp's record; it is made by the first operation
        // that needs it (design 2026-12-18 §5.13).
        const auto record = h.dir / "registry/.mcpp-registry.json";
        nlohmann::json seeded;
        for (const auto& r : s::json_file(record)["indexes"])
            if (r["name"] == "mcpplibs") seeded = r;
        expect(fatal(e2e::contains(s::read_file(cfg), std::format("url      = \"{}\"", new_url)))) << "config.toml missing the new url: " << s::read_file(cfg);
        expect(fatal(e2e::contains(s::read_file(cfg), std::format("artifact = {{ GLOBAL = \"{}\", CN = \"{}\" }}", art, art_cn)))) << "config.toml missing the region artifact: " << s::read_file(cfg);
        expect(fatal(seeded.value("url", "") == new_url)) << "the record misses the new url: " << s::read_file(record);
        expect(fatal(seeded.value("artifact", nlohmann::json{}) == region)) << "the record misses the region artifact: " << s::read_file(record);
        expect(fatal(s::lacks(s::read_file(cfg) + s::read_file(record), "mcpp-community/mcpp-index"))) << "the old org URL leaked into a fresh seed";

        s::project(h.dir, {{"config.toml", std::format("[xlings]\nbinary = \"bundled\"\nhome   = \"\"\n\n[index]\ndefault = \"mcpplibs\"\n\n[index.repos.\"mcpplibs\"]\nurl = \"{}\"\n", old_url)},
                           {"registry/.xlings.json", std::format("{{\n  \"index_repos\": [\n    {{ \"name\": \"mcpplibs\", \"url\": \"{}\" }}\n  ],\n  \"subos\": \"default\",\n  \"lang\": \"en\",\n  \"mirror\": \"auto\"\n}}\n", old_url)}});
        heal();
        expect(fatal(e2e::contains(s::read_file(cfg), std::format("url = \"{}\"", new_url)))) << "config.toml url not healed: " << s::read_file(cfg);
        auto e = mcpplibs_entry(xj);
        expect(fatal(e.value("url", "") == new_url && e.value("artifact", nlohmann::json{}) == region)) << ".xlings.json not healed: " << s::read_file(xj);
        expect(fatal(e2e::contains(s::read_file(xj), "\"lang\": \"en\""))) << "an unrelated .xlings.json key was lost: " << s::read_file(xj);
        expect(fatal(s::lacks(s::read_file(cfg) + s::read_file(xj), "mcpp-community/mcpp-index"))) << "the old org URL survived the heal";
        const auto cfg1 = s::read_file(cfg), xj1 = s::read_file(xj);
        heal();
        expect(fatal(s::read_file(cfg) == cfg1)) << "the config.toml heal is not idempotent";
        expect(fatal(s::read_file(xj) == xj1)) << "the .xlings.json heal is not idempotent";

        s::project(h.dir, {{"registry/.xlings.json", std::format(R"({{"index_repos":[{{"name":"mcpp-index","url":"{}"}}],"mirror":"auto"}})", old_url)}});
        heal();
        (void)mcpplibs_entry(xj);
        expect(fatal(e2e::contains(s::read_file(xj), "xlings-res/mcpp-index"))) << "the compact artifact was not injected: " << s::read_file(xj);
        expect(fatal(e2e::contains(s::read_file(xj), "gitcode.com/xlings-res/mcpp-index"))) << "the compact artifact has no CN half: " << s::read_file(xj);

        s::project(h.dir, {{"registry/.xlings.json", std::format("{{\n  \"index_repos\": [\n    {{ \"name\": \"mcpplibs\", \"url\": \"{}\", \"artifact\": \"{}\" }}\n  ],\n  \"mirror\": \"CN\"\n}}\n", new_url, art)}});
        heal();
        expect(fatal(mcpplibs_entry(xj).value("artifact", nlohmann::json{}) == region)) << "the flat default artifact was not upgraded: " << s::read_file(xj);
        const auto xj4 = s::read_file(xj);
        heal();
        expect(fatal(s::read_file(xj) == xj4)) << "the region upgrade is not idempotent:\n" << xj4 << "\n---\n" << s::read_file(xj);

        s::project(h.dir, {{"config.toml", std::format("[index]\ndefault = \"mcpplibs\"\n\n[index.repos.\"mcpplibs\"]\nurl = \"{}\"\nartifact = \"https://mirror.example/idx\"\n", new_url)}});
        heal();
        expect(fatal(e2e::contains(s::read_file(xj), "https://mirror.example/idx"))) << "a user artifact base was rewritten: " << s::read_file(xj);
        expect(fatal(s::lacks(s::read_file(xj), "gitcode.com/xlings-res/mcpp-index"))) << "a user artifact base gained a CN half: " << s::read_file(xj);
        expect(fatal(s::lacks(s::read_file(xj), "mcpp-community"))) << "the compact old org URL survived";
    };

    "a registry whose configuration was left empty is stated again"_test = [] {
        // The file that holds the registry's indexes, left empty when the machine stopped or with a slip in one of
        // them: the next operation states them from mcpp's record, keeps the file as it was, and goes on. Before,
        // the first operation that wrote the file wrote its own change alone and the indexes were gone (xlings#797).
        // Offline: what is stated again is here.
        const cold_home h;
        const auto xj = h.dir / "registry/.xlings.json";
        const auto set_mirror = [&](std::string_view mirror) {
            const auto r = h.mcpp({"--offline", "self", "config", "--mirror", std::string(mirror)});
            expect(fatal(e2e::succeeded(r))) << s::text(r);
            expect(fatal(e2e::contains(s::text(r), std::format("xlings mirror = {}", mirror)))) << s::text(r);
            expect(eq(s::json_file(xj).value("mirror", ""), std::string(mirror))) << s::read_file(xj);
        };
        s::project(h.dir, {{"registry/.xlings.json", "{}"}});
        set_mirror("GLOBAL");   // brought forward to the statement: the registry's own indexes
        const auto stated = mcpplibs_entry(xj);
        for (const std::string_view broken : {"", "{\n  \"index_repos\": [\n    { \"name\": \"mcpplibs\", \"url\": oops }\n  ],\n  \"lang\": \"en\"\n}\n"}) {
            for (const auto& copy : s::glob(h.dir / "registry", ".xlings.json.corrupt-*")) fs::remove(copy);
            s::project(h.dir, {{"registry/.xlings.json", std::string(broken)}});
            set_mirror("CN");
            expect(mcpplibs_entry(xj) == stated) << s::read_file(xj);
            expect(broken.empty() || s::json_file(xj).value("lang", "") == "en") << "what could be read was lost: " << s::read_file(xj);
            const auto kept = s::glob(h.dir / "registry", ".xlings.json.corrupt-*");
            expect(fatal(eq(kept.size(), 1u))) << "the file as it was is not kept";
            expect(eq(s::read_file(kept.front()), std::string(broken)));
        }
    };
}};

}  // namespace
