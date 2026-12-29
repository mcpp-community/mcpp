// The two kinds of package as the commands read them (design 2026-12-06 §4.5, §4.6, §4.10): a
// library is spelled `namespace.name` and goes to a dependency table, a tool or runtime of a
// provider is spelled `index:name` and goes to `[xlings.workspace]`. `mcpp search` lists the two
// apart; `mcpp info` is a card graded by what the home holds and fetches one payload only when
// asked (`--fetch`) or when the package's own sheet needs it (`--agent-skill-doc`); offline, a
// whole answer that needs the network is exit 5. `mcpp add` writes either kind, the newest version
// when none is given. A manifest key that is a value and the prefix of another is refused once,
// with the line that quotes it (mcpp#1043); `mcpp publish` refuses a stated sheet the archive does
// not carry. The library is mcpplibs.cmdline, whose 0.4.0 states `agent_skill_doc`; the tool is
// xim:fx.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

constexpr std::string_view kLibrary = "mcpplibs.cmdline";
constexpr std::string_view kTool = "xim:fx";
const s::options offline{.env = {{"MCPP_OFFLINE", "1"}}};

// The record of `mcpp info <name> --format json`.
nlohmann::json info_of(std::string_view name, const fs::path& cwd) {
    auto r = s::mcpp({"info", std::string(name), "--format", "json"}, cwd);
    expect(fatal(e2e::succeeded(r))) << s::text(r);
    const auto d = s::json(r.out);
    expect(fatal(d["kind"] == "mcpp.info")) << r.out;
    return d["data"];
}

// The record of `mcpp search <word> --format json` whose identity is `identity`.
nlohmann::json search_record(std::string_view word, std::string_view identity, const fs::path& cwd) {
    auto r = s::mcpp({"search", std::string(word), "--format", "json"}, cwd);
    expect(fatal(e2e::succeeded(r))) << s::text(r);
    for (auto const& p : s::json(r.out)["data"]["packages"])
        if (p.value("identity", std::string{}) == identity) return p;
    expect(fatal(false)) << "no record of " << identity << " in\n" << r.out;
    return {};
}

}  // namespace

E2E packages{"packages", s::home_fixture, [] {
    "1182 search lists libraries and tools apart, each by the name add takes"_test = [] {
        s::own_home(s::home::inherited);
        const auto here = s::case_dir();
        auto r = s::mcpp({"search", "cmdline"}, here);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.out, "Libraries (")) << r.out;
        expect(e2e::contains(r.out, std::format("\n   {} ", kLibrary))) << r.out;
        expect(e2e::contains(s::text(r), "tip: `mcpp info <name>` shows a package; `mcpp add <name>` adds it")) << s::text(r);
        r = s::mcpp({"search", "fx"}, here);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.out, "Tools and runtimes (")) << r.out;
        expect(e2e::contains(r.out, std::format("\n   {} ", kTool))) << r.out;
        // The envelope carries the same split; `id` keeps its form.
        const auto lib = search_record("cmdline", kLibrary, here);
        expect(lib["kind"] == "package" && lib["id"] == "mcpplibs:cmdline") << lib.dump();
        const auto tool = search_record("fx", kTool, here);
        expect(tool["kind"] == "tool") << tool.dump();
        for (auto const& v : tool["versions"]) expect(v != "latest") << "an alias listed as a version: " << tool.dump();
        r = s::mcpp({"search", "zz-no-package-is-called-this"}, here);
        expect(e2e::succeeded(r) && e2e::contains(s::text(r), "No package matches")) << s::text(r);
    };

    "1183 info is a card of what the home holds, and --fetch fetches the one package"_test = [] {
        s::own_home(s::home::inherited);
        const auto here = s::case_dir();
        auto r = s::mcpp({"info", std::string(kLibrary)}, here);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.out, "versions") && e2e::contains(r.out, std::format("mcpp add {}@", kLibrary))) << r.out;
        expect(e2e::contains(r.err, std::format("tip: `mcpp info {} --fetch` adds ", kLibrary))) << r.err;
        const auto before = info_of(kLibrary, here);
        const auto version = before["version"].get<std::string>();
        const auto payload = s::case_home(s::home::inherited) / "xpkgs" / "mcpplibs-x-cmdline" / version;
        expect(fatal(!fs::exists(payload))) << "the card fetched the payload";

        // Offline, fetching is a refused effect.
        r = s::mcpp({"info", std::string(kLibrary), "--fetch"}, here, offline);
        expect(fatal(e2e::exited(r, 5))) << s::text(r);
        r = s::mcpp({"info", std::string(kLibrary), "--fetch"}, here);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(fs::exists(payload))) << "--fetch did not fetch " << version;
        expect(e2e::contains(r.out, "modules") && e2e::contains(r.out, "mcpplibs.cmdline")) << r.out;
        const auto after = info_of(kLibrary, here);
        expect(after["manifest"]["state"] == "read") << after.dump();
        expect(after["agentSkillDoc"]["stated"] == true && after["agentSkillDoc"]["path"] == "docs/skill.md") << after.dump();
        expect(!after["modules"].empty()) << after.dump();

        // A provider's package: the descriptor's rows, its own index, and no sheet.
        r = s::mcpp({"info", std::string(kTool)}, here);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.out, "tool or runtime")) << r.out;
        expect(std::regex_search(r.out, std::regex(R"(\n   index +xim\n)"))) << r.out;
        r = s::mcpp({"info", std::string(kTool), "--agent-skill-doc"}, here);
        expect(e2e::exited(r, 1) && e2e::contains(r.err, "no sheet")) << s::text(r);
    };

    "1184 a package's own sheet is printed, fetched when the home lacks it"_test = [] {
        s::own_home(s::home::inherited);
        const auto here = s::case_dir();
        // Offline in a home that holds no index, and then none of the package: a whole answer the
        // network would give is a refused effect.
        auto r = s::mcpp({"info", std::string(kLibrary), "--agent-skill-doc"}, here, offline);
        expect(fatal(e2e::exited(r, 5))) << "offline, with no index in the home\n" << s::text(r);
        expect(e2e::contains(r.err, "this home holds no package index")) << r.err;
        expect(fatal(e2e::succeeded(s::mcpp({"search", "cmdline"}, here))));
        r = s::mcpp({"info", std::string(kLibrary), "--agent-skill-doc"}, here, offline);
        expect(fatal(e2e::exited(r, 5))) << "offline, with no version in the home\n" << s::text(r);
        r = s::mcpp({"info", std::string(kLibrary), "--agent-skill-doc"}, here);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(r.out.starts_with(std::format("---\npackage: {} ", kLibrary))) << r.out.substr(0, 200);
        expect(e2e::contains(r.out, "file: docs/skill.md (written by the package's author, not by mcpp)")) << r.out.substr(0, 400);
        expect(!e2e::contains(r.out, "\x1b[")) << "a sheet is text";
        r = s::mcpp({"info", std::string(kLibrary), "--agent-skill-doc", "--lines", "3"}, here);
        expect(e2e::succeeded(r) && e2e::contains(r.out, "lines: 1-3 of")) << s::text(r);
        // The home holds it now: offline prints it.
        r = s::mcpp({"info", std::string(kLibrary), "--agent-skill-doc"}, here, offline);
        expect(e2e::succeeded(r) && e2e::contains(r.out, "file: docs/skill.md")) << s::text(r);
        // `--lines` belongs to the sheet; without it, it is a usage error.
        r = s::mcpp({"info", std::string(kLibrary), "--lines", "3"}, here);
        expect(e2e::exited(r, 2)) << s::text(r);
        // Without a package, the flag is info's own sheet.
        r = s::mcpp({"info", "--agent-skill-doc"}, here, offline);
        expect(e2e::succeeded(r) && r.out.starts_with("# mcpp info\n")) << s::text(r);
    };

    "1185 add writes a tool into the project environment, and a library at its newest version"_test = [] {
        s::own_home(s::home::inherited);
        s::project p(s::case_dir() / "app", {{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n"},
                                             {"src/main.cpp", "int main() { return 0; }\n"}});
        auto r = p.mcpp({"add", std::string(kTool), "--when", "run"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        auto manifest = s::read_file(p.at("mcpp.toml"));
        expect(e2e::contains(manifest, "[xlings.dependencies]\n\"xim:fx\" = { version = \"")
               && e2e::contains(manifest, "when = \"run\" }")) << manifest;
        expect(e2e::contains(r.err, "Added xim:fx")) << r.err;
        r = p.mcpp({"add", std::string(kTool), "--dev"});
        expect(e2e::exited(r, 2) && e2e::contains(r.err, "--when")) << s::text(r);
        r = p.mcpp({"add", std::string(kLibrary), "--when", "run"});
        expect(e2e::exited(r, 2)) << s::text(r);
        const auto newest = info_of(kLibrary, p.dir())["versions"].front().get<std::string>();
        r = p.mcpp({"add", std::string(kLibrary)});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        manifest = s::read_file(p.at("mcpp.toml"));
        expect(e2e::contains(manifest, std::format("{} = \"{}\"", kLibrary, newest))) << manifest;
        expect(e2e::contains(r.err, std::format("✓  Added {}@{} to [dependencies]", kLibrary, newest))) << r.err;
        r = p.mcpp({"remove", std::string(kTool)});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(!e2e::contains(s::read_file(p.at("mcpp.toml")), "xim:fx")) << s::read_file(p.at("mcpp.toml"));
    };

    "1186 a key that is a value and the prefix of another is refused once, with its quoting"_test = [] {
        s::project p(s::case_dir() / "prefix", {{"mcpp.toml", "[package]\nname = \"prefix\"\nversion = \"0.1.0\"\n"
                                                              "[dependencies]\na.b = \"1.0\"\na.b.c = \"2.0\"\na.b.x = \"3.0\"\n"},
                                                {"src/main.cpp", "int main() { return 0; }\n"}});
        auto r = p.mcpp({"build"}, offline);
        expect(fatal(!e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.err, "`a.b` is a value here, and a table for `a.b.c` (line 6) and 1 more key")) << r.err;
        expect(e2e::contains(r.err, "help: quote the shorter key: \"a.b\" = \"1.0\"")) << r.err;
        p.write("mcpp.toml", "[package]\nname = \"prefix\"\nversion = \"0.1.0\"\n[dependencies]\na = \"1.0\"\nb = \"2.0\"\na = \"3.0\"\n");
        r = p.mcpp({"build"}, offline);
        expect(!e2e::succeeded(r) && e2e::contains(r.err, "`a` is defined twice: line 5 and line 7")) << s::text(r);
    };

    "1187 publish refuses a stated sheet the archive does not carry"_test[s::git] = [] {
        s::project p(s::case_dir() / "sheet", {{"mcpp.toml", "[package]\nname = \"sheet\"\nversion = \"0.1.0\"\n"
                                                             "agent_skill_doc = \"docs/skill.md\"\n"
                                                             "[targets.sheet]\nkind = \"lib\"\n"},
                                               {"src/sheet.cppm", "export module sheet;\nexport int answer() { return 42; }\n"}});
        for (auto argv : std::vector<std::vector<std::string>>{
                 {"git", "init", "--quiet"}, {"git", "add", "."},
                 {"git", "-c", "user.name=e2e", "-c", "user.email=e2e@example.invalid", "commit", "--quiet", "-m", "first"}})
            expect(fatal(e2e::succeeded(e2e::run({.argv = std::move(argv), .cwd = p.dir()}))));
        auto r = p.mcpp({"publish", "--dry-run", "--allow-dirty"}, offline);
        expect(fatal(e2e::exited(r, 2))) << s::text(r);
        expect(e2e::contains(r.err, "agent_skill_doc names 'docs/skill.md', and the package has no such file")) << r.err;
        p.write("docs/skill.md", "# sheet\n\nimport sheet;\n");
        r = p.mcpp({"publish", "--dry-run", "--allow-dirty"}, offline);
        expect(e2e::exited(r, 2) && e2e::contains(r.err, "which HEAD does not track")) << s::text(r);
    };
}};
