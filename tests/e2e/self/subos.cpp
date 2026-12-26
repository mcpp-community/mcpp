// A home's SubOS and index tables: a SubOS without its description degrades and says so, a
// missing one fails, the doctor offline initialises nothing, [index.repos.<name>] reaches the
// registry and leaves it with its table, the shell's active SubOS redirects nothing, and a
// registry an earlier release of xlings' library laid out has its names laid out again
// (formerly tests/e2e/221, 237, 604, 681, 686).
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

bool failed(const e2e::outcome& r) { return r.started && r.status != 0; }

std::string entry_url(const fs::path& xj, std::string_view name) {
    for (const auto& r : s::json_file(xj).value("index_repos", nlohmann::json::array()))
        if (r.value("name", "") == name) return r.value("url", "");
    return "absent";
}

void rewrite(const fs::path& file, const std::string& pattern) {
    // Read as text: mcpp writes config.toml with the system's line ends.
    const s::project dir(file.parent_path(), {});
    const auto name = file.filename().string();
    dir.write(name, std::regex_replace(dir.read(name), std::regex{pattern}, "\n"));
}

E2E subos{"subos", s::home_fixture, [] {
    "221 subos without info still builds"_test = [] {
        // A project SubOS that does not describe itself costs at most hermeticity (never "cannot
        // provide a RuntimeBinding"), builds with allow_host_libs and reports the degradation; a
        // SubOS that does not exist fails saying so. A named SubOS is the project's environment,
        // `.mcpp/.xlings/subos/_` (the state of the declaration mcpp generates, design 2026-12-18 §5.7).
        s::project p(s::case_dir() / "proj", {{".mcpp/.xlings/subos/_/.keep", ""}, {"src/main.cpp", "int main() { return 0; }\n"},
                                              {"mcpp.toml", "[package]\nname = \"bare\"\nversion = \"0.1.0\"\n\n[xlings]\nsubos = \"bare\"\n"}});
        p.remove(".mcpp/.xlings/subos/_/.keep");
        auto r = p.mcpp({"build"});
        const auto out = s::text(r);
        expect(fatal(s::lacks(out, "cannot provide a RuntimeBinding"))) << "an undeclared SubOS still invalidates the build: " << out;
        if (r.status != 0) expect(fatal(e2e::contains(out, "hermetic link check failed"))) << "mcpp build exited " << r.status << " for a reason this test does not recognise: " << out;
        p.write("mcpp.toml", "[package]\nname = \"bare\"\nversion = \"0.1.0\"\n\n[xlings]\nsubos = \"bare\"\n\n[build]\nallow_host_libs = true\n");
        r = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(r))) << "even with allow_host_libs, an undeclared SubOS blocks the build: " << s::text(r);
        expect(fatal(e2e::contains(out, "does not describe itself"))) << "the build never reported the degradation: " << out;
        p.write("mcpp.toml", "[package]\nname = \"bare\"\nversion = \"0.1.0\"\n\n[xlings]\nsubos = \"definitely-not-created\"\n");
        fs::remove_all(p.at(".mcpp/.xlings/subos/_"));
        r = p.mcpp({"build"});
        expect(fatal(failed(r))) << "naming a SubOS that does not exist was accepted: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "does not exist"))) << "the missing-SubOS error no longer says what is wrong: " << s::text(r);
    };

    "237 default subos without info"_test[s::elf] = [] {
        // The default SubOS with no description: the build costs at most hermeticity; described
        // (runtime glibc@<v>), the same home builds; `toolchain install` exits 0 undescribed.
        const fs::path real = s::env("MCPP_HOME_REAL").value_or((fs::path(s::env("HOME").value_or("")) / ".mcpp").string());
        const auto home = s::case_dir() / "home";
        fs::create_directories(home / "registry/data");
        fs::create_directories(home / "registry/subos/default");
        if (!fs::is_directory(real / "registry/data/xpkgs")) skip(std::format("no xpkgs payloads to inherit from {}", real.string()));
        fs::create_directory_symlink(real / "registry/data/xpkgs", home / "registry/data/xpkgs");
        // What the provider reads is linked; what it writes is this home's own. A link to the
        // user's `.xlings.json` made it shared state: this home's index directory and store were
        // declared in the user's file, and a case beside this one fetched a package into a store
        // that was gone when it looked ("install path missing after fetch"). The runtime links
        // (abi, abi.gen) and the logs are the user's home's, by its own name.
        for (const auto& d : fs::directory_iterator(real / "registry")) {
            const auto b = d.path().filename().string();
            if (b == "data" || b == "subos" || b == "logs" || b.starts_with("abi") || b.ends_with(".lock")) continue;
            std::error_code ec;
            if (d.is_directory()) fs::create_directory_symlink(d.path(), home / "registry" / b, ec);
            else fs::copy_file(d.path(), home / "registry" / b, ec);
        }
        const s::options o{.env = {{"MCPP_HOME", home.string()}}};
        const auto llvm = s::llvm_version();
        s::project p(s::case_dir() / "proj", {{"mcpp.toml", std::format("[package]\nname    = \"nosubosinfo\"\nversion = \"0.1.0\"\n\n[toolchain]\ndefault = \"gcc@16.1.0\"\nmacos   = \"llvm@{0}\"\nwindows = \"llvm@{0}\"\n", llvm)},
                                              {"src/main.cpp", "int main() { return 0; }\n"}});
        const auto info = home / "registry/subos/default/.xlings.json";
        s::project(info.parent_path(), {{".xlings.json", R"({"workspace":{}})"}});
        auto r = p.mcpp({"build"}, o);
        const auto out = s::text(r);
        expect(fatal(s::lacks(out, "has no RuntimeBinding identity"))) << "an undescribed DEFAULT SubOS still kills the build: " << out;
        if (r.status != 0) expect(fatal(e2e::contains(out, "hermetic link check failed"))) << "mcpp build exited " << r.status << " for a reason this test does not recognise: " << out;

        const auto glibc_dir = home / "registry/data/xpkgs/xim-x-glibc";
        std::string ver;
        try {
            const auto rt = s::json_file(real / "registry/subos/default/.xlings.json")["subos_info"]["runtime"].get<std::string>();
            if (const auto at = rt.find('@'); at != std::string::npos) ver = rt.substr(at + 1);
        } catch (...) {}
        if (ver.empty() || !fs::is_directory(glibc_dir / ver)) {
            // `ls | head -1`: the first name in sorted order.
            std::vector<std::string> names;
            if (fs::is_directory(glibc_dir))
                for (const auto& e : fs::directory_iterator(glibc_dir)) names.push_back(e.path().filename().string());
            std::ranges::sort(names);
            ver = names.empty() ? "" : names.front();
        }
        if (ver.empty()) skip("no glibc payload to bind to");
        s::project(info.parent_path(), {{".xlings.json", nlohmann::json{{"workspace", nlohmann::json::object()}, {"subos_info", {{"schema_version", 1}, {"runtime", "glibc@" + ver}, {"host_glibc", ver}, {"envs", nlohmann::json::object()}}}}.dump()}});
        fs::remove_all(p.at("target"));
        r = p.mcpp({"build"}, o);
        expect(fatal(e2e::succeeded(r))) << "the same home builds nothing even once the SubOS describes itself (runtime glibc@" << ver << "): " << s::text(r);
        s::project(info.parent_path(), {{".xlings.json", R"({"workspace":{}})"}});
        r = s::mcpp({"toolchain", "install", "gcc@16.1.0"}, p.dir(), o);
        expect(fatal(e2e::succeeded(r))) << "`mcpp toolchain install` exited " << r.status << " with an undescribed SubOS: " << s::text(r);
        expect(fatal(s::lacks(s::text(r), "has no RuntimeBinding identity"))) << "the install path still turns an absent description into an error: " << s::text(r);
    };

    "604 offline skips sandbox bootstrap"_test = [] {
        // Offline, `self doctor` on a fresh home creates nothing (no index, no sandbox) and goes
        // on to the build policy; on a bootstrapped home it announces no skipped bootstrap.
        const auto home = s::case_dir() / "home";
        auto r = s::mcpp({"self", "doctor"}, s::case_dir(), {.env = {{"MCPP_HOME", home.string()}, {"MCPP_OFFLINE", "1"}}});
        expect(fatal(!fs::exists(home))) << "an offline diagnostic initialized the home: " << s::text(r);
        expect(fatal(!fs::exists(home / "registry/data/xim-pkgindex"))) << "the package index was cloned under offline mode";
        expect(fatal(!fs::exists(home / "registry/subos/default/.xlings.json"))) << "the sandbox was initialised under offline mode";
        expect(fatal(e2e::contains(s::text(r), "Checking build policy"))) << "the doctor stopped at the registry check: " << s::text(r);
        r = s::mcpp({"self", "doctor"}, s::case_dir(), {.env = {{"MCPP_OFFLINE", "1"}}});
        expect(fatal(s::lacks(s::text(r), "Skipping sandbox bootstrap"))) << "a bootstrapped home announced a skip: " << s::text(r);
    };

    "681 index tables reach the registry"_test[s::fresh_sandbox] = [] {
        // What config.toml states reaches the registry, the registry being mcpp's alone (design
        // 2026-12-18 D24): a change of configuration makes no registry, and the registry made
        // later takes the statement; [index.repos.xim] reaches .xlings.json, said in one line, and
        // a run that changes nothing writes nothing; a table that leaves takes its entry with it;
        // [index.repos.mcpplibs] replaces the default entry's url, and leaving restores it. The
        // registry is made before the xim table redirects its index to an empty checkout.
        const auto tmp = s::case_dir();
        const auto home = tmp / "mcpp-home";
        const auto cfg = home / "config.toml", xj = home / "registry/.xlings.json", rec = home / "registry/.mcpp-index-overrides.json";
        const auto checkout = tmp / "xim-checkout";
        fs::create_directories(checkout);
        const s::options o{.env = {{"MCPP_HOME", home.string()}}};
        const auto config = [&] { return s::text(s::mcpp({"self", "config", "--mirror", "auto"}, tmp, o)); };
        const auto append = [&](const std::string& text) { s::project(home, {{"config.toml", s::read_file(cfg) + text}}); };
        (void)config();
        expect(fatal(!fs::exists(xj))) << "A: a change of configuration made the registry";
        auto r = s::mcpp({"self", "init"}, tmp, o);
        expect(fatal(e2e::succeeded(r) && fs::exists(xj))) << "A: the registry was not made: " << s::text(r);
        expect(fatal(entry_url(xj, "mcpplibs") != "absent")) << "A: the registry did not take the statement: " << s::read_file(xj);
        append(std::format("\n[index.repos.xim]\nurl = \"{}\"\n", checkout.generic_string()));
        auto log = config();
        expect(fatal(entry_url(xj, "xim") == checkout.generic_string())) << "B: the table did not reach .xlings.json: " << s::read_file(xj) << log;
        expect(fatal(e2e::contains(log, std::format("xim -> {} ([index.repos.xim] in config.toml)", checkout.generic_string())))) << "B: no line names the change: " << log;
        expect(fatal(fs::exists(rec))) << "B: the change was not recorded";
        // Data of the index as it was stated before are named as such.
        const bool held = fs::exists(home / "registry/data/xim-pkgindex/pkgs");
        expect(fatal(log.contains("in config.toml), read from the next `mcpp index update` on") == held))
            << "B: the home " << (held ? "holds" : "does not hold") << " data of the source before: " << log;
        const auto before = s::read_file(xj);
        log = config();
        expect(fatal(s::read_file(xj) == before)) << "C: a second run changed .xlings.json: " << s::read_file(xj);
        expect(fatal(s::lacks(log, "xim -> "))) << "C: a second run printed the index line again: " << log;
        const std::string xim_table = R"(\n\[index\.repos\.xim\]\nurl = "[^"]*"\n)";
        rewrite(cfg, xim_table);
        log = config();
        expect(fatal(entry_url(xj, "xim") == "absent")) << "D: removing the table left the entry: " << s::read_file(xj) << log;
        expect(fatal(e2e::contains(log, "xim is no longer redirected"))) << "D: no line names the table that left: " << log;
        const auto stated = s::read_file(xj);
        expect(fatal(s::has_line(s::read_file(cfg), R"(^\[index\.repos\."mcpplibs"\])"))) << "E: config.toml was not seeded with the mcpplibs table: " << s::read_file(cfg);
        rewrite(cfg, R"(\n\[index\.repos\."mcpplibs"\]\n(?:[^\[\n][^\n]*\n)*)");
        const auto mirror = tmp / "mcpplibs-checkout";
        fs::create_directories(mirror);
        append(std::format("\n[index.repos.mcpplibs]\nurl = \"{}\"\n", mirror.generic_string()));
        log = config();
        expect(fatal(entry_url(xj, "mcpplibs") == mirror.generic_string())) << "E: the table did not replace the default entry: " << s::read_file(xj) << log;
        expect(fatal(e2e::contains(log, std::format("mcpplibs -> {} ([index.repos.mcpplibs] in config.toml)", mirror.generic_string())))) << "E: no line names the change: " << log;
        expect(fatal(fs::exists(rec))) << "E: the change was not recorded";
        rewrite(cfg, R"(\n\[index\.repos\.mcpplibs\]\nurl = "[^"]*"\n)");
        log = config();
        expect(fatal(s::json_file(xj) == nlohmann::json::parse(stated))) << "E: removing the table did not restore the entry it replaced: " << s::read_file(xj) << log;
        expect(fatal(e2e::contains(log, "mcpplibs is no longer redirected"))) << "E: no line names the table that left: " << log;
    };

    "686 an activated xlings subos does not redirect the registry"_test[s::fresh_sandbox] = [] {
        // `self init` under XLINGS_ACTIVE_SUBOS initialises subos/default with its tools and
        // never acts on the shell's SubOS; the registry's entry is the pinned okrun (design
        // 2026-12-18 D3): a tool's name is a link to it with its launch record beside it, and the
        // registry holds no xlings program.
        const auto home = s::case_dir() / "mcpp-home";
        constexpr std::string_view shell_subos = "mcpp-e2e-shell-subos";
        auto r = s::mcpp({"self", "init"}, s::case_dir(), {.env = {{"MCPP_HOME", home.string()}, {"XLINGS_ACTIVE_SUBOS", std::string(shell_subos)}}});
        const auto subos = home / "registry/subos";
        expect(fatal(fs::is_directory(subos / "default"))) << "the registry was not initialised: " << s::text(r);
        expect(fatal(!fs::exists(subos / shell_subos))) << "A: the registry acted on the shell's SubOS: " << s::text(r);
        std::vector<std::string> tools;
        if (fs::is_directory(subos / "default/bin"))
            for (const auto& e : fs::directory_iterator(subos / "default/bin")) {
                auto n = e.path().filename().string();
                std::string lower = n;
                for (auto& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (!lower.starts_with("xlings") && !lower.ends_with(".okrun")) tools.push_back(n);
            }
        expect(fatal(!tools.empty())) << "B: the bootstrap placed no tool in subos/default/bin: " << s::text(r);
        const auto ninja = subos / "default/bin" / s::exe("ninja");
        expect(fatal(fs::exists(subos / "default/bin/ninja.okrun"))) << "C: the tool's name has no launch record";
        auto v = s::run(ninja, {"--version"}, s::case_dir());
        expect(fatal(v.started && v.status == 0 && e2e::contains(v.out, "1.13"))) << "C: the name did not start ninja through the entry: " << v.out << v.err;
        expect(fatal(!fs::exists(home / "registry/bin" / s::exe("xlings")))) << "D: the registry holds an xlings program";
    };

    "a registry an earlier release of xlings' library laid out has its names laid out again"_test[s::fresh_sandbox] = [] {
        // The registry's record states which release of the linked library laid its names out
        // (design 2026-12-21 §5.8). A run whose record is current lays nothing out; a record from
        // an earlier release has the names laid out again, and a name left on another version of
        // the entry's package the registry holds starts the entry afterwards.
        const auto home = s::case_dir() / "mcpp-home";
        auto init = [&] { return s::mcpp({"self", "init"}, s::case_dir(), {.env = {{"MCPP_HOME", home.string()}}}); };
        auto r = init();
        const auto registry = home / "registry";
        const auto record = registry / ".mcpp-registry.json";
        expect(fatal(fs::exists(record))) << "the registry was not initialised: " << s::text(r);
        auto stated = s::json_file(record);
        const fs::path entry = stated.value("runner", "");
        expect(fatal(fs::is_regular_file(entry))) << "the record names no entry: " << s::read_file(record);
        const auto laid = stated.value("layout", "");
        expect(fatal(!laid.empty())) << "A: the record does not state the release that laid the names out: " << s::read_file(record);
        // Another version of the entry's package, its program one byte longer, so that a copy of it
        // is told from a copy of the entry where the system makes no link.
        const auto store = registry / "data/xpkgs";
        const auto rel = entry.lexically_relative(store);
        const std::vector<fs::path> parts(rel.begin(), rel.end());
        expect(fatal(parts.size() >= 3u && parts.front() != "..")) << "the entry is not in the registry's store: " << entry;
        fs::copy(store / parts[0] / parts[1], store / parts[0] / "0.0.1", fs::copy_options::recursive);
        auto former = store / parts[0] / "0.0.1";
        for (std::size_t i = 2; i < parts.size(); ++i) former /= parts[i];
        std::ofstream(former, std::ios::binary | std::ios::app) << '\n';
        const auto name = registry / "subos/default/bin" / s::exe("ninja");
        auto point_at = [&](const fs::path& target) {
            std::error_code ec;
            fs::remove(name, ec);
            fs::create_symlink(target, name, ec);
            if (ec) fs::copy_file(target, name, ec);
            return !ec;
        };
        expect(fatal(point_at(former))) << "the name could not be pointed at another version";
        r = init();
        expect(fatal(s::read_file(name) == s::read_file(former))) << "B: a run whose record is current laid the names out again: " << s::text(r);
        stated["layout"] = "2026.1.1.1";
        std::ofstream(record, std::ios::binary) << stated.dump(2) << '\n';
        r = init();
        expect(fatal(s::read_file(name) == s::read_file(entry))) << "C: the name was left on another version of the entry: " << s::text(r);
        expect(fatal(s::json_file(record).value("layout", "") == laid)) << "C: the record does not state this release: " << s::read_file(record);
        auto v = s::run(name, {"--version"}, s::case_dir());
        expect(fatal(v.started && v.status == 0 && e2e::contains(v.out, "1.13"))) << "C: the name does not start ninja through the entry: " << v.out << v.err;
    };
}};

}  // namespace
