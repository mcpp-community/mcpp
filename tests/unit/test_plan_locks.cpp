// The locks of a configuration's directory (design 2026-11-27 §3.7.1, SPEC-011 §2 items 7 to
// 10): a plan is named by its members as a set, the directory is held shared by plans and alone
// by what changes it as a whole, and a plan's lock excludes a second command of the plan.
import std;
import mcpplibs.mtest;
import mcpp.build.dirlock;

using namespace mcpplibs::mtest;
namespace dirlock = mcpp::build::dirlock;

namespace {
struct Tmp {
    std::filesystem::path path;
    Tmp() {
        path = std::filesystem::temp_directory_path()
             / std::format("mcpp_plan_locks_test_{}", std::random_device{}());
        std::filesystem::create_directories(path);
    }
    ~Tmp() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};
}  // namespace

UTest a_plan_is_named_by_its_members_as_a_set{"PlanLocks/APlanIsNamedByItsMembersAsASet", [] {
    const auto ab = dirlock::plan_state_dir("a\x1e" "b");
    expect(eq(ab, dirlock::plan_state_dir("b\x1e" "a")));
    expect(ne(ab, dirlock::plan_state_dir("a")));
    expect(ne(ab, dirlock::plan_state_dir("a\x1e" "b\x1e" "c")));
    expect(eq(ab.parent_path(), std::filesystem::path("plans")));
    expect(eq(ab.filename().string().size(), std::size_t{16}));
}};

UTest a_wait_names_the_plans_members{"PlanLocks/AWaitNamesThePlansMembers", [] {
    expect(eq(dirlock::plan_named("a"), std::string("the plan of member 'a'")));
    expect(eq(dirlock::plan_named("a\x1e" "libs/b"), std::string("the plan of members 'a', 'libs/b'")));
    expect(eq(dirlock::plan_named(""), std::string("the plan of this package")));
}};

// Held in this process, a lock is shared by every use of it (a run that builds and then packs one
// configuration), and a shared hold does not stand for an exclusive one.
UTest a_process_holds_each_lock_once{"PlanLocks/AProcessHoldsEachLockOnce", [] {
    Tmp dir;
    auto shared = dirlock::acquire(dir.path, true);
    expect(fatal(shared.has_value()));
    auto again = dirlock::acquire(dir.path, true);
    expect(fatal(again.has_value()));
    expect(eq(shared->get(), again->get()));
    const auto stateDir = dirlock::plan_state_dir("a");
    auto plan = dirlock::acquire_plan(dir.path, stateDir, dirlock::plan_named("a"));
    expect(fatal(plan.has_value()));
    expect(std::filesystem::is_regular_file(dir.path / stateDir / ".mcpp-plan.lock"));
    auto planAgain = dirlock::acquire_plan(dir.path, stateDir, dirlock::plan_named("a"));
    expect(fatal(planAgain.has_value()));
    expect(eq(plan->get(), planAgain->get()));
}};
