// capabilities.cpp -- the end of P6: each required capability bound to one provider
// of its consumer's closure, and the machine and ABI requirements of the packages
// checked. Split from features.cpp at the last boundary of its phase, when the
// tools a feature asks for took the file past its limit.

module mcpp.build.prepare;
import :state;

import std;
import mcpp.build.refusal;
import mcpp.manifest;
import mcpp.modgraph.graph;

namespace mcpp::build {

// A capability belongs to a consumer's dependency closure, rather than the
// union of independent workspace products. Requirements of a library bind in
// that consumer's context too: an application may supply a sibling provider.
struct CapabilityContext {
    std::size_t root;
    std::set<std::size_t> packages;
};

static std::string capability_package_name(const PrepareState& state, std::size_t i) {
    const auto& p = state.packages[i].manifest.package;
    return p.namespace_.empty() ? p.name : p.namespace_ + ":" + p.name;
}

static std::vector<CapabilityContext> capability_contexts(const PrepareState& state) {
    std::vector<std::vector<std::size_t>> dependencies(state.packages.size());
    for (const auto& edge : state.dependencyEdges) {
        if (edge.buildTable || state.packages[edge.dependencyPackageIndex].buildTimeOnly
            || !edge.matches_mutex_instance(MutexGroupInstance::Target))
            continue;
        dependencies[edge.consumerPackageIndex].push_back(edge.dependencyPackageIndex);
    }
    std::vector<std::size_t> roots;
    for (std::size_t i = 0; i < state.packages.size(); ++i) {
        if (!state.workspacePlan() ? i == 0
            : state.packages[i].selectedMember || state.selectedMemberAt(state.packages[i].root))
            roots.push_back(i);
    }
    std::vector<CapabilityContext> contexts;
    for (auto root : roots) {
        CapabilityContext context{root, {root}};
        std::vector<std::size_t> pending{root};
        // A worklist follows each edge once; cycles cannot grow it indefinitely.
        for (std::size_t next = 0; next < pending.size(); ++next) {
            const auto& children = dependencies[pending[next]];
            std::ranges::copy_if(children, std::back_inserter(pending), [&](auto child) {
                return context.packages.insert(child).second;
            });
        }
        contexts.push_back(std::move(context));
    }
    // A selected static library is also built when it is a workspace member,
    // but archiving it does not create another final consumer. Its contract
    // binds in the selected products that reach it. Keep a separate context
    // for its own programs/shared libraries/tests, and for a standalone root.
    std::vector<std::size_t> independent;
    for (std::size_t i = 0; i < contexts.size(); ++i) {
        const auto& context = contexts[i];
        const bool links = std::ranges::any_of(
            state.packages[context.root].manifest.targets, [](const auto& target) {
                return target.kind != mcpp::manifest::Target::Library
                    && target.kind != mcpp::manifest::Target::Entry;
            });
        const bool consumed = std::ranges::any_of(contexts, [&](const auto& other) {
            return other.packages.contains(context.root)
                && !context.packages.contains(other.root);
        });
        if (links || !consumed) independent.push_back(i);
    }
    std::vector<CapabilityContext> consumers;
    for (auto i : independent) consumers.push_back(std::move(contexts[i]));
    return consumers;
}

static std::vector<std::size_t> capability_candidates(
        const std::vector<std::size_t>& providers, const CapabilityContext& context) {
    std::set<std::size_t> unique;
    for (auto p : providers)
        if (context.packages.contains(p)) unique.insert(p);
    return {unique.begin(), unique.end()};
}

static std::string capability_list(const PrepareState& state,
                                  const std::vector<std::size_t>& providers) {
    std::string list;
    for (auto p : providers)
        list += (list.empty() ? "" : ", ") + capability_package_name(state, p);
    return list;
}

static std::expected<void, std::string> bind_capability_context(
        PrepareState& state, const CapabilityContext& context) {
    const auto consumer = capability_package_name(state, context.root);
    for (const auto& [cap, claimers] : state.capExclusive) {
        auto claims = capability_candidates(claimers, context);
        if (claims.empty()) continue;
        auto it = state.capProviders.find(cap);
        if (it == state.capProviders.end()) continue;
        auto providers = capability_candidates(it->second, context);
        if (providers.size() < 2) continue;
        refusal::record(refusal::Code::ExclusiveCapability);
        return std::unexpected(std::format(
            "capability '{}' is EXCLUSIVE in consumer '{}'; providers: [{}]; "
            "exclusive: [{}]. A [capabilities] pin selects a provider for a "
            "requirement and cannot make two definitions of one symbol safe.",
            cap, consumer, capability_list(state, providers), capability_list(state, claims)));
    }
    auto pins = state.m->capabilityPins;
    for (const auto& [cap, provider] : state.packages[context.root].manifest.capabilityPins)
        pins[cap] = provider;
    // The command is the final override, including over a member's own pin.
    for (std::size_t p = 0; p < state.overrides.capabilities.size();) {
        auto c = state.overrides.capabilities.find_first_of(", ", p);
        auto tok = state.overrides.capabilities.substr(
            p, c == std::string::npos ? std::string::npos : c - p);
        if (auto eq = tok.find('='); eq != std::string::npos)
            pins[tok.substr(0, eq)] = tok.substr(eq + 1);
        if (c == std::string::npos) break;
        p = c + 1;
    }
    std::set<std::pair<std::string, std::size_t>> bound;
    for (const auto& [cap, requirer] : state.capRequires) {
        if (!context.packages.contains(requirer) || !bound.emplace(cap, requirer).second)
            continue;
        std::vector<std::size_t> candidates;
        if (auto it = state.capProviders.find(cap); it != state.capProviders.end())
            candidates = capability_candidates(it->second, context);
        if (auto pin = pins.find(cap); pin != pins.end()) {
            auto matches = std::ranges::count_if(candidates, [&](auto p) {
                return pin->second == capability_package_name(state, p)
                    || pin->second == state.packages[p].manifest.package.name;
            });
            if (matches == 1) continue;
            return std::unexpected(std::format(
                "capability '{}' pinned to provider '{}' (via [capabilities]) in "
                "consumer '{}', but the pin must name exactly one provider; candidates: [{}]",
                cap, pin->second, consumer, capability_list(state, candidates)));
        }
        if (candidates.empty())
            return std::unexpected(std::format(
                "no package provides capability '{}' required by '{}' in consumer '{}'; "
                "add a dependency that declares `provides = [\"{}\"]`",
                cap, capability_package_name(state, requirer), consumer, cap));
        if (candidates.size() > 1)
            return std::unexpected(std::format(
                "capability '{}' required by '{}' has multiple providers in consumer '{}': [{}]; "
                "select one with [capabilities] {} = \"<provider>\" or --cap {}=<provider>",
                cap, capability_package_name(state, requirer), consumer,
                capability_list(state, candidates), cap, cap));
    }
    return {};
}

std::expected<void, std::string> step6_capability_binding(PrepareState& state) {
        // ─── Capability binding (Stage 3) ──────────────────────────────────
        // For each required capability, bind exactly one provider from the
        // graph. Deterministic: an explicit [capabilities] pin wins; otherwise
        // 0 providers / ≥2 providers are hard errors (never a silent guess); a
        // single provider binds with no config. The provider's link/include
        // requirements already flow through normal dependency mechanics — this
        // pass is the selection-and-validation layer. See the capability-model
        // design doc.
        for (const auto& context : capability_contexts(state)) {
            if (auto result = bind_capability_context(state, context); !result)
                return std::unexpected(result.error());
        }

        // VERSION FLOORS. A package states what it needs of the machine; a
        // package that established a fact about the machine states it. Neither
        // string means anything to this code -- `cuda.driver` is data flowing
        // through -- which is why a second backend needs no change here and why
        // `test_runtime_contract`'s gate stays satisfied.
        //
        // A FLOOR WITH NO FACT IS SILENT. A machine that never declared what
        // it has is not a machine that fails the floor; it is one nobody asked.
        // Reporting a refusal there would turn "we do not know" into "no", and
        // the whole reason this exists is that a wrong answer is worse than no
        // answer.
        if (auto err = state.checkVersionFloors(); err) return std::unexpected(*err);

        // `requires_abi`: a package needs the artefact's ABI switch on. The
        // root's `[target.<selector>.abi]` is the only table that sets it
        // (whether the value is written there directly, or reaches it
        // through a matching `[target.<sel>.abi]` predicate resolved by
        // merge_conditional_config), so a mismatch is refused naming both
        // halves, before anything compiles -- otherwise
        // it surfaces as a precompiled-module configuration mismatch that
        // names neither. Two members (A1's `exceptions` beside the original
        // `threads`), checked and refused the same way, parametrised so a
        // wording change to one cannot drift from the other.
        auto checkAbiRequirement = [](std::string_view member, bool rootHasIt,
                std::vector<std::pair<std::string, std::string>> const& reqs)
                -> std::optional<std::string> {
            if (rootHasIt || reqs.empty()) return std::nullopt;
            auto const& [what, requirer] = reqs.front();
            return std::format(
                "`{}` requires the artefact's ABI to have {} ({}), and this "
                "build does not state it.\n"
                "       Add to the root manifest, for the targets that need it:\n"
                "\n"
                "           [target.'cfg(os = \"<os>\")'.abi]\n"
                "           {} = true", requirer, member, what, member);
        };
        if (auto err = checkAbiRequirement(
                "threads", state.m->buildConfig.abiThreads, state.abiRequires))
            return std::unexpected(*err);
        if (auto err = checkAbiRequirement(
                "exceptions", state.m->buildConfig.abiExceptions, state.abiRequiresExceptions))
            return std::unexpected(*err);

    // The package that supplies the C++ layer when the graph does, as an index
    // into `packages`. Recorded where the provider is found so that the check
    // after planning (#641) reads the same package the resolution chose.
    // Whether the block below ran at all. `resolvedTargetSide` is default
    // constructed, so "no layer resolved" and "resolution has not happened"
    // read identically off its members — and the layer-conditional pass must
    // tell them apart: the first is an answer a predicate may legitimately
    // fail to match, the second means the pass has no business running.
    state.targetSideResolved = false;

    // What the packages supplying the target side's layers publish: the header
    // directories and interface flags the whole build is compiled against.
    //
    // ONE SET, TWO READERS, and that is deliberate: it is merged into every
    // package's `privateBuild` (so every compile edge sees it) and handed to
    // the `std` module's own command line (which is one more translation unit
    // of the same build). Before this existed, only the second reader was
    // written, and it derived the set itself — which is how the two could
    // describe different worlds.
    return {};
}

} // namespace mcpp::build
