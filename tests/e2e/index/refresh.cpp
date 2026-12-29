// When an index is refreshed and what a failed resolution says: refresh by local resolvability,
// an index's floor, a bare compat name, the bounded and owned refresh, the envelope's network
// record, auto_refresh, the offline codes, a recorded payload that is gone, a floor as a closing
// tip, a version the index lacks, and a row the platform column misses (formerly tests/e2e/173, 185,
// 730, 732, 733, 734, 735, 803, 812, 949; 967).
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

const s::options inherited{.where = s::home::inherited};

void age(const fs::path& file, std::chrono::hours by) { fs::last_write_time(file, fs::file_time_type::clock::now() - by); }

bool alive(const std::string& pid) {
    auto r = e2e::run({.argv = {"sh", "-c", "kill -0 " + pid + " 2>/dev/null"}});
    return r.started && r.status == 0;
}

std::string trimmed(std::string t) {
    while (!t.empty() && (t.back() == '\n' || t.back() == '\r' || t.back() == ' ')) t.pop_back();
    return t;
}

// A command of a case whose home reuses a stand-in xlings (s::reuse_xlings).
const s::options reused{.where = s::home::inherited, .env = {s::reusing}};

// A stand-in xlings at `xlings_home` that records every command but its handshake in STUB_LOG.
void stub_logging_xlings(const fs::path& xlings_home) {
    s::stand_in_xlings(xlings_home, "echo \"$*\" >> \"${STUB_LOG:?}\"\nexit 0\n");
}

// The home reuses the stand-in at `xlings_home` (s::reuse_xlings), its own registry where the case's
// toolchain is. With `index_tail`, the home's `auto_refresh` lines and `[index]` headers are dropped
// and `index_tail` follows.
void reuse_stub(const fs::path& home, const fs::path& xlings_home, std::string_view index_tail) {
    if (!index_tail.empty() && fs::exists(home / "config.toml")) {
        std::string out;
        for (auto part : std::views::split(s::read_file(home / "config.toml"), '\n')) {
            const std::string line(part.begin(), part.end());
            if (line.starts_with("auto_refresh") || line == "[index]") continue;
            out += line + "\n";
        }
        s::project(home, {{"config.toml", out}});
    }
    s::reuse_xlings(home, xlings_home);
    s::project(home, {{"config.toml", s::read_file(home / "config.toml") + std::string(index_tail)}});
}

bool has_word(const nlohmann::json& list, std::string_view word) {
    const std::regex w{std::format("(^|[^A-Za-z0-9_]){}([^A-Za-z0-9_]|$)", word)};
    for (const auto& e : list)
        if (e.is_string() && std::regex_search(e.get<std::string>(), w)) return true;
    return false;
}

E2E refresh{"refresh", s::home_fixture, [] {
    "173 index refresh policy"_test[s::gcc][s::fresh_sandbox] = [] {
        // A 30-day-old marker refreshes nothing when the index answers (an exact version and a
        // constraint); offline, a miss says so and names the revision and `mcpp index update`,
        // whatever the namespace; a miss just after a sync is debounced; `auto_refresh = false`
        // names itself; `index update` refuses offline; `index status` shows the revision.
        const auto home = s::case_home(s::home::inherited);
        const auto index = home / "indices/mcpplibs";
        s::project(index, {{"pkgs/w/widget.lua", R"(package = {
    spec = "1",
    namespace = "mcpplibs",
    name = "widget",
    description = "Present in the local index",
    licenses = {"MIT"},
    type = "package",
    xpm = {
        linux   = { ["1.2.0"] = { url = "https://example.invalid/w.tar.gz", sha256 = "0000000000000000000000000000000000000000000000000000000000000000" } },
        macosx  = { ["1.2.0"] = { url = "https://example.invalid/w.tar.gz", sha256 = "0000000000000000000000000000000000000000000000000000000000000000" } },
        windows = { ["1.2.0"] = { url = "https://example.invalid/w.zip",    sha256 = "0000000000000000000000000000000000000000000000000000000000000000" } },
    },
}
)"}, {".xlings-index-version", "abc1234\n"}, {".mcpp-index-updated", ""}});
        const auto marker = index / ".mcpp-index-updated";
        age(marker, std::chrono::hours{24 * 30});
        s::project p(s::case_dir() / "proj", {{"src/main.cpp", "int main() { return 0; }\n"}});
        const auto build = [&](std::string_view dep, bool offline) {
            p.write("mcpp.toml", std::format("[package]\nname    = \"proj\"\nversion = \"0.1.0\"\n\n[dependencies]\n{}\n\n[targets.proj]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", dep));
            s::options o = inherited;
            o.env.emplace_back("MCPP_VERBOSE", "1");
            if (offline) o.env.emplace_back("MCPP_OFFLINE", "1");
            return s::text(p.mcpp({"build"}, o));
        };
        auto log = build("widget = \"1.2.0\"", true);
        expect(fatal(s::has_line(log, "widget@1.2.0: resolvable locally"))) << "a locally resolvable dependency should be reported as such: " << log;
        expect(fatal(s::no_line(log, "Refreshing +package index|Updating +package index"))) << "a 30-day-old marker must NOT trigger a refresh when the index can answer: " << log;
        log = build("widget = \"^1.2\"", true);
        expect(fatal(s::has_line(log, R"(widget@\^1.2: resolvable locally)"))) << "a satisfiable constraint should not be a version miss: " << log;
        expect(fatal(s::no_line(log, "Refreshing +package index"))) << "a satisfiable constraint must not trigger a refresh: " << log;
        log = build("absentpkg = \"1.0.0\"", true);
        expect(fatal(s::has_line(log, "absentpkg@1.0.0: offline mode"))) << "offline mode must suppress the refresh and say so: " << log;
        expect(fatal(s::no_line(log, "Refreshing +package index"))) << "offline mode must not reach the network: " << log;
        expect(fatal(s::has_line(log, "index: local index abc1234"))) << "the resolution failure should name the index revision: " << log;
        expect(fatal(s::has_line(log, "mcpp index update"))) << "the resolution failure should point at the explicit refresh command: " << log;
        for (const auto& [dep, name] : {std::pair{"xim.nasm = \"2.16.03\"", "xim.nasm@2.16.03"}, {"somevendor.thing = \"1.0.0\"", "somevendor.thing@1.0.0"}}) {
            log = build(dep, true);
            expect(fatal(s::has_line(log, std::format("skip refresh for {}: offline mode", name)))) << "a miss of a namespace mcpp does not define did not reach the refresh policy: " << log;
        }
        s::project(index, {{".mcpp-index-updated", ""}});
        log = build("absentpkg = \"1.0.0\"", false);
        expect(fatal(s::has_line(log, "index was just refreshed"))) << "a miss moments after a sync must be debounced, not re-synced: " << log;
        expect(fatal(s::no_line(log, "Refreshing +package index"))) << "debounce must prevent the second sync: " << log;
        age(marker, std::chrono::hours{24 * 30});
        s::project(home, {{"config.toml", s::read_file(home / "config.toml") + "\n[index]\nauto_refresh = false\n"}});
        log = build("absentpkg = \"1.0.0\"", false);
        expect(fatal(s::has_line(log, "auto_refresh = false"))) << "the config opt-out must suppress the refresh and name itself: " << log;
        // The table appended to the default file defines the key twice (mcpp#1043): the machine
        // file is read as earlier releases read it, and says so.
        expect(fatal(s::has_line(log, R"(config\.toml: `index\.auto_refresh` is defined twice: line [0-9]+ and line [0-9]+; the later definition is read)")))
            << "a key config.toml defines twice is not reported: " << log;
        expect(fatal(s::no_line(log, "Refreshing +package index"))) << "auto_refresh = false must prevent the sync: " << log;
        s::options off = inherited;
        off.env.emplace_back("MCPP_OFFLINE", "1");
        log = s::text(p.mcpp({"index", "update"}, off));
        expect(fatal(s::has_line(log, "offline mode is on"))) << "an explicit index update must refuse audibly when offline: " << log;
        log = s::text(p.mcpp({"index", "status"}, off));
        expect(fatal(s::has_line(log, "revision"))) << "index status should have a revision column: " << log;
        expect(fatal(s::has_line(log, "abc1234"))) << "index status should show the local index revision: " << log;
    };

    "185 index floor degrades"_test[s::gcc][s::fresh_sandbox] = [] {
        // An index whose min_mcpp is beyond this mcpp: a build that needs it fails naming E0006
        // and "this mcpp cannot read" (never a bare "not found"); a build that needs nothing of
        // it succeeds; MCPP_INDEX_FLOOR=ignore bypasses the floor.
        const auto tmp = s::case_dir();
        const auto make_index = [](const fs::path& dir, std::string_view floor, std::string_view pkg) {
            s::project idx(dir, {{std::format("pkgs/{}/{}.lua", pkg.substr(0, 1), pkg), std::format(R"(package = {{
    spec = "1",
    name = "{0}",
    description = "fixture",
    licenses = {{"MIT"}},
    type = "package",
    xpm = {{ linux = {{ ["1.0.0"] = {{
        url = "https://example.invalid/{0}-1.0.0.tar.gz",
        sha256 = "0000000000000000000000000000000000000000000000000000000000000000",
    }} }} }},
    mcpp = {{
        language = "c++23",
        sources = {{ "src/**/*.cppm" }},
        targets = {{ ["{0}"] = {{ kind = "lib" }} }},
        deps = {{}},
    }},
}}
)", pkg)}});
            if (!floor.empty()) idx.write("index.toml", std::format("[index]\nspec     = \"1\"\nmin_mcpp = \"{}\"\n", floor));
        };
        make_index(tmp / "good-index", "", "goodlib");
        make_index(tmp / "too-new-index", "9999.9.9.9", "newlib");
        const auto good = (tmp / "good-index").generic_string(), toonew = (tmp / "too-new-index").generic_string();
        const auto manifest = [](std::string_view indices, std::string_view deps) {
            return std::format("[package]\nname = \"floorproj\"\nversion = \"0.1.0\"\n\n[indices]\n{}\n{}[targets.floorproj]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n", indices, deps);
        };
        s::project p(tmp / "proj", {{"src/main.cpp", "import std;\nint main() { std::println(\"ok\"); return 0; }\n"},
                                    {"mcpp.toml", manifest(std::format("toonew = {{ path = \"{}\" }}\n", toonew), "[dependencies]\n\"toonew.newlib\" = \"1.0.0\"\n\n")}});
        auto r = p.mcpp({"build"}, inherited);
        auto log = s::text(r);
        expect(fatal(r.started && r.status != 0)) << "the build unexpectedly succeeded: " << log;
        expect(fatal(e2e::contains(log, "E0006"))) << "the failure never mentions E0006, the index that needs a newer mcpp: " << log;
        std::vector<std::string> lines;
        for (auto part : std::views::split(log, '\n')) lines.emplace_back(part.begin(), part.end());
        std::string last_error;
        for (const auto& l : lines) if (l.starts_with("error:")) last_error = l;
        if (last_error.contains("not found")) {
            const auto head = last_error.substr(0, 40);
            bool named = false;
            for (std::size_t i = 0; i < lines.size(); ++i)
                if (lines[i].contains(head))
                    for (std::size_t j = i; j < std::min(lines.size(), i + 5); ++j)
                        named = named || lines[j].contains("cannot read") || lines[j].contains("E0006");
            expect(fatal(named)) << "the build stopped on a bare 'not found' with no mention of the index that could not be read: " << log;
        }
        expect(fatal(e2e::contains(log, "this mcpp cannot read"))) << "nothing in the output names the unreadable index as the cause: " << log;

        p.write("mcpp.toml", manifest(std::format("toonew = {{ path = \"{}\" }}\ngood   = {{ path = \"{}\" }}\n", toonew, good), ""));
        r = p.mcpp({"build"}, inherited);
        expect(fatal(e2e::succeeded(r))) << "a project that depends on nothing from the too-new index failed to build: " << s::text(r);
        p.write("mcpp.toml", manifest(std::format("toonew = {{ path = \"{}\" }}\n", toonew), ""));
        s::options ignore = inherited;
        ignore.env.emplace_back("MCPP_INDEX_FLOOR", "ignore");
        r = p.mcpp({"build"}, ignore);
        expect(fatal(e2e::succeeded(r))) << "MCPP_INDEX_FLOOR=ignore no longer bypasses the floor: " << s::text(r);
        expect(fatal(s::lacks(s::text(r), "E0006"))) << "MCPP_INDEX_FLOOR=ignore still reported E0006: " << s::text(r);
    };

    "730 bare compat dependency is not a refresh miss"_test[s::elf] = [] {
        // A bare name the shared home's mcpplibs index files as compat.<name> resolves through
        // the deprecated bare-name rung, and the refresh decision asks no network refresh for it.
        const auto root = s::shared_home() / "indices/mcpplibs/pkgs/c";
        std::string desc;
        for (std::string_view cand : {"cjson", "argparse", "gtest", "ftxui"})
            if (fs::is_regular_file(root / std::format("compat.{}.lua", cand))) { desc = cand; break; }
        if (desc.empty()) skip("no compat descriptor in the local mcpplibs index");
        std::smatch m;
        const auto text = s::read_file(root / std::format("compat.{}.lua", desc));
        expect(fatal(std::regex_search(text, m, std::regex{R"rx(\["([0-9][0-9.]*)"\])rx"}))) << "could not read a version of compat." << desc;
        const auto ver = m[1].str();
        s::project app(s::case_dir() / "app", {{"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[dependencies]\n{} = \"{}\"\n", desc, ver)},
                                               {"src/main.cpp", "int main() { return 0; }\n"}});
        (void)app.mcpp({"emit", "build-database", "--format", "json"});
        auto r = app.mcpp({"emit", "build-database", "--format", "json", "-v"}, {.env = {{"MCPP_OFFLINE", "1"}}});
        expect(fatal(e2e::contains(r.err, std::format("resolved to 'compat.{}' through the deprecated bare-name search", desc)))) << "A: the resolver did not take the bare-name rung for " << desc << ": " << r.err;
        expect(fatal(s::lacks(r.err, std::format("index: {}@{}: offline mode", desc, ver)))) << "B: the refresh decision asked for a network refresh of a dependency the resolver found: " << r.err;
    };

    "732 xlings refresh is bounded and owned"_test[s::unix_shell] = [] {
        // A: `index update` under refresh_timeout = 3 returns well within 30 s, names the bound,
        // and the hung xlings does not outlive it. B: SIGTERM to mcpp ends the xlings it started.
        const auto tmp = s::case_dir();
        s::stand_in_xlings(tmp / "xlings-home", R"SH(case "${1:-}:${2:-}" in
  update:*|interface:update_packages) echo "$$" > "${STUB_PID:?}"; exec sleep 1000 ;;
esac
exit 0
)SH");
        const auto write_config = [&](int secs) {
            s::project(tmp / "home", {{"config.toml", std::format("[index]\nrefresh_timeout = {}\n", secs)}});
            s::reuse_xlings(tmp / "home", tmp / "xlings-home");
        };
        write_config(3);
        const auto pid1 = tmp / "stub.pid";
        const auto start = std::chrono::steady_clock::now();
        auto r = s::mcpp({"index", "update"}, tmp, {.env = {{"STUB_PID", pid1.string()}, {"MCPP_HOME", (tmp / "home").string()}, s::reusing}, .timeout = std::chrono::seconds{60}});
        const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start).count();
        expect(fatal(fs::exists(pid1) && fs::file_size(pid1) > 0)) << "A: the stub's update never ran: " << s::text(r);
        const auto stub1 = trimmed(s::read_file(pid1));
        expect(fatal(elapsed < 30)) << "A: index update returned after " << elapsed << "s under a 3 s bound: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "did not finish within 3 seconds"))) << "A: no line names the bound: " << s::text(r);
        std::this_thread::sleep_for(std::chrono::seconds{1});
        expect(fatal(!alive(stub1))) << "A: the stub outlived its bound";
        if (alive(stub1)) (void)e2e::run({.argv = {"sh", "-c", "kill -9 " + stub1}});

        write_config(600);
        const auto pid2 = tmp / "stub2.pid";
        auto cmd = s::mcpp_command({"index", "update"}, tmp, {.env = {{"STUB_PID", pid2.string()}, {"MCPP_HOME", (tmp / "home").string()}, s::reusing}});
        auto mcpp = s::process::start({.argv = cmd.argv, .cwd = tmp, .env = cmd.env});
        for (int i = 0; i < 150 && !(fs::exists(pid2) && fs::file_size(pid2) > 0); ++i) std::this_thread::sleep_for(std::chrono::milliseconds{100});
        expect(fatal(fs::exists(pid2) && fs::file_size(pid2) > 0)) << "B: the stub's update never ran";
        const auto stub2 = trimmed(s::read_file(pid2));
        mcpp.signal(s::sig::terminate);
        (void)mcpp.wait(std::chrono::seconds{60});
        for (int i = 0; i < 30 && alive(stub2); ++i) std::this_thread::sleep_for(std::chrono::milliseconds{100});
        const bool outlived = alive(stub2);
        if (outlived) (void)e2e::run({.argv = {"sh", "-c", "kill -9 " + stub2}});
        expect(fatal(!outlived)) << "B: the stub outlived mcpp after SIGTERM";
    };

    "a refresh names each index that was not refreshed"_test[s::unix_shell] = [] {
        // mcpp#1172: with mcpp-index refreshed and no source for xim, `mcpp index update` said "refresh complete" and
        // ended with 0 where the library ran in mcpp's process, and no failure named the index or the reason.
        // A: the library in the process, no source answering: both indexes are named, and no row says `done`.
        // B: a reused xlings: what its `index_synced` states, indexes of one reason together.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        const std::string nowhere = "http://127.0.0.1:9";
        s::options o = inherited;
        o.timeout = std::chrono::seconds{120};
        for (const char* name : {"https_proxy", "http_proxy", "HTTPS_PROXY", "HTTP_PROXY"}) o.env.emplace_back(name, nowhere);
        auto r = s::mcpp({"index", "update"}, tmp, o);
        expect(r.status != 0) << "A: " << s::text(r);
        expect(e2e::contains(s::text(r), "package index not refreshed:") && e2e::contains(s::text(r), "mcpplibs: ")
               && s::has_line(s::text(r), "[; ]xim[,:]")) << "A: " << s::text(r);
        expect(s::lacks(s::text(r), " done in ")) << "A: a row says done of a refresh that failed: " << s::text(r);

        fs::remove_all(home / "indices/mcpplibs");
        s::stand_in_xlings(tmp / "xlings-home", R"SH(case "${1:-}:${2:-}" in
  interface:update_packages)
    echo '{"kind":"progress","phase":"index_sync","percent":50.0,"message":"syncing index repo 1/3: xim"}'
    echo '{"kind":"data","dataKind":"index_synced","payload":{"repos":[{"name":"xim","state":"failed","reason":"no source"},{"name":"awesome","state":"failed","reason":"no source"},{"name":"d2x","state":"unchanged"}]}}'
    echo '{"kind":"result","exitCode":1}'
    exit 1 ;;
esac
exit 0
)SH");
        reuse_stub(home, tmp / "xlings-home", "");
        r = s::mcpp({"index", "update"}, tmp, reused);
        expect(r.status != 0) << "B: " << s::text(r);
        expect(e2e::contains(s::text(r), "xim, awesome: no source")) << "B: " << s::text(r);
        expect(s::lacks(s::text(r), "d2x")) << "B: an index that is current is named: " << s::text(r);
    };

    "733 envelope reports observed network access"_test[s::unix_shell][s::python3] = [] {
        // A: a plan that refreshed the index (the stub saw the update) reports a network effect.
        // B: offline, no network effect, and a plan with no index is MCPP_OFFLINE_DOWNLOAD_REQUIRED.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        fs::remove_all(home / "indices/mcpplibs");
        stub_logging_xlings(home / "registry");
        reuse_stub(home, home / "registry", "");
        s::project app(tmp / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[dependencies.mcpplibs]\nprobe-not-published = \"1.0.0\"\n"},
                                     {"src/main.cpp", "int main() { return 0; }\n"}});
        s::options o = reused;
        o.env.emplace_back("STUB_LOG", (tmp / "online.log").string());
        auto r = app.mcpp({"emit", "build-database", "--format", "json"}, o);
        expect(fatal(!r.out.empty())) << "A: no envelope: " << r.err;
        const auto online = fs::exists(tmp / "online.log") ? s::read_file(tmp / "online.log") : "";
        expect(fatal(s::has_line(online, "^update|^interface update_packages"))) << "A: the plan did not refresh the index: " << r.err;
        auto d = s::json(r.out);
        expect(fatal(has_word(d["effects"], "network"))) << "A: a plan that refreshed the index reports no network effect: " << d["effects"].dump();
        o = reused;
        o.env.emplace_back("STUB_LOG", (tmp / "offline.log").string());
        o.env.emplace_back("MCPP_OFFLINE", "1");
        r = app.mcpp({"emit", "build-database", "--format", "json"}, o);
        expect(fatal(!r.out.empty())) << "B: no envelope: " << r.err;
        d = s::json(r.out);
        expect(fatal(!has_word(d["effects"], "network"))) << "B: an offline plan reports a network effect: " << d["effects"].dump();
        nlohmann::json codes = nlohmann::json::array();
        for (const auto& x : d["diagnostics"]) codes.push_back(x["code"]);
        expect(fatal(has_word(codes, "MCPP_OFFLINE_DOWNLOAD_REQUIRED"))) << "B: an offline plan with no index is not MCPP_OFFLINE_DOWNLOAD_REQUIRED: " << d["diagnostics"].dump();
    };

    "a first build fetches the index for a package of any namespace"_test[s::unix_shell] = [] {
        // #1127: in a home that reuses the machine's xlings and has never fetched the package index
        // (`xlings install mcpp`, setup-mcpp), a build whose packages are of a namespace mcpp does
        // not define, named by the root or by a path dependency's build, stopped at "no package
        // found" with the index still to be fetched. The index is fetched for it; offline it is not.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        stub_logging_xlings(home / "registry");
        reuse_stub(home, home / "registry", "");
        const auto asked = [&](std::string_view name, std::string_view root, std::string_view nested, bool offline) {
            fs::remove_all(home / "indices/mcpplibs");
            s::project{tmp / name / "rules", {{"mcpp.toml", std::format("[package]\nname    = \"rules\"\nversion = \"0.1.0\"\n[targets.rules]\nkind = \"lib\"\n{}", nested)},
                                              {"src/rules.cppm", "export module rules;\n"}}};
            s::project app{tmp / name / "app", {{"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[dependencies]\n{}", root)},
                                                {"src/main.cpp", "int main() { return 0; }\n"}}};
            const auto log = tmp / std::format("{}.log", name);
            s::options o = reused;
            o.env.emplace_back("STUB_LOG", log.string());
            if (offline) o.env.emplace_back("MCPP_OFFLINE", "1");
            const auto r = app.mcpp({"build"}, o);
            expect(fatal(r.started && r.status != 0)) << name << ": a package no index carries was resolved: " << s::text(r);
            expect(fatal(e2e::contains(s::text(r), "no package found for exact selector"))) << name << ": the miss is not stated: " << s::text(r);
            return fs::exists(log) ? s::read_file(log) : std::string{};
        };
        constexpr auto refreshed = "^update|^interface update_packages";
        const std::string nested = "[build-dependencies]\nmcpp.probe-not-published = \"1.0.0\"\n";
        expect(s::has_line(asked("root", "somevendor.probe = \"1.0.0\"\n", "", false), refreshed)) << "the index was not fetched for a package the root names";
        expect(s::has_line(asked("nested", "rules = { path = \"../rules\" }\n", nested, false), refreshed)) << "the index was not fetched for a package a path dependency's build names";
        expect(s::no_line(asked("offline", "rules = { path = \"../rules\" }\n", nested, true), refreshed)) << "the index was fetched offline";

        // What a workspace's member names is asked for as well.
        fs::remove_all(home / "indices/mcpplibs");
        const s::project ws{tmp / "ws", {{"mcpp.toml", "[workspace]\nmembers = [\"tool\"]\n"},
                                         {"tool/mcpp.toml", "[package]\nname    = \"tool\"\nversion = \"0.1.0\"\n\n[dependencies]\nsomevendor.probe = \"1.0.0\"\n"},
                                         {"tool/src/main.cpp", "int main() { return 0; }\n"}}};
        s::options o = reused;
        o.env.emplace_back("STUB_LOG", (tmp / "member.log").string());
        const auto r = ws.mcpp({"build"}, o);
        expect(r.started && r.status != 0) << s::text(r);
        expect(fs::exists(tmp / "member.log") && s::has_line(s::read_file(tmp / "member.log"), refreshed)) << "the index was not fetched for a package a member names: " << s::text(r);
    };

    "a template's package is looked for in a refreshed index"_test[s::unix_shell] = [] {
        // SPEC-010 §5, rule 1: `mcpp new --template <package>` in a home without the index (a new
        // machine) refreshes it before it answers "not found". It answered at once until
        // 2026.12.22.2, and the first command of the package's page failed. Offline nothing is asked.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        fs::remove_all(home / "indices/mcpplibs");
        stub_logging_xlings(home / "registry");
        reuse_stub(home, home / "registry", "");
        const auto asked = [&](std::string_view name, bool offline) {
            const auto log = tmp / std::format("{}.log", name);
            s::options o = reused;
            o.env.emplace_back("STUB_LOG", log.string());
            if (offline) o.env.emplace_back("MCPP_OFFLINE", "1");
            const auto r = s::mcpp({"new", std::string(name), "--template", "mcpplibs.probe-not-published"}, tmp, o);
            expect(fatal(r.started && r.status != 0)) << "a template of no package was made: " << s::text(r);
            expect(fatal(e2e::contains(s::text(r), "not found"))) << "the miss is not stated: " << s::text(r);
            return fs::exists(log) ? s::read_file(log) : std::string{};
        };
        const auto online = asked("online", false);
        expect(fatal(s::has_line(online, "^update|^interface update_packages"))) << "the index was not refreshed: " << online;
        const auto offline = asked("offline", true);
        expect(fatal(s::no_line(offline, "^update|^interface update_packages"))) << "the index was refreshed offline: " << offline;
    };

    "734 auto refresh false governs first index sync"_test[s::unix_shell] = [] {
        // With auto_refresh = false a custom index never synced is refused (naming `mcpp index
        // update` and the setting) and is not synced.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        stub_logging_xlings(home / "registry");
        reuse_stub(home, home / "registry", "\n[index]\nauto_refresh = false\n");
        s::project app(tmp / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[indices]\nacme = { url = \"https://example.invalid/acme-index.git\" }\n\n[dependencies.acme]\nwidget = \"1.0.0\"\n"},
                                     {"src/main.cpp", "int main() { return 0; }\n"}});
        s::options o = reused;
        o.env.emplace_back("STUB_LOG", (tmp / "stub.log").string());
        auto r = app.mcpp({"build"}, o);
        expect(fatal(r.started && r.status != 0)) << "A: the build succeeded with an unsynced custom index: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "mcpp index update"))) << "A: the refusal does not name mcpp index update: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "auto_refresh = false"))) << "A: the refusal does not name the setting: " << s::text(r);
        const auto log = fs::exists(tmp / "stub.log") ? s::read_file(tmp / "stub.log") : "";
        expect(fatal(s::no_line(log, "^update|^interface update_packages"))) << "B: the custom index was synced although auto_refresh = false: " << log;
    };

    "735 offline missing package has its own code"_test[s::python3] = [] {
        // Offline, a package whose archive is not installed exits 5 with
        // MCPP_OFFLINE_DOWNLOAD_REQUIRED naming it and its version; a selector error keeps
        // MCPP_BUILD_DATABASE_PLAN_FAILED.
        const auto tmp = s::case_dir();
        s::project index(tmp / "index", {{"pkgs/w/widget.lua", R"(package = {
    spec = "1",
    namespace = "acme",
    name = "widget",
    description = "a package whose archive is not installed",
    licenses = {"MIT"},
    type = "package",
    xpm = {
        linux   = { ["1.0.0"] = { url = "https://example.invalid/widget-1.0.0.tar.gz", sha256 = "0000000000000000000000000000000000000000000000000000000000000000" } },
        macosx  = { ["1.0.0"] = { url = "https://example.invalid/widget-1.0.0.tar.gz", sha256 = "0000000000000000000000000000000000000000000000000000000000000000" } },
        windows = { ["1.0.0"] = { url = "https://example.invalid/widget-1.0.0.tar.gz", sha256 = "0000000000000000000000000000000000000000000000000000000000000000" } },
    },
    mcpp = { language = "c++23", sources = { "src/*.cpp" }, targets = { ["widget"] = { kind = "lib" } } },
}
)"}});
        s::project app(tmp / "app", {{"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[indices]\nacme = {{ path = \"{}\" }}\n\n[dependencies.acme]\nwidget = \"1.0.0\"\n", index.dir().generic_string())},
                                     {"src/main.cpp", "int main() { return 0; }\n"}});
        const s::options offline{.env = {{"MCPP_OFFLINE", "1"}}};
        const auto first = [](const nlohmann::json& d) {
            return d["diagnostics"].empty() ? std::pair<std::string, std::string>{} : std::pair{d["diagnostics"][0]["code"].get<std::string>(), d["diagnostics"][0]["message"].get<std::string>()};
        };
        auto r = app.mcpp({"emit", "build-database", "--format", "json"}, offline);
        expect(fatal(e2e::exited(r, 5))) << "A: exit status " << r.status << ", expected 5: " << r.err;
        auto [code, message] = first(s::json(r.out));
        expect(fatal(code == "MCPP_OFFLINE_DOWNLOAD_REQUIRED")) << "A: wrong code: " << code;
        expect(fatal(message.contains("widget") && message.contains("1.0.0"))) << "A: the message does not name the package and version: " << message;
        app.write("mcpp.toml", std::regex_replace(app.read("mcpp.toml"), std::regex{R"((^|\n)widget = "1.0.0")"}, "$1absent-package = \"1.0.0\""));
        r = app.mcpp({"emit", "build-database", "--format", "json"}, offline);
        expect(fatal(first(s::json(r.out)).first == "MCPP_BUILD_DATABASE_PLAN_FAILED")) << "B: a selector error took the offline code: " << r.out;
    };

    "803 a recorded payload that is gone is refused offline"_test[s::gcc] = [] {
        // Offline, an [xlings.workspace] entry that is not installed is refused naming the
        // declared address; recorded as provisioned (its FNV-1a stamp), it is refused naming the
        // address and the record.
        const auto home = s::case_home(s::home::linked);
        s::project app(s::case_dir() / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[xlings.workspace]\nmcpp-e2e-payload-that-is-gone = \"1.0.0\"\n"},
                                               {"src/main.cpp", "int main() {}\n"}});
        const s::options o{.where = s::home::linked};
        auto r = app.mcpp({"build", "--offline"}, o);
        expect(fatal(r.started && r.status != 0)) << "1: an uninstalled entry was accepted offline: " << s::text(r);
        std::string address;
        std::smatch m;
        const auto t1 = s::text(r);
        if (std::regex_search(t1, m, std::regex{R"((?:^|\n) *declared: ([^\n]*))"})) address = m[1];
        expect(fatal(address.contains("mcpp-e2e-payload-that-is-gone"))) << "1: the refusal does not name the declared entry: " << t1;
        std::uint64_t h = 1469598103934665603ull;
        for (unsigned char c : address + "\n") { h ^= c; h *= 1099511628211ull; }
        const auto stamp = std::format("xlings-deps-{:016x}", h);
        s::project(home / "provisioned", {{stamp, address + "\n"}});
        r = app.mcpp({"build", "--offline"}, o);
        const auto t2 = s::text(r);
        expect(fatal(r.started && r.status != 0)) << "2: a recorded payload that is not installed was accepted: " << t2;
        expect(fatal(t2.contains("recorded as provisioned") && t2.contains(address) && t2.contains(stamp))) << "2: the refusal does not name the address and the record: " << t2;
    };

    "812 an index floor is a closing tip"_test[s::unix_shell] = [] {
        // A: a refresh that brings a floor this mcpp does not meet keeps the usable tree and
        // ends with one tip naming the version asked for. B: `self doctor` lists an index whose
        // floor this mcpp does not meet and points at E0006.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        const auto data = home / "indices/mcpplibs";
        fs::remove_all(data);
        s::project(data, {{"index.toml", "[index]\nspec = \"1\"\nmin_mcpp = \"0.0.1\"\n"}, {"pkgs/f/fixture.lua", "package = { spec = \"1\", name = \"fixture\", type = \"package\" }\n"}});
        std::string stub = R"SH(case " $* " in
    *" sync_index "*)
        dest=$(printf '%s' "$4" | sed -n 's/.*"dest":"\([^"]*\)".*/\1/p')
        mkdir -p "$dest/pkgs/f"
        cp "@DATA@/pkgs/f/fixture.lua" "$dest/pkgs/f/fixture.lua"
        printf '[index]\nspec = "1"\nmin_mcpp = "9999.9.9.9"\n' > "$dest/index.toml"
        echo '{"kind":"result","exitCode":0}'
        ;;
    *" interface "*) echo '{"kind":"result","exitCode":0}' ;;
esac
exit 0
)SH";
        stub.replace(stub.find("@DATA@"), 6, data.string());
        s::stand_in_xlings(home / "registry", stub);
        reuse_stub(home, home / "registry", "");
        auto r = s::mcpp({"index", "update"}, tmp, reused);
        expect(fatal(e2e::succeeded(r))) << "A: the refresh failed: " << r.err;
        expect(fatal(s::no_line(r.err, "^error:"))) << "A: a refresh that kept a usable index printed an error: " << r.err;
        expect(fatal(s::count_matching(r.err, "^tip:") == 1u)) << "A: expected exactly one tip line: " << r.err;
        expect(fatal(s::has_line(s::last_line(r.err), "^tip: .*requires a newer mcpp"))) << "A: the tip is not the last line of the run: " << r.err;
        expect(fatal(s::has_line(r.err, "^tip: .*requires mcpp >= 9999.9.9.9"))) << "A: the tip does not name the version the index asks for: " << r.err;
        expect(fatal(e2e::contains(s::read_file(data / "index.toml"), "min_mcpp = \"0.0.1\""))) << "A: the guard did not keep the previous, usable tree: " << s::read_file(data / "index.toml");
        s::project(data, {{"index.toml", "[index]\nspec = \"1\"\nmin_mcpp = \"9999.9.9.9\"\n"}});
        r = s::mcpp({"self", "doctor"}, tmp, reused);
        expect(fatal(e2e::contains(s::text(r), "index 'mcpplibs' requires mcpp >= 9999.9.9.9"))) << "B: doctor does not list the index this mcpp cannot read: " << s::text(r);
        expect(fatal(e2e::contains(s::text(r), "E0006"))) << "B: doctor does not point at E0006: " << s::text(r);
    };

    "949 a version the index lacks refreshes at install"_test[s::gcc][s::fresh_sandbox] = [] {
        // A version the local index predates: inside the debounce window the refused install
        // reaches the refresh policy and syncs nothing; with auto_refresh = false it is declined;
        // only the one address the descriptor named is asked for.
        const auto home = s::case_home(s::home::inherited);
        const auto index = home / "indices/mcpplibs";
        s::project(index, {{".xlings-index-version", "abc1234\n"}, {"pkgs/l/laterpkg.lua", R"(package = {
    spec = "1",
    namespace = "mcpplibs",
    name = "laterpkg",
    description = "A package whose next version the local index predates",
    licenses = {"MIT"},
    type = "package",
    xpm = {
        linux = {
            ["1.0.0"] = {
                url = "https://example.invalid/laterpkg-1.0.0.tar.gz",
                sha256 = "0000000000000000000000000000000000000000000000000000000000000000",
            },
        },
    },
}
)"}});
        s::project app(s::case_dir() / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n[dependencies]\nlaterpkg = \"1.0.1\"\n"},
                                               {"src/main.cpp", "int main() { return 0; }\n"}});
        s::project(index, {{".mcpp-index-updated", ""}});
        s::options o = inherited;
        o.env.emplace_back("MCPP_VERBOSE", "1");
        auto r = app.mcpp({"build"}, o);
        const auto a = s::text(r);
        expect(fatal(r.started && r.status != 0)) << "A: the build installed a version no index carries: " << a;
        expect(fatal(s::has_line(a, R"(skip refresh for mcpplibs:laterpkg@1\.0\.1: index was just refreshed)"))) << "A: the refused install did not reach the refresh policy: " << a;
        expect(fatal(s::no_line(a, "Refreshing +package index"))) << "A: a sync inside the debounce window: " << a;
        age(index / ".mcpp-index-updated", std::chrono::hours{24 * 30});
        s::project(home, {{"config.toml", s::read_file(home / "config.toml") + "\n[index]\nauto_refresh = false\n"}});
        r = app.mcpp({"build"}, o);
        const auto b = s::text(r);
        expect(fatal(r.started && r.status != 0)) << "B: the build installed a version no index carries: " << b;
        expect(fatal(s::has_line(b, R"(skip refresh for mcpplibs:laterpkg@1\.0\.1: \[index\] auto_refresh = false)"))) << "B: auto_refresh = false did not decide the refused install: " << b;
        expect(fatal(s::no_line(a, "Downloading +compat") && s::no_line(b, "Downloading +compat"))) << "C: another namespace was shown as downloading: " << a << b;
        expect(fatal(s::has_line(a, "wire address tried: mcpplibs:laterpkg@1.0.1$"))) << "C: the refusal does not name the one address asked for: " << a;
    };

    "a version a reused xlings refuses refreshes the index"_test[s::unix_shell][s::gcc] = [] {
        // The machine's xlings is reused and the index is older than the version asked for. xlings 2026.12.29.1 ends
        // such an install with E_UNSUPPORTED beside the record that says no version meets the request, where earlier
        // ones ended with E_INTERNAL: mcpp 2026.12.29.1 took it for the end and refreshed nothing.
        const auto tmp = s::case_dir();
        const auto home = s::case_home(s::home::inherited);
        const auto index = home / "indices/mcpplibs";
        s::project(index, {{".xlings-index-version", "abc1234\n"}, {"pkgs/l/laterpkg.lua", R"(package = {
    spec = "1", namespace = "mcpplibs", name = "laterpkg", description = "d", licenses = {"MIT"}, type = "package",
    xpm = { linux = { ["1.0.0"] = { url = "https://example.invalid/laterpkg-1.0.0.tar.gz",
        sha256 = "0000000000000000000000000000000000000000000000000000000000000000" } } },
}
)"}});
        for (const std::string code : {"E_UNSUPPORTED", "E_INTERNAL"}) {
            s::stand_in_xlings(tmp / "xlings-home", R"SH(case "${1:-}:${2:-}" in
  interface:install_packages)
    echo '{"kind":"data","dataKind":"diagnostic","payload":{"level":"error","code":"xvm.constraint_unsatisfied","summary":"no version of mcpplibs:laterpkg satisfies \"1.0.1\""}}'
    echo '{"kind":"error","code":")SH" + code + R"SH(","message":"refused","recoverable":false}'
    echo '{"kind":"result","exitCode":1}'
    exit 1 ;;
esac
exit 0
)SH");
            reuse_stub(home, tmp / "xlings-home", "");
            s::project(index, {{".mcpp-index-updated", ""}});
            age(index / ".mcpp-index-updated", std::chrono::hours{24 * 30});
            s::project app(tmp / code, {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[dependencies]\nlaterpkg = \"1.0.1\"\n"},
                                        {"src/main.cpp", "int main() { return 0; }\n"}});
            const auto r = app.mcpp({"build"}, reused);
            expect(fatal(r.started && r.status != 0)) << code << ": the build installed a version no index carries: " << s::text(r);
            expect(s::has_line(s::text(r), "Refreshing +package index .*mcpplibs:laterpkg@1\\.0\\.1")) << code << ": " << s::text(r);
        }
    };

    "what a refresh brings is read by the command that made it"_test[s::gcc][s::fresh_sandbox] = [] {
        // The index of the home is of before the version asked for. The refused install refreshes it, and the
        // same command reads the new entry whole: the prebuilt package it names is taken (mcpp 2026.12.27.2;
        // before, the entry read first was used on, and the package was compiled).
        const auto home = s::case_home(s::home::inherited);
        const auto index = home / "indices/mcpplibs";
        s::project app(s::case_dir() / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[dependencies.compat]\nsqlite3 = { version = \"3.45.3\", try-prebuilt = true }\n"},
                                               {"src/main.cpp", "#include <sqlite3.h>\nint main() { return sqlite3_libversion_number() == 3045003 ? 0 : 1; }\n"}});
        auto r = app.mcpp({"index", "update"}, inherited);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        const auto entry = s::glob(index / "pkgs", "*/sqlite3.lua");
        expect(fatal(eq(entry.size(), 1uz))) << "the index has no compat.sqlite3: " << s::text(r);
        auto text = s::read_file(entry.front());
        const auto at = text.find("[\"3.45.3\"]");
        expect(fatal(at != text.npos)) << text;
        s::project(entry.front().parent_path(), {{"sqlite3.lua", text.replace(at, 10, "[\"3.45.0\"]")}});
        s::project(index, {{".xlings-index-version", "abc1234\n"}, {".mcpp-index-updated", ""}});
        age(index / ".mcpp-index-updated", std::chrono::hours{24 * 30});
        r = app.mcpp({"run"}, inherited);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(s::has_line(s::text(r), "Refreshing +package index")) << "the index was not refreshed: " << s::text(r);
        expect(s::has_line(s::text(r), R"(Prebuilt +sqlite3 3\.45\.3)")) << "the entry of before was used on: " << s::text(r);
    };

    "967 a row the platform column misses is an index miss"_test[s::fresh_sandbox] = [] {
        // A target row the local index's platform column does not list, and that is refused
        // without it, reaches the refresh policy as a dependency's miss does (mcpp#967): inside
        // the debounce window, with auto_refresh = false and offline, nothing is synced and the
        // refusal says why. Before, the row was refused as unknown with no refresh in between.
        const auto home = s::case_home(s::home::inherited);
        const auto index = home / "indices/mcpplibs";
        // A present index (it has `pkgs/`) that lists no platform for the row, just synced.
        s::project(index, {{".xlings-index-version", "abc1234\n"}, {"pkgs/.keep", ""}, {".mcpp-index-updated", ""}});
        s::project app(s::case_dir() / "app", {{"mcpp.toml", "[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
                                               {"src/main.cpp", "int main() { return 0; }\n"}});
        const auto refused = [&](std::string_view why, const s::options& o) {
            auto r = app.mcpp({"build", "--target", "x86_64-toyos"}, o);
            const auto out = s::text(r);
            expect(fatal(r.started && r.status != 0)) << why << ": a row nothing lists was built: " << out;
            expect(fatal(s::has_line(out, "unknown target 'x86_64-toyos'"))) << why << ": not refused as unknown: " << out;
            expect(fatal(s::has_line(out, std::format(R"(skip refresh for the platform column for x86_64-toyos: {})", why))))
                << why << ": the miss did not reach the refresh policy: " << out;
            expect(fatal(s::has_line(out, std::format(R"(lists no platform for it, and was not refreshed \({}\))", why))))
                << why << ": the refusal does not say why the index was not refreshed: " << out;
            expect(fatal(s::no_line(out, "Refreshing +package index|Updating +package index"))) << why << ": a sync: " << out;
        };
        s::options o = inherited;
        o.env.emplace_back("MCPP_VERBOSE", "1");
        refused("index was just refreshed", o);
        age(index / ".mcpp-index-updated", std::chrono::hours{24 * 30});
        s::options off = o;
        off.env.emplace_back("MCPP_OFFLINE", "1");
        refused("offline mode", off);
        s::project(home, {{"config.toml", s::read_file(home / "config.toml") + "\n[index]\nauto_refresh = false\n"}});
        refused(R"(\[index\] auto_refresh = false)", o);
    };

    "1145 a column miss that refuses nothing does not refresh"_test[s::fresh_sandbox] = [] {
        // mcpp#996: only a request refused without a platform refreshes the index on a miss of its
        // column (SPEC-013 §14 item 6). A custom triple a `[target.<triple>]` section defines, a
        // `planned` row built with a named toolchain, and a request a table answers with
        // `platform = "none"` are not refused for want of a platform, so the refresh policy is not
        // asked: outside the debounce window and offline, no decision for the column is logged.
        // Before, each of them was decided (and, online, synced) on every build more than the
        // debounce apart -- 12 to 19 s a build for `i686-windows-msvc` with a section.
        const auto home = s::case_home(s::home::inherited);
        const auto index = home / "indices/mcpplibs";
        s::project(index, {{".xlings-index-version", "abc1234\n"}, {"pkgs/.keep", ""}, {".mcpp-index-updated", ""}});
        age(index / ".mcpp-index-updated", std::chrono::hours{24 * 30});
        const auto app_with = [](std::string_view name, std::string_view tables) {
            return s::project(s::case_dir() / name, {
                {"mcpp.toml", std::format("[package]\nname    = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\n"
                                          "main = \"src/main.cpp\"\n{}", tables)},
                {"src/main.cpp", "int main() { return 0; }\n"}});
        };
        s::options o = inherited;
        o.env.emplace_back("MCPP_VERBOSE", "1");
        o.env.emplace_back("MCPP_OFFLINE", "1");
        const auto undecided = [&](std::string_view why, const s::project& app, std::vector<std::string> args, std::string_view row) {
            auto r = app.mcpp(args, o);
            const auto out = s::text(r);
            expect(fatal(r.started)) << why << ": " << out;
            expect(fatal(s::no_line(out, std::format("refresh for the platform column for {}", row))))
                << why << ": the column's miss reached the refresh policy: " << out;
            return out;
        };
        undecided("a section", app_with("section", "\n[target.x86_64-toyos]\ntoolchain = \"gcc@16.1.0\"\n"),
                  {"build", "--target", "x86_64-toyos"}, "x86_64-toyos");
        undecided("a planned row with --toolchain", app_with("planned", ""),
                  {"build", "--target", "i686-linux-gnu", "--toolchain", "gcc@16.1.0"}, "i686-linux-gnu");
        const auto none = undecided("platform = \"none\"", app_with("none", "\n[target.'cfg(os = \"toyos\")']\nplatform = \"none\"\n"),
                                    {"build", "--target", "x86_64-toyos"}, "x86_64-toyos");
        // Still refused as unknown -- no section defines it -- and the refusal adds nothing about
        // an index that was not consulted.
        expect(fatal(s::has_line(none, "unknown target 'x86_64-toyos'"))) << "none: not refused as unknown: " << none;
        expect(fatal(s::no_line(none, "lists no platform for it"))) << "none: the refusal speaks of the column: " << none;
    };
}};

}  // namespace
