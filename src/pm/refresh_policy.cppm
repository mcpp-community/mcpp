// mcpp.pm.refresh_policy -- the policy half of "may this run refresh a package
// index now?", in a module the package fetcher can import.
//
// WHY THIS IS NOT PART OF mcpp.pm.index_refresh. That module answers the whole
// question for a dependency, and to do so it reads descriptors through
// mcpp.pm.index_route, which imports the fetcher. The fetcher could therefore
// not ask it, and it asked a second derivation instead:
// `ensure_official_package_index_fresh` before an install, and a bare
// `update_index` before a retry. Neither consulted `[index] auto_refresh`,
// which docs/05 documents as "never refresh the index automatically"
// (mcpp-community/mcpp#648 A5). The opt-outs, the debounce, the one-sync-per-
// process guard and the sync itself live here, and every caller that refreshes
// an index goes through `decide_for_miss` and then `apply`.

export module mcpp.pm.refresh_policy;

import std;
import mcpp.config;
import mcpp.provider;

export namespace mcpp::pm {

// Why a refresh was, or was not, triggered. Every value is user-visible under
// `-v`, and the Suppressed* ones are the interesting half when diagnosing
// "why did/didn't mcpp go to the network".
enum class RefreshReason {
    None,                   // resolvable locally — the steady state, zero network
    IndexAbsent,            // no local index at all (cold start)
    DescriptorMiss,         // package unknown to the local index
    InstallMiss,            // the provider could not find what the local index names
    VersionMiss,            // package known, constraint unsatisfiable locally
    SuppressedOffline,      // --offline / MCPP_OFFLINE
    SuppressedDisabled,     // [index] auto_refresh = false
    SuppressedDebounce,     // refreshed moments ago; upstream simply lacks it
    SuppressedProjectIndex, // a project's own index answers, and it is read as it is
    SuppressedIndexUnusable,// the index that would answer is too new to read
};

struct RefreshPolicy {
    bool         offline     = false;
    bool         autoRefresh = true;
    // Shared with the xim install gate — one constant, one rationale, in the
    // leaf module both layers can see (mcpp::xlings).
    std::int64_t debounceSeconds = mcpp::provider::kIndexRefreshDebounceSeconds;
};

struct RefreshDecision {
    bool          shouldRefresh = false;
    // Whether the question is worth asking once more after `apply`: the index was refreshed for
    // it, or another process refreshed it since this command began. A refresh renames the new
    // tree into place and removes the old one, so what missed may have read the copy that went,
    // or the part of it that was left.
    bool          askAgain      = false;
    RefreshReason reason        = RefreshReason::None;
    std::string   subject;      // "mcpplibs:fmt@^1.3" — for logs and errors
};

// Human tail for the status line: "package index — <subject> <reason_text>".
std::string_view reason_text(RefreshReason r);

// flag > env > config. `offlineFlag` is the parsed `--offline`.
RefreshPolicy policy_for(const mcpp::config::GlobalConfig& cfg);

// For a caller whose question the package index did not answer: may it be
// refreshed now? Keeps the opt-outs in one place rather than re-tested at each
// call site.
//
// `why` is what the status line says: DescriptorMiss for a descriptor the
// local index lacks, VersionMiss for a constraint no version it lists meets,
// InstallMiss after an install the provider failed for want of the package (the
// descriptor is local; the index may predate it). A home with no index says so
// (IndexAbsent) whatever was asked, and has nothing to debounce against.
RefreshDecision decide_for_miss(const RefreshPolicy&     policy,
                                const mcpp::provider::Location& env,
                                std::string_view         subject,
                                RefreshReason            why = RefreshReason::DescriptorMiss);

// Run the sync a decision asked for. At most ONE per process: a build whose
// deps miss for the same reason should pay one sync, not one per dep.
// Returns an error only when the sync itself failed; callers decide whether
// that is fatal (it is not, if the build can still resolve locally).
std::expected<void, std::string> apply(const RefreshDecision& d,
                                       const mcpp::provider::Location& env);

// Explicit user intent (`mcpp update`): ignores debounce and the once-per-
// process guard. Still refuses when offline, and says so.
std::expected<void, std::string> force_refresh(const mcpp::provider::Location& env);

// One line of advisory context for a resolution failure: what the index is and
// how old it is. Never a gate — only ever appended to an error the user is
// already seeing.
std::string staleness_note(const mcpp::provider::Location& env);

} // namespace mcpp::pm

module :private;

import mcpp.log;
import mcpp.effects;
import mcpp.pm.index_contract;
import mcpp.ui;
import mcpp.provider.select;

namespace mcpp::pm {

namespace {

// One sync per process, however many dependencies ask for one.
bool g_refreshed_this_process = false;

std::string age_phrase(std::int64_t s) {
    if (s < 0)      return "never refreshed";
    if (s < 90)     return std::format("refreshed {}s ago", s);
    if (s < 5400)   return std::format("refreshed {}m ago", s / 60);
    if (s < 172800) return std::format("refreshed {}h ago", s / 3600);
    return std::format("refreshed {}d ago", s / 86400);
}

} // namespace

std::string_view reason_text(RefreshReason r) {
    switch (r) {
        case RefreshReason::None:                   return "resolvable locally";
        case RefreshReason::IndexAbsent:            return "needs it, and this home has none yet";
        case RefreshReason::DescriptorMiss:         return "not found locally";
        case RefreshReason::InstallMiss:            return "could not be installed; the index may predate it";
        case RefreshReason::VersionMiss:            return "not satisfiable locally";
        case RefreshReason::SuppressedOffline:      return "offline mode";
        case RefreshReason::SuppressedDisabled:     return "[index] auto_refresh = false";
        case RefreshReason::SuppressedDebounce:     return "index was just refreshed";
        case RefreshReason::SuppressedProjectIndex: return "a project's own index is read as it is";
        case RefreshReason::SuppressedIndexUnusable:
            return "an index requires a newer mcpp — refreshing cannot help";
    }
    return "";
}

RefreshPolicy policy_for(const mcpp::config::GlobalConfig& cfg) {
    RefreshPolicy p;
    p.offline     = mcpp::effects::offline_mode();
    p.autoRefresh = cfg.indexAutoRefresh;
    return p;
}

RefreshDecision decide_for_miss(const RefreshPolicy&     policy,
                                const mcpp::provider::Location& env,
                                std::string_view         subject,
                                RefreshReason            why) {
    RefreshDecision d;
    d.subject = std::string(subject);
    // An index this binary cannot read makes every lookup in it come back empty. A refresh would fetch the same
    // unreadable tree, and the unusable state would drive refreshes of itself: E0006 stands as the explanation.
    if (mcpp::pm::any_index_unusable()) {
        d.reason = RefreshReason::SuppressedIndexUnusable;
        return d;
    }
    if (policy.offline)      { d.reason = RefreshReason::SuppressedOffline;  return d; }
    if (!policy.autoRefresh) { d.reason = RefreshReason::SuppressedDisabled; return d; }
    // Same debounce as the build path: two `mcpp add` typos in a row should not
    // buy two multi-repo syncs, for the same reason a build with two missing
    // packages does not.
    auto status = mcpp::provider::open(env)->default_index_status(policy.debounceSeconds);
    if (status.present && status.ageSeconds >= 0
        && status.ageSeconds < policy.debounceSeconds) {
        d.reason = RefreshReason::SuppressedDebounce;
        const auto running = std::chrono::steady_clock::now() - mcpp::ui::command_start();
        d.askAgain = !g_refreshed_this_process
            && std::chrono::seconds{status.ageSeconds} <= std::chrono::ceil<std::chrono::seconds>(running);
        return d;
    }
    d.reason = status.present ? why : RefreshReason::IndexAbsent;
    d.shouldRefresh = d.askAgain = true;
    return d;
}

namespace {

std::expected<void, std::string> run_sync(const mcpp::provider::Location& env,
                                          std::string_view banner) {
    auto before = mcpp::provider::open(env)->default_index_status(0).rev;
    mcpp::ui::status("Refreshing", banner);
    int rc = mcpp::provider::open(env)->update_index(/*quiet=*/true);
    if (rc != 0)
        return std::unexpected(std::format("package index refresh failed (rc {})", rc));
    auto after = mcpp::provider::open(env)->default_index_status(0).rev;
    if (before && after && *before != *after)
        mcpp::ui::status("Updated", std::format("package index {} → {}", *before, *after));
    // A refresh inside a build changes nothing the build uses (design
    // 2026-10-17 D6): newer packagings are recorded, and `mcpp index update`
    // and `mcpp toolchain list` say them.
    if (mcpp::log::is_verbose())
        for (const auto& st : mcpp::provider::not_current(*mcpp::provider::open(env)))
            mcpp::log::verbose("index", std::format("newer packaging: {}", mcpp::provider::describe_currency(st)));
    else if (after)
        mcpp::log::verbose("index", std::format("package index still at {}", *after));
    return {};
}

} // namespace

std::expected<void, std::string> apply(const RefreshDecision& d,
                                       const mcpp::provider::Location& env)
{
    if (!d.shouldRefresh) {
        mcpp::log::verbose("index", std::format(
            "skip refresh for {}: {}", d.subject, reason_text(d.reason)));
        return {};
    }
    if (g_refreshed_this_process) {
        mcpp::log::verbose("index", std::format(
            "skip refresh for {}: already refreshed in this run", d.subject));
        return {};
    }
    g_refreshed_this_process = true;
    return run_sync(env, std::format("package index — `{}` {}",
                                     d.subject, reason_text(d.reason)));
}

std::expected<void, std::string> force_refresh(const mcpp::provider::Location& env) {
    if (mcpp::effects::offline_mode())
        return std::unexpected(std::format(
            "offline mode is on — cannot refresh the package index ({})",
            mcpp::effects::offline_remedy()));
    g_refreshed_this_process = true;
    return run_sync(env, "package index (requested)");
}

std::string staleness_note(const mcpp::provider::Location& env) {
    auto st = mcpp::provider::open(env)->default_index_status(0);
    if (!st.present) return "no local package index";
    return st.rev
        ? std::format("local index {} ({})", *st.rev, age_phrase(st.ageSeconds))
        : std::format("local index {}", age_phrase(st.ageSeconds));
}

} // namespace mcpp::pm
