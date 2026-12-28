// mcpp.pm.index_refresh — what happens when the package index does not answer.
//
// ONE RULE (#315): an index is refreshed when an answer the command cannot do
// without is not in the local copy, and never because time has passed. "Is this
// index fresh enough?" has no answer (a restored CI cache, a clock skew or a tar
// that kept its timestamps make a marker lie in either direction); "can the
// command do its job with what is on disk?" has one, and every resolution input
// is on disk. So the miss is the trigger, asked where it happens: for each edge
// of a graph as it is resolved, for the one package of `mcpp add`.
//
// WHETHER A MISS PROVES ANYTHING IS ANOTHER QUESTION. `authoritative_for` (#307)
// says when "not found" may be read as "does not exist", and that decides what
// is said and refused. It used to decide whether to look again as well: a
// refresh asked before the walk, for dependencies the walk might still resolve,
// had to leave out the namespaces mcpp does not define. A home whose index had
// never been fetched then refused `mcpp.plugins` for want of the index, and named
// `mcpp index update` as the remedy (#1127). A miss that reaches this module ends
// the command unless a refresh answers it, whatever its namespace.

export module mcpp.pm.index_refresh;

import std;
import mcpp.config;
import mcpp.pm.dep_spec;
import mcpp.pm.index_route;
export import mcpp.pm.refresh_policy;   // the policy half, shared with the fetcher
import mcpp.provider;

export namespace mcpp::pm {

// Is this dependency served by the shared registry (as opposed to a project
// `[indices]` entry, a path, or a git URL)? Refreshing the global index does
// nothing for the others.
bool routes_to_builtin(const IndexRoute& route, const DependencySpec& spec);

// The decision for `candidates`, none of which the local copy answered. Local
// reads only: no network, no writes. `subject` is what the person wrote, for the
// status line and the log.
RefreshDecision decide_after_miss(const IndexRoute&                         route,
                                  const std::vector<DependencyCoordinate>& candidates,
                                  const mcpp::provider::Location&           env,
                                  const RefreshPolicy&                      policy,
                                  std::string_view                          subject,
                                  RefreshReason                             why = RefreshReason::DescriptorMiss);

// Decides, and refreshes. True when the index was refreshed, by this command or by another
// since it began, and the question is worth asking again; a refresh that failed is reported,
// and the miss stands.
bool refresh_after_miss(const IndexRoute&                         route,
                        const std::vector<DependencyCoordinate>& candidates,
                        const mcpp::config::GlobalConfig&         cfg,
                        std::string_view                          subject,
                        RefreshReason                             why = RefreshReason::DescriptorMiss);

// `lookup_descriptor`, asked once more after such a refresh: a package already
// on disk costs no network, and a home without an index gets it here (SPEC-010
// §5, rule 1). For a command whose whole answer is one package: `mcpp add`, the
// template of `mcpp new`.
Lookup lookup_or_refresh(const IndexRoute&                         route,
                         const std::vector<DependencyCoordinate>& candidates,
                         const mcpp::config::GlobalConfig&         cfg,
                         std::string_view                          subject);

} // namespace mcpp::pm

module :private;

import mcpp.diag;

namespace mcpp::pm {

namespace {

// Does ANY candidate resolve through the shared registry? A project `[indices]
// path = …` is whatever the user has on disk and a custom git index is synced by
// its own project-scoped path — refreshing the global index would do nothing for
// either.
bool coords_route_to_builtin(const IndexRoute& route,
                             const std::vector<DependencyCoordinate>& coords) {
    return std::ranges::any_of(coords, [&](const DependencyCoordinate& c) {
        auto* idx = route.find_for(c);
        return !idx || idx->is_builtin();
    });
}

} // namespace

bool routes_to_builtin(const IndexRoute& route, const DependencySpec& spec) {
    if (spec.isPath() || spec.isGit()) return false;
    if (!spec.candidates.empty()) return coords_route_to_builtin(route, spec.candidates);
    // Specs built by hand (tests, older call sites) carry no candidate list.
    return coords_route_to_builtin(route, { DependencyCoordinate{
        .namespace_ = spec.namespace_, .shortName = spec.shortName } });
}

RefreshDecision decide_after_miss(const IndexRoute&                         route,
                                  const std::vector<DependencyCoordinate>& candidates,
                                  const mcpp::provider::Location&           env,
                                  const RefreshPolicy&                      policy,
                                  std::string_view                          subject,
                                  RefreshReason                             why)
{
    if (coords_route_to_builtin(route, candidates)) return decide_for_miss(policy, env, subject, why);
    return { .shouldRefresh = false, .reason = RefreshReason::SuppressedProjectIndex, .subject = std::string(subject) };
}

bool refresh_after_miss(const IndexRoute&                         route,
                        const std::vector<DependencyCoordinate>& candidates,
                        const mcpp::config::GlobalConfig&         cfg,
                        std::string_view                          subject,
                        RefreshReason                             why)
{
    const auto env = mcpp::config::make_xlings_env(cfg);
    const auto decision = decide_after_miss(route, candidates, env, policy_for(cfg), subject, why);
    if (auto refreshed = apply(decision, env); !refreshed) {   // says a declined one under -v
        mcpp::diag::warning("pm", refreshed.error());
        return false;
    }
    return decision.askAgain;
}

Lookup lookup_or_refresh(const IndexRoute&                         route,
                         const std::vector<DependencyCoordinate>& candidates,
                         const mcpp::config::GlobalConfig&         cfg,
                         std::string_view                          subject)
{
    auto found = lookup_descriptor(route, candidates);
    if (found.hit || !found.error.empty()) return found;
    return refresh_after_miss(route, candidates, cfg, subject) ? lookup_descriptor(route, candidates) : found;
}

} // namespace mcpp::pm
