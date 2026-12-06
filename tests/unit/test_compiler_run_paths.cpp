import std;
import mcpplibs.mtest;
import mcpplibs.os.error;
import mcpplibs.os.fs;
import mcpp.build.schedule.run_paths;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;
namespace paths = mcpp::build::schedule::run_paths;

namespace {
struct Workspace {
    fs::path root = fs::temp_directory_path() / std::format("mcpp-run-path-{:08x}", std::random_device{}());
    Workspace() { fs::create_directories(root / "project/target/triple/configuration"); }
    ~Workspace() { std::error_code ec; fs::remove_all(root, ec); }
    fs::path alias(std::string_view name) {
        const auto link = root / name;
        std::error_code ec;
        fs::create_directory_symlink(root / "project", link, ec);
        if (ec) skip("directory symlink unavailable");
        return fs::absolute(link).lexically_normal();
    }
};
}

UTest workspace_alias_keeps_operational_spelling{"CompilerRunPaths/WorkspaceAliasKeepsOperationalSpelling", [] {
    Workspace w;
    const auto given = w.alias("alias");
    const auto output = given / "target/triple/configuration";
    const auto location = paths::locate_runs(output);
    expect(fatal(bool(location)));
    expect(eq(location->work, given));
    expect(eq(location->root.parent_path().parent_path().parent_path(), given));
    expect(eq(location->canonical, fs::weakly_canonical(output)));
    expect(ne(location->work, fs::weakly_canonical(given)));
}};

UTest two_aliases_share_the_actual_gate{"CompilerRunPaths/TwoAliasesShareTheActualGate", [] {
    Workspace w;
    const auto first = paths::locate_runs(w.alias("first") / "target/triple/configuration");
    const auto second = paths::locate_runs(w.alias("second") / "target/triple/configuration");
    expect(fatal(first && second));
    expect(eq(first->canonical, second->canonical));
    expect(eq(first->root.filename(), second->root.filename()));
    fs::create_directories(first->root);
    expect(fs::equivalent(first->root, second->root));
    using Lock = mcpplibs::os::fs::lock;
    {
        auto held = Lock::acquire(first->root / "gate.lock", Lock::kind::exclusive, false);
        expect(fatal(bool(held)));
        auto busy = Lock::acquire(second->root / "gate.lock", Lock::kind::exclusive, false);
        expect(fatal(!busy));
        expect(eq(busy.error().code, mcpplibs::os::errc::again));
    }
    expect(bool(Lock::acquire(second->root / "gate.lock", Lock::kind::exclusive, false)));
}};

UTest redirected_outputs_keep_state_beside_target{"CompilerRunPaths/RedirectedOutputsKeepStateBesideTarget", [] {
    Workspace w;
    fs::create_directories(w.root / "cache/configuration");
    const auto target = w.root / "project/target/redirected";
    std::error_code ec;
    fs::create_directory_symlink(w.root / "cache", target, ec);
    if (ec) skip("directory symlink unavailable");
    const auto location = paths::locate_runs(target / "configuration");
    expect(fatal(bool(location)));
    expect(eq(location->work, fs::absolute(w.root / "project").lexically_normal()));
    expect(eq(location->canonical, fs::weakly_canonical(w.root / "cache/configuration")));
    expect(eq(location->root.parent_path(), location->work / ".mcpp/compiler-runs"));
}};

UTest plans_and_configurations_remain_distinct{"CompilerRunPaths/PlansAndConfigurationsRemainDistinct", [] {
    Workspace w;
    const auto given = w.alias("alias");
    const auto first = paths::locate_runs(given / "target/triple/configuration");
    const auto second = paths::locate_runs(given / "target/triple/another");
    expect(fatal(first && second));
    expect(ne(first->root, second->root));
    const auto a = paths::plan_runs_root(*first, "plans/a");
    const auto b = paths::plan_runs_root(*first, "plans/b");
    expect(ne(a, b));
    expect(eq(a.parent_path(), first->root.parent_path()));
    expect(eq(paths::plan_runs_root(*first, "plans/./a"), a));
}};

UTest nonstandard_layout_keeps_given_parent{"CompilerRunPaths/NonstandardLayoutKeepsGivenParent", [] {
    Workspace w;
    const auto parent = w.alias("alias") / "custom";
    const auto location = paths::locate_runs(parent / "configuration");
    expect(fatal(bool(location)));
    expect(eq(location->work, parent));
    expect(eq(location->canonical, fs::weakly_canonical(parent / "configuration")));
}};
