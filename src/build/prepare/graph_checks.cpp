// graph_checks.cpp -- P4b: the checks over the whole resolved graph, run once
// it is complete: a dependency key that is not its identity, a cycle of packages.

module mcpp.build.prepare;
import :state;

import std;
import mcpp.build.refusal;
import mcpp.graph;
import mcpp.manifest;
import mcpp.pm.dep_spec;
import mcpp.build.plan;

namespace mcpp::build {

// A DEPENDENCY KEY IS ITS IDENTITY (design 2026-12-18 D14, mcpp#1088). A key
// that names another identity than the manifest it reaches declares took the
// package by the name the two share. Where the graph holds a second package of
// that name the reading is ambiguous: xlings wrote `i18n = { path = ... }`
// (the package is `xlings.i18n`) beside `luban.i18n`, and a program reaching
// both lost one of them at the link. That is refused; a bare key over another
// namespace without a second package is a deprecated reading.
std::expected<void, std::string> step4b_key_identities(PrepareState& state) {
    for (auto const& a : state.keyAdoptions) {
        const ResolvedKey* other = nullptr;
        for (auto const& [k, _] : state.resolved)
            if (!other && k.shortName == a.declared.shortName && k.ns != a.declared.ns) other = &k;
        const auto manifest = a.consumerPackage < state.packages.size()
            ? (state.packages[a.consumerPackage].root / "mcpp.toml").lexically_normal().generic_string()
            : std::string{};
        if (other) {
            refusal::record(refusal::Code::DependencyKeyIdentity);
            return std::unexpected(std::format(
                "[dependency-key-identity] the dependency key '{}' ({}) names {}, and the manifest it reaches declares {}; the graph "
                "also holds {}, so the key takes a package by a name two packages bear.\n"
                "       help: write the key as the identity the manifest declares: `{}`",
                a.key, manifest, state.qualifiedKey(a.written), state.qualifiedKey(a.declared),
                state.qualifiedKey(*other), a.example));
        }
        // COMPAT(path-dependency-by-name): a bare key takes the package its
        // manifest declares, warned where the manifest can be edited.
        if (a.bare && a.declared.ns != mcpp::pm::kDefaultNamespace)
            state.reportCompatUseInstead("path-dependency-by-name", a.consumerPackage,
                std::format("the bare dependency key `{}` for {}", a.key, state.qualifiedKey(a.declared)),
                std::format("`{}`", a.example));
    }
    return {};
}

std::expected<void, std::string> step4b_cycle_check(PrepareState& state) {
    // ONE PLACE DETECTS A CYCLE OF PACKAGES, AND IT IS HERE, WHERE THE GRAPH
    // IS RESOLVED (#649 E6). The build-cache key walk was the only reader that
    // noticed, and it runs for the global cache only, so the same manifest was
    // refused by default and built under `--cache=local`. Every edge counts,
    // build-only ones included, as the key walk counts them -- but the root's
    // own `[dev-dependencies]`: they serve its tests, which no package
    // depends on, so a framework that uses the package under test reaches its
    // library and not back through the tests (names_the_root, graph_edges.cpp).
    {
        mcpp::graph::AdjacencyList deps(state.packages.size());
        for (auto const& e : state.dependencyEdges) {
            if (e.consumerPackageIndex >= deps.size()) continue;
            if (e.consumerPackageIndex == 0 && e.devTable) continue;
            if (e.dependencyPackageIndex >= state.packages.size()) continue;
            deps[e.consumerPackageIndex].push_back(e.dependencyPackageIndex);
        }
        // An edge of a selected member's `[dev-dependencies]` alone is in this
        // graph because the member's tests are.
        auto of_tests_only = [&](std::size_t from, std::size_t to) {
            bool any = false;
            for (auto const& e : state.dependencyEdges) {
                if (e.consumerPackageIndex != from || e.dependencyPackageIndex != to) continue;
                if (!e.devTable) return false;
                any = true;
            }
            return any;
        };
        if (auto order = mcpp::graph::topological_order(deps); !order) {
            auto const& ring = order.error().cycle;
            std::string path;
            std::vector<std::filesystem::path> closing;
            for (std::size_t i = 0; i < ring.size(); ++i) {
                path += std::format("{}'{}'", i > 0 ? " -> " : "",
                    mcpp::build::qualified_package_name(state.packages[ring[i]].manifest));
                if (i + 1 == ring.size() || !of_tests_only(ring[i], ring[i + 1])) continue;
                path += " [dev-dependencies]";
                closing.push_back(state.packages[ring[i]].root);
            }
            refusal::record_members(refusal::Code::PackageCycle, std::move(closing));
            return std::unexpected(std::format(
                "dependency cycle: {}.\n"
                "       A package cannot reach itself through its own dependencies.\n"
                "       fix: remove one of these edges. A program that depends on the "
                "package requesting it builds without a cycle when its package "
                "declares only `kind = \"bin\"` targets: it is then built by its "
                "own tool sub-build.", path));
        }
    }
    return {};
}

} // namespace mcpp::build
