// Homes and their tools: a home selection remembered once, the doctor's bounded resource checks
// without a bootstrap, a fresh home at a spaced or non-ASCII path, and the entry a registry keeps
// while the pinned one is not to be had (formerly tests/e2e/919, 920,
// 932; 919's and 920's checks were tests/e2e/_home_selection.py and _doctor_network.py). 687, the
// vendored xlings, is retired with it (design 2026-12-18 D4): self/provider states what replaced it.
import std;
import mcpplibs.mtest;
import mcpplibs.os.fs;
import mcpp.test.support;

using namespace mcpplibs::mtest;
using os_lock = mcpplibs::os::fs::lock;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

using env_list = std::vector<std::pair<std::string, std::optional<std::string>>>;

fs::path resolved(const fs::path& p) { return fs::weakly_canonical(p); }

// Every path under `root` with its bytes (a directory: nothing), to compare a home before and after.
std::map<std::string, std::optional<std::string>> snapshot(const fs::path& root) {
    std::map<std::string, std::optional<std::string>> out;
    for (const auto& rel : s::listing(root))
        out[rel] = fs::is_regular_file(root / rel) ? std::optional{s::read_file(root / rel)} : std::nullopt;
    return out;
}

// A release of okrun as an index's descriptor lists it.
std::string row(std::string_view version) {
    return std::format("[\"{}\"] = {{ url = \"u\", sha256 = \"h\" }}, ", version);
}

// A home whose registry has the okrun `version` for its entry, and whose index lists `releases` of it. No
// network: the archives of an empty directory are the only source.
struct registry_with_entry {
    fs::path home, entry;

    registry_with_entry(const fs::path& at, std::string_view version, std::string_view releases)
        : home(at), entry(at / "registry/data/xpkgs/xim-x-okrun" / version / "bin/okrun") {
        const s::project files(home, {
            {std::format("registry/data/xpkgs/xim-x-okrun/{}/bin/okrun", version), "#!/bin/sh\nexit 0\n"},
            {"registry/data/xim-pkgindex/pkgs/o/okrun.lua", std::format("package = {{ spec = \"1\", name = \"okrun\", xpm = {{ linux = {{ {} }} }} }}\n", releases)},
            {"registry/.mcpp-registry.json", std::format("{{\"runner\": \"{}\", \"layout\": \"2026.12.22.1\"}}\n", entry.generic_string())},
            {"archives/none", ""}});
        fs::permissions(entry, fs::perms::owner_all);
    }
    s::options options() const {
        return {.env = {{"MCPP_HOME", home.string()}, {"MCPP_XLINGS_PROVIDER", "builtin"}, {"MCPP_OFFLINE", "1"},
                        {"MCPP_ARCHIVES", (home / "archives").string()}, {"XLINGS_HOME", std::nullopt}}};
    }
    std::string stated() const { return s::read_file(home / "registry/.mcpp-registry.json"); }
};

E2E homes{"homes", s::home_fixture, [] {
    "919 a home selection is remembered once"_test[s::python3] = [] {
        // Real CLI processes: a relative, spaced, Unicode home selected with --force persists and
        // is read through one hop; a locator in the destination and a broken one are handled;
        // a mirror change needs no network; a portable installation owns its locator; concurrent
        // writers publish whole; a failed publication keeps the previous pointer; a bare --force
        // rebuilds the target and keeps the origin.
        const auto root = resolved(s::case_dir());
        const auto original = root / fs::path(u8"original home कखग");
        const auto target = root / fs::path(u8"selected home 日本語 \U0001f642");
        const auto third = root / "third";
        s::project(original, {{"config.toml", "# Existing home\n"}});
        const auto user = root / "unselected user";
        const auto user_locator = user / ".mcpp/home.toml";
        s::project(user / ".mcpp", {{"home.toml", "home = [\n"}});
        env_list env{{"MCPP_HOME", original.string()}, {"MCPP_OFFLINE", "1"}, {"HOME", user.string()}, {"USERPROFILE", user.string()}};
        const auto run = [&](std::vector<std::string> args, std::optional<int> expected = std::nullopt, bool offline = true) {
            auto e = env;
            if (!offline) e.emplace_back("MCPP_OFFLINE", std::nullopt);
            const auto what = args[0] + (args.size() > 1 ? " " + args[1] : "");
            auto p = s::mcpp(std::move(args), root, {.env = std::move(e), .timeout = std::chrono::seconds{15}});
            if (expected) expect(fatal(p.started && p.status == *expected)) << what << ": exit " << p.status << ", expected " << *expected << "\n" << p.out << p.err;
            return p;
        };
        const auto home_of = [&] { return s::json(run({"self", "env", "--format", "json"}, 0).out)["data"]; };
        const auto as_path = [](const nlohmann::json& v) { return resolved(fs::path(v.get<std::string>())); };

        const auto relative_target = target.lexically_relative(root).string();
        auto p = run({"self", "init", "--home", relative_target}, 1);
        expect(fatal(e2e::contains(p.err, "--force") && !fs::exists(target))) << p.out << p.err;
        p = run({"self", "init", "--force", "--home", relative_target});
        expect(fatal(p.status == 0 || p.status == 1)) << p.out << p.err;
        expect(fatal(fs::is_regular_file(target / "config.toml"))) << p.out << p.err;
        expect(fatal(fs::is_regular_file(original / "config.toml") && fs::is_regular_file(original / "home.toml"))) << "the origin lost its config or has no locator";
        auto data = home_of();
        expect(fatal(as_path(data["mcppHome"]) == target && as_path(data["originalHome"]) == original)) << data.dump();

        s::project(target, {{"home.toml", "home = " + nlohmann::json(third.generic_string()).dump() + "\n"}});
        data = home_of();
        expect(fatal(as_path(data["mcppHome"]) == target)) << "a locator in the destination was followed: " << data.dump();
        expect(fatal(!fs::exists(third))) << "the destination's locator target was made";
        const auto sentinel = target / "registry/retain-sentinel";
        s::project(target / "registry", {{"retain-sentinel", "keep"}});
        (void)run({"self", "init", "--force", "--home", target.string()});
        expect(fatal(fs::is_regular_file(sentinel))) << "an explicit force-home deleted existing data";

        for (std::string_view v : {"HTTPS_PROXY", "HTTP_PROXY", "ALL_PROXY"}) env.emplace_back(v, "http://127.0.0.1:9");
        env.emplace_back("NO_PROXY", "");
        p = run({"self", "config", "--mirror", "auto"}, 0, false);
        for (std::string_view w : {"Initialize", "Bootstrap", "Fetching"}) expect(fatal(s::lacks(p.err, w))) << p.err;
        // `auto` writes the region mcpp infers (design 2026-11-27 §3.13.2, item 7), never `auto`.
        // The registry is made when an operation first needs it; mcpp's record holds the mirror.
        const auto inferred = s::json_file(target / "registry/.mcpp-registry.json").value("mirror", "");
        expect(fatal(inferred == "CN" || inferred == "GLOBAL")) << s::read_file(target / "registry/.mcpp-registry.json");
        expect(fatal(fs::is_regular_file(sentinel))) << "the mirror change removed the sentinel";

        s::project(original, {{"home.toml", "home = [\n"}});
        p = run({"self", "env", "--format", "json"}, 4);
        expect(fatal(e2e::contains(p.err, "locator") && s::lacks(p.err, "internal:"))) << p.err;
        (void)run({"self", "init", "--force", "--home", target.string()});
        expect(fatal(fs::is_regular_file(sentinel))) << "a repair removed the sentinel";
        expect(fatal(as_path(home_of()["mcppHome"]) == target)) << "the repaired locator does not select the target";
        (void)run({"self", "init", "--force", "--home", original.string()});
        expect(fatal(!fs::exists(original / "home.toml") && fs::is_regular_file(sentinel))) << "selecting the origin kept its locator or lost the sentinel";
        expect(fatal(as_path(home_of()["mcppHome"]) == original)) << "the origin is not selected";

        const auto portable = root / "portable";
        const auto portable_bin = portable / "bin" / fs::path(s::mcpp_path()).filename();
        fs::create_directories(portable_bin.parent_path());
        fs::copy_file(s::mcpp_path(), portable_bin, fs::copy_options::overwrite_existing);
        s::project(portable, {{"home.toml", "home = \"" + target.generic_string() + "\"\n"}});
        auto penv = env;
        penv.emplace_back("MCPP_HOME", std::nullopt);
        auto pp = e2e::run({.argv = {portable_bin.string(), "self", "env", "--format", "json"}, .cwd = root, .env = penv, .timeout = std::chrono::seconds{15}});
        expect(fatal(pp.started && pp.status == 0)) << pp.status << pp.out << pp.err;
        data = s::json(pp.out)["data"];
        expect(fatal(as_path(data["originalHome"]) == resolved(portable) && as_path(data["mcppHome"]) == target)) << data.dump();
        expect(fatal(s::read_file(user_locator) == "home = [\n")) << "the user's locator was written";

        std::vector<fs::path> raced;
        for (int i = 0; i < 4; ++i) raced.push_back(root / ("concurrent home " + std::to_string(i)));
        {
            // Sessions, not processes held by their ids: the writers run at once on every system.
            std::vector<e2e::session> writers;
            for (const auto& d : raced)
                writers.push_back(e2e::session::start({.argv = {s::mcpp_path(), "self", "init", "--force", "--home", d.string()}, .cwd = root, .env = env}));
            for (int i = 0; i < 4; ++i) {
                const auto h = as_path(home_of()["mcppHome"]);
                expect(fatal(h == original || std::ranges::contains(raced, h))) << "a reader saw " << h;
            }
            for (auto& w : writers) {
                const auto r = w.finish(std::chrono::seconds{15});
                expect(fatal(r.started && !r.timed_out && (r.status == 0 || r.status == 1))) << "a writer exited " << r.status << ": " << s::text(r);
            }
        }
        expect(fatal(std::ranges::contains(raced, as_path(home_of()["mcppHome"])))) << "the last selection is none of the writers'";
        expect(fatal(fs::is_regular_file(sentinel) && fs::is_regular_file(original / "config.toml"))) << "the race removed data";
        expect(fatal(s::glob(original, "home.toml.*.tmp").empty())) << "a normal writer left a staged locator";

        const auto locator = original / "home.toml";
        const auto before = s::read_file(locator);
        const auto blocked = root / "blocked publication";
        if (s::on_windows()) {
            // A program that has the file open refuses its replacement; a read-only file is replaced, as elsewhere.
            const std::ifstream held(locator);
            p = run({"self", "init", "--force", "--home", blocked.string()}, 1);
            expect(fatal(s::read_file(locator) == before)) << p.out << p.err;
        } else {
            const auto mode = fs::status(original).permissions();
            fs::permissions(original, fs::perms::owner_read | fs::perms::owner_exec, fs::perm_options::replace);
            std::ofstream control(original / "write-fault-control");
            const bool denied = !control;
            control.close();
            if (denied) {
                p = run({"self", "init", "--force", "--home", blocked.string()}, 1);
                fs::permissions(original, mode, fs::perm_options::replace);
                expect(fatal(s::read_file(locator) == before)) << p.out << p.err;
            } else {
                // This account bypasses directory write permissions: no POSIX write-fault proof.
                fs::remove(original / "write-fault-control");
                fs::permissions(original, mode, fs::perm_options::replace);
            }
        }
        expect(fatal(s::glob(original, "home.toml.*.tmp").empty())) << "a failed publication left a staged locator";

        (void)run({"self", "init", "--force", "--home", target.string()});
        s::project(original / "registry", {{"retained-old-data", "keep"}});
        std::vector<fs::path> markers;
        for (std::string_view name : {"registry", "cache", "build-cache", "bmi"}) {
            s::project(target / name, {{"bare-force-marker", "derived"}});
            markers.push_back(target / name / "bare-force-marker");
        }
        p = run({"self", "init", "--force"});
        expect(fatal(p.status == 0 || p.status == 1)) << p.out << p.err;
        expect(fatal(e2e::contains(p.err, "--force rebuilds") && e2e::contains(p.err, target.filename().string()))) << p.err;
        for (const auto& m : markers) expect(fatal(!fs::exists(m))) << "a bare --force kept " << m;
        expect(fatal(s::read_file(original / "registry/retained-old-data") == "keep" && fs::is_regular_file(locator))) << "a bare --force touched the origin";
        expect(fatal(as_path(home_of()["mcppHome"]) == target)) << "a bare --force changed the selection";
    };

    "920 the doctor checks resources without bootstrap"_test[s::python3] = [] {
        // `self doctor` asks each index's sources through the provider's bounded probe (the
        // libxlings mcpp links) and names a reachable one, an HTTP refusal and a TLS refusal within
        // 7 s: exit 1, the rows, the build policy, and nothing in the home changed. Offline it
        // skips the resources, makes no request and bootstraps nothing.
        std::atomic<int> requests{0}, client_hellos{0};
        s::local_server http([&](s::connection& c) {
            const auto head = c.receive_until("\r\n\r\n");
            if (head.empty()) return;
            ++requests;
            const auto path = head.substr(head.find(' ') + 1, head.find(' ', head.find(' ') + 1) - head.find(' ') - 1);
            const std::string body = R"({"indexes":{}})";
            const int code = path.starts_with("/denied") ? 403 : path.starts_with("/cn/") ? 404 : 200;
            const auto reason = code == 403 ? "Forbidden" : code == 404 ? "Not Found" : "OK";
            if (!c.send(std::format("HTTP/1.0 {} {}\r\nContent-Length: {}\r\n\r\n", code, reason, body.size()))) return;
            (void)c.send(body);
        });
        s::local_server tls([&](s::connection& c) {
            const auto hello = c.receive(1024, std::chrono::seconds{2});
            if (!hello.empty() && static_cast<unsigned char>(hello[0]) == 0x16) ++client_hellos;
            (void)c.send(std::string("\x15\x03\x03\x00\x02\x02\x28", 7));  // fatal handshake_failure
        });

        const auto root = s::case_dir();
        const auto home = root / "home", registry = home / "registry";
        const auto base = std::format("http://127.0.0.1:{}", http.port());
        s::project(home, {{"config.toml", "[xlings]\nprovider = \"builtin\"\n"},
                          {"registry/.xlings.json", nlohmann::json{{"mirror", "auto"}, {"index_repos", {
                              {{"name", "corp"}, {"url", base + "/corp.git"}, {"artifact", {{"GLOBAL", base + "/global"}, {"CN", base + "/cn"}}}},
                              {{"name", "edge"}, {"url", base + "/edge.git"},
                               {"artifact", {{"GLOBAL", base + "/denied"}, {"CN", std::format("https://127.0.0.1:{}/resource", tls.port())}}}}}}}.dump()}});
        env_list env{{"MCPP_HOME", home.string()}, {"XLINGS_INDEX_BASE_URL", base + "/official"}, {"MCPP_OFFLINE", "0"}};
        for (std::string_view v : {"HTTPS_PROXY", "https_proxy", "HTTP_PROXY", "http_proxy", "ALL_PROXY", "all_proxy"}) env.emplace_back(v, "");
        env.emplace_back("NO_PROXY", "*");
        env.emplace_back("no_proxy", "*");
        const auto before = snapshot(home);
        const int before_doctor = requests.load();
        const auto started = std::chrono::steady_clock::now();
        auto online = e2e::run({.argv = {s::mcpp_path(), "self", "doctor", "--verbose"}, .cwd = root, .env = env, .timeout = std::chrono::seconds{8}});
        expect(fatal(std::chrono::steady_clock::now() - started < std::chrono::seconds{7})) << online.err;
        expect(fatal(online.started && online.status == 1)) << online.status << online.out << online.err;
        // Design 2026-11-27 §3.13.2: one warning with the sources reached of those checked and the
        // advice; each source is in --verbose.
        expect(fatal(e2e::contains(online.err, "corp GLOBAL") && e2e::contains(online.err, ": reachable"))) << online.err;
        expect(fatal(e2e::contains(online.err, "corp CN") && e2e::contains(online.err, ": http"))) << online.err;
        expect(fatal(s::has_line(online.err, "edge GLOBAL.*: http"))) << online.err;
        expect(fatal(s::has_line(online.err, "edge CN.*: (tls|connect)"))) << online.err;
        expect(fatal(client_hellos.load() >= 1)) << "the TLS probe never reached the handshake oracle";
        expect(fatal(e2e::contains(online.err, "the network check reached ") && e2e::contains(online.err, "mcpp self config --mirror <CN|GLOBAL>")))
            << online.err;
        expect(fatal(e2e::contains(online.err, "Checking build policy"))) << online.err;
        expect(fatal(snapshot(home) == before)) << "the online doctor changed the home";
        const int after_doctor = requests.load();
        expect(fatal(after_doctor - before_doctor >= 3)) << "the doctor never reached the resource server";
        env.emplace_back("MCPP_OFFLINE", "1");
        auto offline = e2e::run({.argv = {s::mcpp_path(), "self", "doctor"}, .cwd = root, .env = env, .timeout = std::chrono::seconds{8}});
        expect(fatal(offline.started && offline.status == 0)) << offline.status << offline.out << offline.err;
        expect(fatal(e2e::contains(offline.err, "Skipped (offline mode)"))) << offline.err;
        expect(fatal(requests.load() == after_doctor)) << "the offline doctor made a resource request";
        expect(fatal(snapshot(home) == before)) << "the offline doctor changed the home";
        expect(fatal(!fs::exists(registry / "subos"))) << "the doctor bootstrapped the provider";
    };

    "932 a fresh home with a space and non ascii builds"_test[s::gcc][s::unix_shell][s::fresh_sandbox] = [] {
        // A fresh home at a spaced path initialises and builds and runs the default project; at a
        // non-ASCII path it builds too, or is refused naming gcc's module mapper.
        const auto work = s::case_dir();
        const auto run_in = [&](const fs::path& home) {
            fs::create_directories(home);
            const s::options o{.env = {{"NO_COLOR", "1"}, {"MCPP_HOME", home.string()}}};
            auto r = s::mcpp({"self", "init"}, work, o);
            expect(fatal(e2e::succeeded(r))) << "self init in " << home << " failed: " << s::text(r);
            return o;
        };
        auto o = run_in(work / "mc probe/home");
        auto r = s::mcpp({"new", "app"}, work, o);
        expect(fatal(e2e::succeeded(r))) << "mcpp new failed: " << s::text(r);
        r = s::mcpp({"run"}, work / "app", o);
        expect(fatal(e2e::succeeded(r))) << "the default build in a spaced home failed: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "Hello"))) << "the program did not run: " << s::text(r);
        o = run_in(work / fs::path(u8"mc probe/家"));
        fs::remove_all(work / "app/target");
        r = s::mcpp({"run"}, work / "app", o);
        if (e2e::succeeded(r))
            expect(fatal(e2e::contains(s::text(r), "Hello"))) << "the program did not run: " << s::text(r);
        else
            expect(fatal(e2e::contains(s::text(r), "gcc's module mapper cannot carry a path outside ASCII"))) << "the non-ASCII home failed without naming the cause: " << s::text(r);
    };
    "1124 a registry keeps its entry while the pinned one is not to be had"_test[s::unix_shell] = [] {
        // After an upgrade the pinned okrun is newer than the home's index. The registry's entry is a
        // program that runs, so it stays, nothing is said of it, and no index is fetched for it. A
        // registry without an entry reports it on every run.
        const auto work = s::case_dir();
        const registry_with_entry had(work / "home", "0.0.1", row("0.0.1"));
        const s::project app(work / "app", {{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n"}, {"src/main.cpp", "int main() { return 0; }\n"}});
        for (int run = 0; run < 2; ++run) {
            auto r = app.mcpp({"build"}, had.options());
            expect(fatal(s::lacks(s::text(r), "okrun"))) << "run " << run << ": " << s::text(r);
            expect(fatal(e2e::contains(had.stated(), had.entry.generic_string()))) << "the registry lost its entry: " << had.stated();
        }
        fs::remove_all(had.entry.parent_path().parent_path());
        auto r = app.mcpp({"build"}, had.options());
        expect(e2e::contains(s::text(r), "the entry of mcpp's registry, could not be installed")) << s::text(r);
    };
    "a registry goes on with an okrun at or above the floor"_test[s::unix_shell] = [] {
        // The built-in data state the okrun a registry is given and the oldest one it goes on with. The
        // index lists every release, so the one it is given is to be had: a registry whose entry is
        // below the floor asks for it, and one whose entry is above it asks for nothing.
        const auto work = s::case_dir();
        std::string every;
        constexpr int minors = 100, patches = 32;
        for (int release = 0; release < minors * patches; ++release)
            every += row(std::format("0.{}.{}", release / patches, release % patches));
        const s::project app(work / "app", {{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n"}, {"src/main.cpp", "int main() { return 0; }\n"}});
        const auto asked = [&](std::string_view version) {
            const registry_with_entry had(work / version, version, every);
            const auto r = app.mcpp({"build"}, had.options());
            expect(s::lacks(s::text(r), "ninja missing")) << "a build was refused for a program it does not run: " << s::text(r);
            expect(fatal(e2e::contains(had.stated(), had.entry.generic_string()))) << version << ": the registry lost its entry: " << had.stated() << s::text(r);
            return fs::exists(had.entry.parent_path().parent_path().parent_path() / ".pinned-attempt");
        };
        expect(asked("0.0.1")) << "an entry below the floor is not replaced";
        expect(!asked("0.99.0")) << "an okrun was asked for though the entry serves";
    };
    "a build with nothing to install waits for no other command of the home"_test[s::gcc] = [] {
        // mcpp#1130: this program holds the turn of the installs and the registry's own lock, as an install does
        // for as long as it downloads. What a project needs is there: its builds, planned in full or replayed,
        // its tests and its runs end, though they may not wait.
        const s::project app(s::case_dir() / "app", {{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[toolchain]\nlinux = \"gcc@16.1.0\"\n"},
                                                     {"src/main.cpp", "int main() { return 0; }\n"},
                                                     {"tests/one.cpp", "int main() { return 0; }\n"}});
        for (const auto* command : {"build", "test"})
            expect(fatal(e2e::succeeded(app.mcpp({command})))) << command << " does not succeed before anything is held";
        std::vector<std::pair<std::string, e2e::outcome>> ran;
        const auto registry = s::shared_home() / "registry";
        {
            const auto turn = os_lock::acquire(registry / "subos/.mcpp-state.lock", os_lock::kind::exclusive, true);
            const auto lock = os_lock::acquire(registry / ".xlings.lock", os_lock::kind::exclusive, true);
            expect(fatal(turn.has_value() && lock.has_value())) << "the home's locks could not be held";
            const auto without_waiting = [&](std::string what, std::vector<std::string> args) {
                args.insert(args.end(), {"--lock-wait", "0"});
                ran.emplace_back(std::move(what), app.mcpp(std::move(args), {.timeout = std::chrono::minutes{2}}));
            };
            without_waiting("a replayed build", {"build"});
            app.remove("target");
            without_waiting("a build planned in full", {"build"});
            without_waiting("a run", {"run"});
            without_waiting("a test", {"test"});
        }
        for (const auto& [what, r] : ran)
            expect(e2e::succeeded(r) && s::lacks(r.err, "Waiting")) << what << " waited:\n" << s::text(r);
    };
    "an entry a later mcpp gave the registry stands, and one to be brought forward waits for nobody"_test[s::unix_shell] = [] {
        // Two mcpp share a registry: the entry and the names a release at least this one's laid out are left
        // alone. Those of an earlier one are brought forward, by a run that finds the registry free (mcpp#1130).
        const auto work = s::case_dir();
        const s::project app(work / "app", {{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n"}, {"src/main.cpp", "int main() { return 0; }\n"}});
        const registry_with_entry had(work / "home", "0.99.0", row("0.99.0"));
        // The tools of a home are there: this case is about the entry alone.
        const auto defaults = s::read_file(s::repository() / "modules/toolchain-model/data/builtin.toml");
        for (const auto& [tool, program] : {std::pair{"patchelf", "bin/patchelf"}, std::pair{"ninja", "ninja"}}) {
            std::smatch version;
            expect(fatal(std::regex_search(defaults, version, std::regex{std::format("\"{}@([^\"]+)\"", tool)}))) << tool;
            s::write_executable(had.home / "registry/data/xpkgs" / std::format("xim-x-{}", tool) / version[1].str() / program, "#!/bin/sh\n");
        }
        const auto laid_out_by = [&](std::string_view release) {
            auto record = nlohmann::json::parse(had.stated());
            record["layout"] = release;
            s::project(had.home, {{"registry/.mcpp-registry.json", record.dump(2) + "\n"}});
        };
        (void)app.mcpp({"self", "init"}, had.options());   // makes the registry
        laid_out_by("2099.1.1.1");
        (void)app.mcpp({"self", "init"}, had.options());
        expect(e2e::contains(had.stated(), "2099.1.1.1")) << had.stated();
        laid_out_by("2026.12.18.1");
        {
            const auto lock = os_lock::acquire(had.home / "registry/.xlings.lock", os_lock::kind::exclusive, true);
            expect(fatal(lock.has_value()));
            auto o = had.options();
            o.env.emplace_back("MCPP_LOCK_WAIT", "0");
            const auto r = app.mcpp({"self", "init"}, o);
            expect(e2e::succeeded(r) && s::lacks(r.err, "Waiting")) << s::text(r);
            expect(e2e::contains(had.stated(), "2026.12.18.1")) << "what was not done is recorded: " << had.stated();
        }
        (void)app.mcpp({"self", "init"}, had.options());
        expect(s::lacks(had.stated(), "2026.12.18.1")) << "the registry was not brought forward: " << had.stated();
    };
    "a wait for the registry is said, and not among a command's answer"_test[s::unix_shell][s::python3] = [] {
        // Another program holds the registry while mcpp brings it forward to this release's statement. A
        // person is told, in the one shape of a wait; a command that answers with a document has the
        // document alone on its standard output (2026-12-23: a line of the wait stood before the JSON of
        // `mcpp self env`, which an editor reads).
        const auto work = s::case_dir();
        const s::project app(work / "app", {{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n"}, {"src/main.cpp", "int main() { return 0; }\n"}});
        const auto beside = [&](std::string_view name, std::vector<std::string> args) {
            const registry_with_entry had(work / name, "0.99.0", row("0.99.0"));
            auto holder = s::process::start({.argv = {"python3", "-c", "import fcntl, sys, time\nf = open(sys.argv[1], 'a')\n"
                                                      "fcntl.flock(f, fcntl.LOCK_EX)\nprint('held', flush=True)\ntime.sleep(3)\n",
                                                      (had.home / "registry/.xlings.lock").string()}, .cwd = work});
            expect(fatal(holder.wait_for("held", std::chrono::seconds{30}))) << "the registry's lock could not be held";
            auto r = app.mcpp(std::move(args), had.options());
            (void)holder.wait();
            return r;
        };
        const auto built = beside("said", {"build"});
        expect(s::has_line(built.err, "Waiting for another command in this home")) << s::text(built);
        expect(s::lacks(built.out, "waiting")) << built.out;
        const auto answered = beside("answered", {"self", "env", "--target", "x86_64-linux-gnu", "--format", "json"});
        const auto document = nlohmann::json::parse(answered.out, nullptr, false);
        expect(fatal(document.is_object())) << "standard output is not one document:\n" << answered.out;
        expect(eq(document.value("kind", ""), std::string("mcpp.env"))) << answered.out;
        expect(s::lacks(answered.err, "Waiting") && s::lacks(answered.err, "waiting")) << answered.err;
    };
}};

}  // namespace
