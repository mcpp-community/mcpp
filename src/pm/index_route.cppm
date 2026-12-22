// mcpp.pm.index_route — which index answers for a namespace, how its
// descriptors are read, and when a miss is allowed to mean anything.
//
// Three transports serve xpkg descriptors, and picking the wrong one is
// indistinguishable from "this package does not exist":
//
//   [indices] <ns> = { path = "…" }  → read straight off the filesystem
//   [indices] <ns> = { url  = "…" }  → the project's copy, <root>/.mcpp/indices/<ns>
//   builtin / default namespace      → the global registry in <XLINGS_HOME>/data
//
// `mcpp.build.prepare` has always dispatched on that rule while resolving
// dependencies. `mcpp add` grew a second, narrower existence check that only
// ever consulted the global registry (#305/#307), so a package served by a
// project index read as missing and a perfectly valid dependency was refused.
// Both callers now route through this module: what `mcpp add` accepts and what
// `mcpp build` can resolve cannot drift apart again.
//
// The other half of the contract is `authoritative_for`. Refusing to write a
// dependency is only correct when the index that would serve it is readable
// and did not serve it. The copy of a project's git index is fetched by a build,
// so while it is absent it can neither serve nor refute anything; and a
// foreign namespace is outside the identity rules mcpp enforces at all (xim's
// descriptors declare no `namespace` field, so `(xim, nasm)` can never match
// the identity gate no matter how present the index is). In both cases a miss
// is inconclusive and callers must fall through rather than hard-fail —
// the rule prepare applies to an index whose copy is absent.

export module mcpp.pm.index_route;

import std;
import mcpp.config;
import mcpp.fetcher;
import mcpp.pm.dep_spec;
import mcpp.pm.index_spec;

export namespace mcpp::pm {

using IndexMap = std::map<std::string, IndexSpec>;

// A candidate coordinate together with the descriptor that proved it.
struct DescriptorHit {
    DependencyCoordinate coord;       // the candidate that matched
    std::string          declaredNs;  // descriptor's declared namespace ("" = none)
    std::string          lua;         // descriptor source
};

struct IndexRoute {
    const IndexMap*                   indices     = nullptr;  // manifest [indices]
    std::filesystem::path             projectRoot;
    const mcpp::config::GlobalConfig* cfg         = nullptr;   // null → global registry unreadable

    // The [indices] entry serving `ns`, or nullptr for the builtin registry.
    const IndexSpec* find_for_ns(std::string_view ns) const;
    // The entry serving one package: an overlay serves the packages it holds,
    // and the rest of its namespace is served as without it (D18).
    const IndexSpec* find_for(const DependencyCoordinate& coord) const;
    // The descriptor an overlay holds that the published index serves too, an
    // identity two indices answer for; empty when there is none.
    std::optional<std::string> overlay_conflict(const DependencyCoordinate& coord) const;
    // A project's git or artifact index whose copy is not here yet: a miss in
    // it says nothing.
    bool lazy_git(std::string_view ns) const;
    // Can a miss in this namespace be taken as proof of absence?
    bool authoritative_for(std::string_view ns) const;
    // Privacy-safe route state for a failed exact lookup.  This deliberately
    // omits filesystem paths: CI and user diagnostics need to distinguish a
    // missing declaration from a missing local checkout without publishing
    // workstation-specific locations.
    std::string describe(std::string_view ns) const;
    // Read the descriptor for one coordinate through the right transport.
    std::optional<std::string> read(const DependencyCoordinate& coord) const;
};

struct Lookup {
    std::optional<DescriptorHit> hit;
    // A candidate descriptor was present but malformed. This is neither a
    // miss nor a reason to refresh; callers surface the author-facing cause.
    std::string error;
    // false → at least one candidate lives behind an index that cannot refute
    // it, so "no hit" says nothing and the caller must not hard-fail.
    bool conclusive = true;
};

// Resolve the supplied coordinate list and return the first descriptor that
// DECLARES the requested identity. Canonical selectors supply exactly one;
// the vector shape remains for migration callers carrying an older lock.
Lookup lookup_descriptor(const IndexRoute& route,
                         const std::vector<DependencyCoordinate>& candidates);

// Diagnostic only: descriptors carrying `shortName` under some other
// namespace, for did-you-mean text on an already-failed lookup. Each record
// keeps the FQN plus the versions that package publishes (#487) — display
// only, never a resolution input (see Fetcher::scan_short_name_matches).
std::vector<mcpp::fetcher::Fetcher::ShortNameMatch> cross_namespace_suggestions(
    const IndexRoute& route, std::string_view shortName);

// The `[indices]` a project at `root` effectively sees, including the
// workspace-root inheritance a member gets for free (#224).
IndexMap effective_indices(const std::filesystem::path& root);

} // namespace mcpp::pm

module :private;

import mcpp.manifest;
import mcpp.pm.dependency_selector;
import mcpp.project;

namespace mcpp::pm {

const IndexSpec* IndexRoute::find_for_ns(std::string_view ns) const {
    if (!indices) return nullptr;
    if (ns.empty() || ns == kDefaultNamespace) {
        // R6: `[indices] default = {...}` (normalized to kDefaultNamespace by
        // toml.cppm) redirects the default namespace — return it when present
        // instead of unconditionally falling back to the builtin index.
        auto it = indices->find(std::string(kDefaultNamespace));
        return it == indices->end() ? nullptr : &it->second;
    }
    if (auto it = indices->find(std::string(ns)); it != indices->end()) {
        return &it->second;
    }
    auto root = ns.substr(0, ns.find('.'));
    for (auto& [idxName, spec] : *indices) {
        if (idxName == ns) return &spec;
        if (idxName == root) return &spec;
    }
    return nullptr;
}

const IndexSpec* IndexRoute::find_for(const DependencyCoordinate& coord) const {
    auto* idx = find_for_ns(coord.namespace_);
    if (!idx || !idx->overlay) return idx;
    const bool holds = mcpp::fetcher::Fetcher::read_xpkg_lua_from_path(
        mcpp::config::resolve_project_index_path(projectRoot, *idx),
        coord.namespace_, coord.shortName).has_value();
    return holds ? idx : nullptr;
}

std::optional<std::string> IndexRoute::overlay_conflict(const DependencyCoordinate& coord) const {
    auto* idx = find_for(coord);
    if (!idx || !idx->overlay || !cfg) return std::nullopt;
    if (!mcpp::fetcher::Fetcher(*cfg).read_xpkg_lua(coord.namespace_, coord.shortName)) return std::nullopt;
    return std::format(
        "[indices] {} is an overlay, and it holds {}.{}, which the published index serves too; an overlay "
        "adds packages to its namespace and does not replace one.\n"
        "       fix: remove the descriptor from the overlay, or declare the index without `overlay` to "
        "serve the whole namespace from it",
        idx->name, coord.namespace_, coord.shortName);
}

bool IndexRoute::lazy_git(std::string_view ns) const {
    auto* idx = find_for_ns(ns);
    if (!idx || idx->is_builtin() || idx->is_local()) return false;
    std::error_code ec;
    return !std::filesystem::is_directory(mcpp::config::project_index_copy(projectRoot, idx->name) / "pkgs", ec);
}

bool IndexRoute::authoritative_for(std::string_view ns) const {
    // An overlay proves nothing on its own: a package it lacks is the
    // published index's to answer.
    if (auto* idx = find_for_ns(ns); idx && !idx->overlay) {
        // Declared index: readable now, or its copy is still to be fetched,
        // in which case it proves nothing yet.
        return !lazy_git(ns);
    }
    if (!cfg) return false;   // global registry not even loaded
    // No [indices] entry, so the builtin registry answers. It is authoritative
    // for the namespaces whose identity mcpp itself defines — the default
    // namespace, its nested children, `compat`, and the namespace-less
    // discovery rung. A third-party namespace that merely happens to be filed
    // in some index is not something a miss here can refute.
    if (ns.empty()) return true;
    if (ns == kDefaultNamespace || ns == kCompatNamespace) return true;
    return ns.starts_with(std::string(kDefaultNamespace) + ".");
}

std::string IndexRoute::describe(std::string_view ns) const {
    auto* idx = find_for_ns(ns);
    if (!idx) {
        return std::format(
            "builtin index for namespace '{}': registry {}",
            ns, cfg ? "available" : "unavailable");
    }
    if (idx->is_local()) {
        const auto root = mcpp::config::resolve_project_index_path(
            projectRoot, *idx);
        std::error_code ec;
        const bool rootPresent = std::filesystem::is_directory(root, ec);
        ec.clear();
        const bool pkgsPresent =
            std::filesystem::is_directory(root / "pkgs", ec);
        const auto label = idx->name.empty() ? std::string(ns) : idx->name;
        return std::format(
            "local index '{}': root {}, pkgs {}", label,
            rootPresent ? "present" : "absent",
            pkgsPresent ? "present" : "absent");
    }
    if (idx->is_builtin()) {
        return std::format(
            "builtin index '{}': registry {}", idx->name,
            cfg ? "available" : "unavailable");
    }
    return std::format("git index '{}': copy {}", idx->name, lazy_git(ns) ? "absent" : "present");
}

std::optional<std::string>
IndexRoute::read(const DependencyCoordinate& coord) const {
    auto* idx = find_for(coord);
    if (idx && idx->is_local()) {
        return mcpp::fetcher::Fetcher::read_xpkg_lua_from_path(
            mcpp::config::resolve_project_index_path(projectRoot, *idx),
            coord.namespace_, coord.shortName);
    }
    if (idx && !idx->is_builtin()) {
        return mcpp::fetcher::Fetcher::read_xpkg_lua_from_project_data(
            projectRoot, coord.namespace_, coord.shortName);
    }
    if (!cfg) return std::nullopt;
    return mcpp::fetcher::Fetcher(*cfg).read_xpkg_lua(
        coord.namespace_, coord.shortName);
}

Lookup lookup_descriptor(const IndexRoute& route,
                         const std::vector<DependencyCoordinate>& candidates) {
    Lookup out;
    for (auto& candidate : candidates) {
        if (!route.authoritative_for(candidate.namespace_)) out.conclusive = false;

        auto lua = route.read(candidate);
        if (!lua) continue;
        if (auto violation =
                mcpp::manifest::xpkg_name_form_violation_from_lua(*lua)) {
            out.error = std::format(
                "package descriptor for exact selector '{}': {}",
                mcpp::pm::format_package_selector(candidate), *violation);
            break;
        }
        // The descriptor must DECLARE the requested identity. `allowLegacy-
        // BareDefault=false` matches prepare's disambiguation: a descriptor
        // with no namespace is reached through the explicit `(∅, name)` rung
        // below, not by being waved through on the default-namespace rung.
        // A descriptor served by one declared project index inherits that
        // index's namespace when it omits package.namespace.  Pass the owning
        // index explicitly; leaving this empty turns valid name-only local
        // descriptors into false misses (including [indices] default).
        const auto* owner = route.find_for_ns(candidate.namespace_);
        const std::string_view ownerNs = owner
            ? std::string_view{owner->name} : std::string_view{};
        if (!mcpp::manifest::xpkg_lua_identity_matches(
                *lua, candidate.namespace_, candidate.shortName,
                /*allowLegacyBareDefault=*/false, ownerNs)) {
            continue;
        }
        auto declaredNs = mcpp::manifest::extract_xpkg_namespace(*lua);
        // INV-RESOLVE (#278) — `(∅, name)` is the "upstream package that
        // declares no namespace" rung, NOT a cross-namespace wildcard. The
        // identity gate is deliberately permissive there (`mcpp new --template
        // X` discovers by short name alone), so the narrowing lives here.
        if (candidate.namespace_.empty() && !declaredNs.empty()) continue;

        out.hit = DescriptorHit{ candidate, std::move(declaredNs), std::move(*lua) };
        break;
    }
    return out;
}

std::vector<mcpp::fetcher::Fetcher::ShortNameMatch>
cross_namespace_suggestions(
    const IndexRoute& route, std::string_view shortName) {
    if (!route.cfg) return {};
    mcpp::fetcher::Fetcher fetcher(*route.cfg);
    auto roots = fetcher.builtin_index_roots();
    if (route.indices) {
        for (auto& [_, spec] : *route.indices) {
            if (spec.is_local()) {
                roots.push_back(mcpp::config::resolve_project_index_path(
                    route.projectRoot, spec));
            }
        }
    }
    return mcpp::fetcher::Fetcher::scan_short_name_matches(roots, shortName);
}

IndexMap effective_indices(const std::filesystem::path& root) {
    auto m = mcpp::manifest::load(root / "mcpp.toml");
    if (!m) return {};

    // A member's own [indices], then its workspace's (`[workspace.indices]`
    // by name; the root's own [indices] by position when it has none of the
    // former), whose relative `path` is anchored at the ROOT (#224).
    auto wsRoot = mcpp::project::find_workspace_root(root);
    // The workspace root itself: its own [indices], and what it gives every
    // member, its root package included.
    std::error_code ec;
    if (m->workspace.present || (!wsRoot.empty() && std::filesystem::equivalent(wsRoot, root, ec))) {
        if (m->workspace.present) wsRoot = root;
        if (m->layer)
            for (auto const& [name, idx] : m->layer->indices) {
                auto [it, inserted] = m->indices.try_emplace(name, idx);
                if (inserted && it->second.is_local() && it->second.path.is_relative())
                    it->second.path = (wsRoot / it->second.path).lexically_normal();
            }
        return m->indices;
    }
    if (wsRoot.empty()) return m->indices;
    auto ws = mcpp::manifest::load(wsRoot / "mcpp.toml");
    if (!ws || !ws->workspace.present) return m->indices;
    mcpp::project::inherit_workspace_indices(*m, *ws, wsRoot);
    return m->indices;
}

} // namespace mcpp::pm
