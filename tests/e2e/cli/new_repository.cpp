// `mcpp new` and the new project's version control (design 2026-11-27 §3.8, mcpp#1038): a project
// made alone is a git repository with no commit; one made inside another tree is that tree's unless
// `--vcs git` asks; `--vcs none` and config.toml's `[new] vcs` make none; without git the project is
// made and the missing repository reported, or refused when `--vcs git` asked for it.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

using Env = std::vector<std::pair<std::string, std::optional<std::string>>>;

// `mcpp new` as a user types it -- not through the kit, which states `--vcs none` -- in an empty
// home of the case, which states nothing about version control.
e2e::outcome plain_new(const fs::path& cwd, std::vector<std::string> args, Env env = {}) {
    args.insert(args.begin(), "new");
    env.push_back({"MCPP_HOME", s::another_home(s::home::fresh).string()});
    return s::run(s::mcpp_path(), args, cwd, env);
}

std::string git(const fs::path& dir, std::vector<std::string> args, Env env = {}) {
    const auto program = s::on_path("git");
    if (!program) skip("git is not installed");
    args.insert(args.begin(), {"-C", dir.string()});
    auto r = s::run(*program, args, {}, std::move(env));
    return s::last_line(r.out);
}

bool repository(const fs::path& dir) { return fs::exists(dir / ".git"); }

// Three places a project is made inside another tree: a git work tree, a workspace, a project.
std::vector<fs::path> enclosing_places(const fs::path& base) {
    const auto tree = base / "tree", workspace = base / "workspace", project = base / "project";
    fs::create_directories(tree);
    (void)git(tree, {"init", "--quiet"});
    fs::create_directories(workspace);
    std::ofstream(workspace / "mcpp.toml") << "[workspace]\nmembers = []\n";
    fs::create_directories(project);
    std::ofstream(project / "mcpp.toml") << "[package]\nname = \"outer\"\nversion = \"0.1.0\"\n";
    return {tree, workspace, project};
}

E2E new_repository{"new-repository", [] {
    "a project made alone is a repository with no commit, on git's branch"_test[s::git] = [] {
        const auto dir = s::case_dir();
        const auto config = dir / "gitconfig";
        std::ofstream(config) << "[init]\n\tdefaultBranch = trunk\n";
        const Env gitEnv{{"GIT_CONFIG_GLOBAL", config.string()}, {"GIT_CONFIG_NOSYSTEM", "1"}};
        const auto r = plain_new(dir, {"alpha"}, gitEnv);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(fatal(repository(dir / "alpha")));
        expect(e2e::contains(r.err, "git repository, branch trunk")) << r.err;
        expect(git(dir / "alpha", {"symbolic-ref", "--short", "HEAD"}, gitEnv) == "trunk");
        expect(git(dir / "alpha", {"rev-list", "--all", "--count"}) == "0") << "a commit was made";
        expect(git(dir / "alpha", {"status", "--porcelain"}) != "") << "the files were added";
    };

    "a project made where git states no initial branch is on main"_test[s::git] = [] {
        // design 2026-12-06 §4.4: git's own default (`master` before git 3) is not the branch a
        // new project starts on; a configuration that states one still decides.
        const auto dir = s::case_dir();
        const auto config = dir / "gitconfig";
        std::ofstream(config) << "[user]\n\tname = e2e\n";
        const Env gitEnv{{"GIT_CONFIG_GLOBAL", config.string()}, {"GIT_CONFIG_NOSYSTEM", "1"}};
        const auto r = plain_new(dir, {"beta"}, gitEnv);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(r.err, "✓  Created bin package beta in ./beta   git repository, branch main")) << r.err;
        expect(e2e::contains(r.err, "tip: `cd beta && mcpp run`")) << r.err;
        expect(git(dir / "beta", {"symbolic-ref", "--short", "HEAD"}, gitEnv) == "main");
    };

    "a project made inside another tree has no repository of its own"_test[s::git] = [] {
        for (const auto& place : enclosing_places(s::case_dir())) {
            const auto r = plain_new(place, {"inner"});
            expect(fatal(e2e::succeeded(r))) << place << s::text(r);
            expect(!repository(place / "inner")) << place;
            expect(!e2e::contains(r.err, "Initialized")) << place;
        }
    };

    "--vcs git makes one there, and names the tree it is inside"_test[s::git] = [] {
        for (const auto& place : enclosing_places(s::case_dir())) {
            const auto r = s::mcpp({"new", "inner", "--vcs", "git"}, place);
            expect(fatal(e2e::succeeded(r))) << place << s::text(r);
            expect(repository(place / "inner")) << place;
            expect(e2e::contains(r.err, "is inside")) << place << r.err;
        }
    };

    "--vcs none, and config.toml's [new] vcs, make none"_test = [] {
        const auto dir = s::case_dir();
        expect(fatal(e2e::succeeded(s::mcpp({"new", "plain", "--vcs", "none"}, dir))));
        expect(!repository(dir / "plain"));
        const auto home = s::another_home(s::home::fresh);
        std::ofstream(home / "config.toml") << "[new]\nvcs = \"none\"\n";
        const auto r = s::run(s::mcpp_path(), {"new", "configured"}, dir, {{"MCPP_HOME", home.string()}});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(!repository(dir / "configured"));
        e2e::expect_diagnostic("--vcs 'svn': expected git or none");
        const auto bad = s::mcpp({"new", "other", "--vcs", "svn"}, dir);
        expect(bad.status == 2) << s::text(bad);
    };

    "without git the project is made and the missing repository said, or refused when asked"_test[s::unix_shell] = [] {
        const auto dir = s::case_dir();
        const auto empty = dir / "no-git";
        fs::create_directories(empty);
        e2e::expect_diagnostic("was created without a repository");
        e2e::expect_diagnostic("was created, but it is not a repository");
        const auto quiet = plain_new(dir, {"unversioned"}, {{"PATH", empty.string()}});
        expect(fatal(e2e::succeeded(quiet))) << s::text(quiet);
        expect(fs::exists(dir / "unversioned" / "mcpp.toml"));
        expect(e2e::contains(quiet.err, "was created without a repository")) << quiet.err;
        const auto asked = s::mcpp({"new", "versioned", "--vcs", "git"}, dir, {.env = {{"PATH", empty.string()}}});
        expect(asked.status != 0) << s::text(asked);
        expect(fs::exists(dir / "versioned" / "mcpp.toml")) << "the project was not kept";
        expect(e2e::contains(asked.err, "[vcs-unavailable]")) << asked.err;
    };

    "GIT_DIR naming another repository does not move the new one"_test[s::git] = [] {
        const auto dir = s::case_dir();
        const auto other = dir / "other";
        fs::create_directories(other);
        (void)git(other, {"init", "--quiet"});
        const auto r = plain_new(dir, {"zeta"}, {{"GIT_DIR", (other / ".git").string()},
                                                 {"GIT_WORK_TREE", other.string()}});
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(repository(dir / "zeta"));
        expect(git(other, {"status", "--porcelain"}) == "") << "the other repository was written";
    };
}};

}  // namespace
