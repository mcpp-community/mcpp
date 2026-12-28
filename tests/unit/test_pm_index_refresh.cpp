// The judgement table of mcpp.pm.index_refresh, row by row.
//
// The contract of #315 and #1127: when the local copy of the package index does not answer, the index is refreshed and
// asked again, whatever the namespace of the package; the opt-outs, the debounce and one sync per run decide the rest.
// The rows worth staring at:
//
//   AMissOfAnyNamespaceRefreshes — a refresh used to be asked only for the namespaces mcpp defines, and a home that had
//     never fetched the index refused `mcpp.plugins` and `marzer.tomlplusplus` for want of it.
//   AnAbsentIndexIsFetchedWhateverWasJustDone — an absent index has nothing to debounce against.
//   AProjectsOwnIndexIsReadAsItIs — the package index cannot answer for a namespace a project's index serves.
//
// What a miss never is: a dependency the resolver finds on disk (its bare-name rung included) does not reach this
// module. tests/e2e/index/refresh.cpp holds that half.


import std;
import mcpplibs.mtest;
import mcpp.config;
import mcpp.pm.dep_spec;
import mcpp.pm.index_refresh;
import mcpp.pm.index_route;
import mcpp.pm.index_spec;
import mcpp.provider.xlings;
import mcpp.ui;   // when the command began

using namespace mcpplibs::mtest;

namespace {

using mcpp::pm::RefreshReason;

// A throwaway MCPP_HOME whose layout matches what the builtin registry reader
// walks: <home>/data/<index>/pkgs/<initial>/<name>.lua
struct FakeRegistry {
    std::filesystem::path home;

    explicit FakeRegistry(std::string_view tag) {
        home = std::filesystem::temp_directory_path()
             / std::format("mcpp-index-refresh-{}-{}", tag,
                           std::filesystem::hash_value(
                               std::filesystem::path(std::string(tag))));
        std::filesystem::remove_all(home);
        std::filesystem::create_directories(home / "data" / "mcpplibs" / "pkgs");
    }
    ~FakeRegistry() { std::error_code ec; std::filesystem::remove_all(home, ec); }

    std::filesystem::path index_dir() const { return home / "data" / "mcpplibs"; }

    // Age the refresh marker by writing it and back-dating it.
    void mark_refreshed(std::chrono::milliseconds ago = std::chrono::milliseconds{0}) {
        auto marker = index_dir() / ".mcpp-index-updated";
        std::ofstream(marker) << "ok\n";
        std::error_code ec;
        std::filesystem::last_write_time(
            marker, std::filesystem::file_time_type::clock::now() - ago, ec);
    }

    void remove_index() { std::filesystem::remove_all(index_dir()); }

    mcpp::provider::xlings::Env env() const { return mcpp::provider::xlings::Env{ .home = home }; }

    mcpp::config::GlobalConfig config() const {
        mcpp::config::GlobalConfig cfg;
        cfg.registryDir = home;
        return cfg;
    }
};

using Coordinates = std::vector<mcpp::pm::DependencyCoordinate>;

mcpp::pm::RefreshDecision decide(const mcpp::pm::IndexRoute& route, std::string_view ns, std::string_view name,
                                 const mcpp::provider::xlings::Env& env, mcpp::pm::RefreshPolicy policy = {},
                                 RefreshReason why = RefreshReason::DescriptorMiss) {
    return mcpp::pm::decide_after_miss(
        route, Coordinates{{ .namespace_ = std::string(ns), .shortName = std::string(name) }}, env, policy,
        std::format("{}.{}@1.0.0", ns, name), why);
}

} // namespace

UTest a_miss_of_any_namespace_refreshes{"PmIndexRefresh/AMissOfAnyNamespaceRefreshes", [] {
    FakeRegistry reg("anynamespace");
    reg.mark_refreshed(std::chrono::hours{99});
    mcpp::pm::IndexMap indices;
    auto cfg = reg.config();
    mcpp::pm::IndexRoute route{ &indices, "/nowhere", &cfg };

    for (auto ns : { "mcpplibs", "compat", "mcpp", "marzer", "xim" }) {
        const auto d = decide(route, ns, "thing", reg.env());
        expect(eq(d.reason, RefreshReason::DescriptorMiss)) << "namespace: " << ns;
        expect(bool(d.shouldRefresh)) << "namespace: " << ns;
        expect(eq(d.subject, std::format("{}.thing@1.0.0", ns)));
    }
}};

UTest an_absent_index_is_fetched_whatever_was_just_done{"PmIndexRefresh/AnAbsentIndexIsFetchedWhateverWasJustDone", [] {
    FakeRegistry reg("coldstart");
    reg.mark_refreshed(std::chrono::seconds{5});
    reg.remove_index();      // the marker goes with it: no local index at all
    mcpp::pm::IndexMap indices;
    auto cfg = reg.config();
    mcpp::pm::IndexRoute route{ &indices, "/nowhere", &cfg };

    for (auto ns : { "mcpplibs", "mcpp", "marzer" }) {
        const auto d = decide(route, ns, "thing", reg.env());
        expect(eq(d.reason, RefreshReason::IndexAbsent)) << "namespace: " << ns;
        expect(bool(d.shouldRefresh)) << "namespace: " << ns;
    }
}};

UTest a_projects_own_index_is_read_as_it_is{"PmIndexRefresh/AProjectsOwnIndexIsReadAsItIs", [] {
    FakeRegistry reg("ownindex");
    reg.mark_refreshed(std::chrono::hours{99});
    mcpp::pm::IndexMap indices;
    indices["acme"]  = mcpp::pm::IndexSpec{ .name = "acme", .url = "https://x/y" };
    indices["local"] = mcpp::pm::IndexSpec{ .name = "local", .path = reg.home / "nowhere" };
    auto cfg = reg.config();
    mcpp::pm::IndexRoute route{ &indices, "/nowhere", &cfg };

    for (auto ns : { "acme", "local" }) {
        const auto d = decide(route, ns, "widget", reg.env());
        expect(eq(d.reason, RefreshReason::SuppressedProjectIndex)) << "namespace: " << ns;
        expect(!d.shouldRefresh) << "namespace: " << ns;
    }
    // An overlay adds packages to a namespace the package index serves: what the overlay lacks is the index's to answer.
    indices["mcpplibs"] = mcpp::pm::IndexSpec{ .name = "mcpplibs", .path = reg.home / "nowhere", .overlay = true };
    expect(bool(decide(route, "mcpplibs", "widget", reg.env()).shouldRefresh));
}};

UTest the_reason_given_is_the_question_that_missed{"PmIndexRefresh/TheReasonGivenIsTheQuestionThatMissed", [] {
    FakeRegistry reg("why");
    reg.mark_refreshed(std::chrono::hours{99});
    mcpp::pm::IndexMap indices;
    auto cfg = reg.config();
    mcpp::pm::IndexRoute route{ &indices, "/nowhere", &cfg };
    expect(eq(decide(route, "mcpplibs", "widget", reg.env(), {}, RefreshReason::VersionMiss).reason, RefreshReason::VersionMiss));
    reg.remove_index();
    expect(eq(decide(route, "mcpplibs", "widget", reg.env(), {}, RefreshReason::VersionMiss).reason, RefreshReason::IndexAbsent));
}};

// ─── The policy ──────────────────────────────────────────────────────────

UTest decide_for_miss_honours_the_same_opt_outs_and_debounce{"PmIndexRefresh/DecideForMissHonoursTheSameOptOutsAndDebounce", [] {
    FakeRegistry reg("formiss");
    reg.mark_refreshed(std::chrono::hours{99});
    auto env = reg.env();

    mcpp::pm::RefreshPolicy allowed;
    expect(bool(mcpp::pm::decide_for_miss(allowed, env, "pkg").shouldRefresh));

    mcpp::pm::RefreshPolicy offline; offline.offline = true;
    expect(eq(mcpp::pm::decide_for_miss(offline, env, "pkg").reason, RefreshReason::SuppressedOffline));

    mcpp::pm::RefreshPolicy disabled; disabled.autoRefresh = false;
    expect(eq(mcpp::pm::decide_for_miss(disabled, env, "pkg").reason, RefreshReason::SuppressedDisabled));

    // Two typos in a row must not buy two multi-repo syncs.
    reg.mark_refreshed(std::chrono::seconds{5});
    expect(eq(mcpp::pm::decide_for_miss(allowed, env, "pkg").reason, RefreshReason::SuppressedDebounce));
}};

// A refresh by another process while this one read: the copy it read was replaced, and what is there now is asked. An
// index refreshed before this command began was read whole, and its miss stands.
UTest a_miss_beside_another_process_refresh_is_asked_again{"PmIndexRefresh/AMissBesideAnotherProcessRefreshIsAskedAgain", [] {
    FakeRegistry reg("beside");
    auto env = reg.env();
    const auto running = std::chrono::ceil<std::chrono::seconds>(std::chrono::steady_clock::now() - mcpp::ui::command_start());
    mcpp::pm::RefreshPolicy policy;
    policy.debounceSeconds = running.count() + 600;

    reg.mark_refreshed();
    auto d = mcpp::pm::decide_for_miss(policy, env, "pkg");
    expect(!d.shouldRefresh && d.askAgain);
    expect(eq(d.reason, RefreshReason::SuppressedDebounce));

    // Refreshed before the command began, by less than a second too: the command read that index.
    const auto since = [] { return std::chrono::ceil<std::chrono::milliseconds>(std::chrono::steady_clock::now() - mcpp::ui::command_start()); };
    for (const std::chrono::milliseconds before : {std::chrono::milliseconds{50}, std::chrono::milliseconds{300'000}}) {
        reg.mark_refreshed(since() + before);
        d = mcpp::pm::decide_for_miss(policy, env, "pkg");
        expect(!d.shouldRefresh && !d.askAgain) << before;
    }

    reg.mark_refreshed(running + std::chrono::hours{99});
    d = mcpp::pm::decide_for_miss(policy, env, "pkg");
    expect(d.shouldRefresh && d.askAgain);
    policy.offline = true;
    expect(!mcpp::pm::decide_for_miss(policy, env, "pkg").askAgain);
}};
