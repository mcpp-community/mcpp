// A project's git index: the checkout mcpp makes of it at the reference its entry states, a changed
// url, a removed copy, the copy an earlier mcpp left, its update and its pin, and what a run without
// the network does (mcpp#1116, mcpp#1117, mcpp#1118).
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

using env_list = std::vector<std::pair<std::string, std::optional<std::string>>>;

// git in `dir`; its last line.
std::string git(const fs::path& dir, std::vector<std::string> args) {
    const auto program = s::on_path("git");
    if (!program) skip("git is not installed");
    args.insert(args.begin(), {"-C", dir.string(), "-c", "user.name=test", "-c", "user.email=test@example.invalid"});
    auto r = s::run(*program, args);
    expect(fatal(e2e::succeeded(r))) << "git failed: " << s::text(r);
    return s::last_line(r.out);
}

// `demo.cfg` at one version: a C library whose `cfg_value()` is that version's number.
std::string descriptor(std::string_view version) {
    const auto entry = std::format("{{ [\"{}\"] = {{ url = \"https://example.invalid/cfg.tar.gz\" }} }}", version);
    return std::format(R"(package = {{
    spec = "1", namespace = "demo", name = "cfg", description = "a package of a git index", licenses = {{"MIT"}},
    type = "package",
    xpm = {{ linux = {0}, macosx = {0}, windows = {0} }},
    mcpp = {{ language = "c++23", import_std = false, sources = {{ "src/*.c" }},
             targets = {{ ["cfg"] = {{ kind = "lib" }} }}, deps = {{}} }},
}}
)", entry);
}

// A repository whose history publishes 1.0.0 (tag `v1`), then 2.0.0 in its place.
struct repository {
    fs::path    dir;
    std::string first, second;

    explicit repository(fs::path at) : dir(std::move(at)) {
        fs::create_directories(dir);
        git(dir, {"init", "--quiet", "-b", "main"});
        first = publish("1.0.0");
        git(dir, {"tag", "v1"});
        second = publish("2.0.0");
    }
    std::string publish(std::string_view version) const {
        s::project(dir, {{"pkgs/d/demo.cfg.lua", descriptor(version)}});
        git(dir, {"add", "-A"});
        git(dir, {"commit", "--quiet", "-m", std::format("cfg {}", version)});
        return git(dir, {"rev-parse", "HEAD"});
    }
    std::string url() const { return "file://" + std::string(dir.string().starts_with('/') ? "" : "/") + dir.generic_string(); }
};

// What the stand-in does: the builtin index is its to update, and holds nothing to install.
constexpr std::string_view publishes_nothing = R"SH(case " $* " in *" sync_index "*)
    dest=$(printf '%s' "$4" | sed -n 's/.*"dest":"\([^"]*\)".*/\1/p')
    mkdir -p "$dest/pkgs/f"
    echo 'package = { spec = "1", name = "fixture", type = "package" }' > "$dest/pkgs/f/fixture.lua"
    printf '[index]\nspec = "1"\nmin_mcpp = "0.0.1"\n' > "$dest/index.toml" ;;
esac
)SH";
constexpr std::string_view answers_well = R"SH(case " $* " in *" interface "*) echo '{"kind":"result","exitCode":0}' ;; esac
exit 0
)SH";

// A project that uses `demo.cfg` and answers the version it was built with. The payloads of both
// versions are in its store, so that nothing but the index is fetched.
struct consumer {
    s::project app;
    env_list   env;

    explicit consumer(const fs::path& tmp) : app(tmp / "app", {
        {"src/main.cpp", "import std;\nextern \"C\" int cfg_value(void);\nint main() { std::println(\"cfg={}\", cfg_value()); }\n"},
        {".mcpp/.xlings/data/xpkgs/demo.cfg/1.0.0/src/cfg.c", "int cfg_value(void) { return 1; }\n"},
        {".mcpp/.xlings/data/xpkgs/demo.cfg/2.0.0/src/cfg.c", "int cfg_value(void) { return 2; }\n"}}) {
        const auto home = s::case_home(s::home::inherited);
        s::stand_in_store(tmp / "xlings");
        s::reuse_stand_in(home, tmp / "xlings", std::format("{}{}", publishes_nothing, answers_well));
        env.push_back(s::reusing);
    }
    void declares(std::string_view version, std::string_view entry) const {
        app.write("mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n\n"
                                           "[dependencies.demo]\ncfg = \"{}\"\n\n[indices]\ndemo = {{ {} }}\n", version, entry));
    }
    e2e::outcome mcpp(std::vector<std::string> args, env_list more = {}) const {
        auto all = env;
        all.insert(all.end(), more.begin(), more.end());
        return app.mcpp(std::move(args), {.where = s::home::inherited, .env = std::move(all)});
    }
    // Builds and runs; the version's number, and whether the index was fetched.
    void answers(int value, bool fetched, std::string_view why) const {
        const auto r = mcpp({"run"});
        expect(fatal(e2e::succeeded(r))) << why << ":\n" << s::text(r);
        expect(e2e::contains(r.out, std::format("cfg={}", value))) << why << ":\n" << s::text(r);
        expect(eq(s::text(r).contains("Fetching index `demo`"), fetched)) << why << ":\n" << s::text(r);
    }
    fs::path copy() const { return app.at(".mcpp/indices/demo"); }
};

E2E git_index{"git-index", s::home_fixture, [] {
    "1116 a git index is read at the reference its entry states"_test[s::gcc][s::fresh_sandbox] = [] {
        // mcpp#1116. The provider cloned the repository and read its head whatever the entry said: a
        // package of the pinned commit was not found, and one published after it was.
        const auto tmp = s::case_dir();
        const repository index{tmp / "index"};
        const consumer app{tmp};
        const auto at = [&](std::string_view reference) { return std::format("url = \"{}\", {}", index.url(), reference); };

        app.declares("1.0.0", at(std::format("rev = \"{}\"", index.first)));
        app.answers(1, true, "a rev");
        expect(git(app.copy(), {"rev-parse", "HEAD"}) == index.first);
        app.answers(1, false, "a copy that is here is not fetched again");

        app.declares("1.0.0", at("tag = \"v1\""));
        app.answers(1, true, "a tag");
        app.declares("2.0.0", at("branch = \"main\""));
        app.answers(2, true, "a branch");
        expect(git(app.copy(), {"rev-parse", "HEAD"}) == index.second);
        // A short rev, and what only the commit after it publishes.
        app.declares("^2.0.0", at(std::format("rev = \"{}\"", index.first.substr(0, 10))));
        const auto r = app.mcpp({"build"});
        expect(fatal(r.started && r.status != 0)) << "a version the pinned index does not publish was used: " << s::text(r);
    };

    "1117 a changed url and a removed copy are fetched"_test[s::gcc][s::fresh_sandbox] = [] {
        // mcpp#1117: the copy of the old url answered for the new one. mcpp#1118: a copy that was
        // removed was not fetched again, and its packages were not found.
        const auto tmp = s::case_dir();
        const repository index{tmp / "index"};
        git(tmp, {"clone", "--quiet", index.dir.string(), (tmp / "mirror").string()});
        git(tmp / "mirror", {"reset", "--quiet", "--hard", index.first});
        const consumer app{tmp};

        app.declares("2.0.0", std::format("url = \"{}\"", index.url()));
        app.answers(2, true, "the default branch");
        app.declares("1.0.0", std::format("url = \"file://{}\"", (tmp / "mirror").generic_string()));
        app.answers(1, true, "another url");
        // Without `target/`: a build that is up to date reads no index.
        fs::remove_all(app.copy());
        fs::remove_all(app.app.at("target"));
        app.answers(1, true, "a removed copy");
        // The link an earlier mcpp's provider made to a repository of this machine: replaced, and
        // the repository it led to is as it was.
        fs::remove_all(app.copy());
        fs::remove_all(app.app.at("target"));
        fs::create_directory_symlink(index.dir, app.copy());
        app.answers(1, true, "a link in the copy's place");
        expect(fs::is_regular_file(index.dir / "pkgs/d/demo.cfg.lua")) << "what the link led to was removed";
        expect(!fs::exists(index.dir / ".git/mcpp-index")) << "the project wrote into the repository";
    };

    "an earlier copy is used, and update and pin move it"_test[s::gcc][s::fresh_sandbox] = [] {
        // The clone mcpp 2026.12.22.2 had its provider make is the declared index: an upgrade
        // fetches nothing and moves no project. `mcpp index update` moves an entry without a pin;
        // `mcpp index pin <name>` without a commit pins the one in use. An update that fails keeps
        // the copy and ends with 1.
        const auto tmp = s::case_dir();
        const repository index{tmp / "index"};
        const consumer app{tmp};
        app.declares("1.0.0", std::format("url = \"{}\"", index.url()));
        fs::create_directories(app.copy().parent_path());
        git(tmp, {"clone", "--quiet", index.url(), app.copy().string()});
        git(app.copy(), {"reset", "--quiet", "--hard", index.first});
        app.answers(1, false, "an earlier mcpp's clone");

        auto r = app.mcpp({"index", "update", "demo"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), index.second.substr(0, 12))) << "the update does not name the commit: " << s::text(r);
        app.declares("2.0.0", std::format("url = \"{}\"", index.url()));
        app.answers(2, false, "after the update");

        const auto away = tmp / "away";
        fs::rename(index.dir, away);
        r = app.mcpp({"index", "update", "demo"});
        expect(r.started && r.status == 1) << "a failed update ended with " << r.status << ": " << s::text(r);
        fs::remove_all(app.app.at("target"));
        app.answers(2, false, "after an update that failed");
        fs::rename(away, index.dir);

        r = app.mcpp({"index", "pin", "demo"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(app.app.read("mcpp.toml"), index.second)) << app.app.read("mcpp.toml");
        index.publish("3.0.0");
        r = app.mcpp({"index", "update", "demo"});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        app.answers(2, false, "a pinned index after an update");
    };

    "without the network a git index is what the project holds"_test[s::gcc][s::fresh_sandbox] = [] {
        // Offline, a held copy serves; one of another url is refused, naming the entry and the
        // remedy, and never read in its place. `[index] auto_refresh = false` names the command.
        const auto tmp = s::case_dir();
        const repository index{tmp / "index"};
        const consumer app{tmp};
        app.declares("2.0.0", std::format("url = \"{}\"", index.url()));
        app.answers(2, true, "the first build");
        auto r = app.mcpp({"build"}, {{"MCPP_OFFLINE", "1"}});
        expect(fatal(e2e::succeeded(r))) << "a held copy does not serve offline: " << s::text(r);

        app.declares("2.0.0", "url = \"https://example.invalid/index.git\"");
        r = app.mcpp({"build"}, {{"MCPP_OFFLINE", "1"}});
        expect(fatal(r.started && r.status != 0)) << "the copy of another url was read: " << s::text(r);
        for (std::string_view w : {"index `demo`", "https://example.invalid/index.git", "offline"})
            expect(e2e::contains(s::text(r), w)) << "missing " << w << ": " << s::text(r);

        const auto home = s::case_home(s::home::inherited);
        const auto stated = s::read_file(home / "config.toml");
        s::project(home, {{"config.toml", "[index]\nauto_refresh = false\n" + stated.substr(stated.find('\n') + 1)}});
        r = app.mcpp({"build"});
        expect(fatal(r.started && r.status != 0)) << s::text(r);
        expect(e2e::contains(s::text(r), "mcpp index update")) << s::text(r);
    };

    "a git index needs no git on the machine"_test[s::fresh_sandbox] = [] {
        // PATH holds what the stand-in needs and no git. mcpp reads a repository itself; the provider is
        // asked for `xim:git` for an address of ssh alone, once, and the program it installed reads that.
        // MCPP_GIT names a program that reads every repository.
        const auto tmp = s::case_dir();
        const repository index{tmp / "index"};
        const char* const path = std::getenv("PATH");
        const auto home = s::case_home(s::home::inherited);
        const auto payload = tmp / "xlings/data/xpkgs/xim-x-git/2.53.0-1";
        const std::string by_ssh = "ssh://demo.invalid/index";
        // A git that says it was used, and knows where the address of ssh leads.
        const auto recorder = std::format("#!/bin/sh\necho \"$*\" >> \"$(dirname \"$0\")/used\"\nPATH=\"{}\" exec git -c \"url.{}.insteadOf={}\" \"$@\"\n",
                                          path ? path : "", index.url(), by_ssh);
        s::project(tmp, {{"recorder", recorder}});
        s::reuse_stand_in(home, tmp / "xlings", std::format(R"SH({3}case " $* " in *install_packages*xim:git*)
    echo asked >> "{1}/asked"
    mkdir -p "{0}/bin"
    cp "{1}/recorder" "{0}/bin/git"
    chmod +x "{0}/bin/git" ;;
*payload_status*xim:git*)
    [ -d "{0}" ] && echo '{{"kind":"data","dataKind":"payload_status","payload":{{"targets":[{{"request":"xim:git@latest","namespace":"xim","name":"git","version":"2.53.0-1","payload_dir":"{0}","origin":"own","complete":true}}]}}}}' ;;
esac
{2})SH", payload.string(), tmp.string(), answers_well, publishes_nothing));
        fs::create_directories(tmp / "bin");
        for (const auto* tool : {"bash", "sh", "env", "mkdir", "chmod", "cat", "cp", "dirname", "sed"})
            if (const auto at = s::on_path(tool)) fs::create_symlink(*at, tmp / "bin" / tool);

        const auto updated = [&](std::string_view name, std::string_view url, env_list more = {}) {
            const s::project app{tmp / name, {
                {"src/main.cpp", "int main() {}\n"},
                {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ndemo = {{ url = \"{}\" }}\n", url)}}};
            env_list env{s::reusing, {"PATH", (tmp / "bin").string()}};
            env.insert(env.end(), more.begin(), more.end());
            const auto r = app.mcpp({"index", "update", "demo"}, {.where = s::home::inherited, .env = std::move(env)});
            expect(fatal(e2e::succeeded(r))) << name << ": " << s::text(r);
            expect(fs::is_regular_file(app.at(".mcpp/indices/demo/pkgs/d/demo.cfg.lua"))) << name << ": " << s::text(r);
        };
        updated("own", index.url());
        expect(!fs::exists(tmp / "asked")) << "a git was asked for";

        updated("ssh", by_ssh);
        updated("ssh-again", by_ssh);
        expect(eq(s::read_file(tmp / "asked"), std::string{"asked\n"})) << "the provider was not asked once";
        expect(s::read_file(payload / "bin/used").contains("clone")) << "another git was used";

        fs::create_directories(tmp / "mine");
        fs::copy_file(tmp / "recorder", tmp / "mine/git");
        fs::permissions(tmp / "mine/git", fs::perms::owner_exec, fs::perm_options::add);
        updated("stated", index.url(), {{"MCPP_GIT", (tmp / "mine/git").string()}});
        expect(s::read_file(tmp / "mine/used").contains("clone")) << "MCPP_GIT was not asked";
    };

    "the files of Git LFS come from a git, which clones the repository once"_test[s::fresh_sandbox] = [] {
        // mcpp checks out the pointers, so a git with git-lfs is asked for the repository. Where git was asked
        // in the first place, as for an address of ssh, its clone has the files. Without git-lfs the run says
        // that the checkout holds the pointers.
        const auto tmp = s::case_dir();
        const repository index{tmp / "index"};
        s::project(index.dir, {{".gitattributes", "*.bin filter=lfs\n"}, {"large.bin", "version https://git-lfs.github.com/spec/v1\n"}});
        git(index.dir, {"add", "-A"});
        git(index.dir, {"commit", "--quiet", "-m", "a large file"});
        s::reuse_stand_in(s::case_home(s::home::inherited), tmp / "xlings", std::format("{}{}", publishes_nothing, answers_well));
        const std::string path = std::getenv("PATH") ? std::getenv("PATH") : "";
        const std::string by_ssh = "ssh://demo.invalid/index";
        // The clones the machine's git makes in one update: a git that writes down what it is asked, knows where
        // the address of ssh leads, and has git-lfs or not.
        const auto clones = [&](std::string_view name, std::string_view url, bool lfs) {
            const auto bin = tmp / name / "bin";
            s::project(bin, {{"git", std::format("#!/bin/sh\necho \"$*\" >> \"{0}/used\"\n[ \"$1\" = lfs ] && exit {1}\n"
                                                 "PATH=\"{2}\" exec git -c \"url.{3}.insteadOf={4}\" \"$@\"\n",
                                                 bin.string(), lfs ? 0 : 1, path, index.url(), by_ssh)}});
            fs::permissions(bin / "git", fs::perms::owner_exec, fs::perm_options::add);
            const s::project app{tmp / name / "app", {
                {"src/main.cpp", "int main() {}\n"},
                {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ndemo = {{ url = \"{}\" }}\n", url)}}};
            const auto r = app.mcpp({"index", "update", "demo"}, {.where = s::home::inherited, .env = {
                s::reusing, {"PATH", std::format("{}:{}", bin.string(), path)}, {"GIT_CONFIG_NOSYSTEM", "1"}, {"GIT_CONFIG_GLOBAL", "/dev/null"}}});
            expect(fatal(e2e::succeeded(r))) << name << ": " << s::text(r);
            expect(fs::is_regular_file(app.at(".mcpp/indices/demo/large.bin"))) << name << ": " << s::text(r);
            expect(eq(s::text(r).contains("Git LFS"), !lfs)) << name << ": " << s::text(r);
            const auto used = s::read_file(bin / "used");
            return std::ranges::count_if(used | std::views::split('\n'), [](auto line) { return std::string_view(line).contains("clone "); });
        };
        expect(eq(clones("own", index.url(), true), 1)) << "the files were not asked for";
        expect(eq(clones("ssh", by_ssh, true), 1)) << "the repository was cloned twice";
        expect(eq(clones("without", index.url(), false), 0)) << "a git without git-lfs brings no file";
    };

    "a reference that is not there is told as that, and leaves no copy"_test[s::fresh_sandbox] = [] {
        const auto tmp = s::case_dir();
        const repository index{tmp / "index"};
        s::reuse_stand_in(s::case_home(s::home::inherited), tmp / "xlings", std::format("{}{}", publishes_nothing, answers_well));
        const s::project app{tmp / "app", {{"src/main.cpp", "int main() {}\n"}}};
        const auto refused = [&](std::string_view entry, std::string_view says) {
            app.write("mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ndemo = {{ {} }}\n", entry));
            const auto r = app.mcpp({"index", "update", "demo"}, {.where = s::home::inherited, .env = {s::reusing}});
            expect(r.started && r.status != 0) << s::text(r);
            expect(e2e::contains(s::text(r), says)) << s::text(r);
            expect(!fs::exists(app.at(".mcpp/indices/demo"))) << "a failed fetch leaves a copy";
        };
        refused(std::format("url = \"{}\", branch = \"none\"", index.url()), "git branch 'none' not found");
        refused(std::format("url = \"{}\", tag = \"v9\"", index.url()), "has no `v9`");
    };

    "what the network fails is asked for again, and a server's answer is not"_test[s::fresh_sandbox] = [] {
        // The requests of a server that is out of order for a while, and of one that has no such repository. The
        // second is asked for once more by the machine's git, which may know a login.
        std::atomic<int> requests{0};
        std::atomic<int> code{503};
        s::local_server server([&](s::connection& c) {
            if (c.receive_until("\r\n\r\n").empty()) return;
            ++requests;
            (void)c.send(std::format("HTTP/1.1 {} Refused\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", code.load()));
        });
        const auto tmp = s::case_dir();
        s::reuse_stand_in(s::case_home(s::home::inherited), tmp / "xlings", std::format("{}{}", publishes_nothing, answers_well));
        const s::project app{tmp / "app", {
            {"src/main.cpp", "int main() {}\n"},
            {"mcpp.toml", std::format("[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[indices]\ndemo = {{ url = \"http://127.0.0.1:{}/index\" }}\n", server.port())}}};
        env_list env{s::reusing, {"GIT_TERMINAL_PROMPT", "0"}, {"NO_PROXY", "*"}, {"no_proxy", "*"}};
        for (std::string_view v : {"HTTPS_PROXY", "https_proxy", "HTTP_PROXY", "http_proxy", "ALL_PROXY", "all_proxy"}) env.emplace_back(v, "");
        const auto asked = [&](int answer) {
            code = answer;
            requests = 0;
            const auto r = app.mcpp({"index", "update", "demo"}, {.where = s::home::inherited, .env = env});
            expect(r.started && r.status != 0) << s::text(r);
            return requests.load();
        };
        expect(eq(asked(503), 3)) << "a step the network fails";
        expect(le(asked(404), 2)) << "a repository that is not there";
    };
}};

} // namespace
