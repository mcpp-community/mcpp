// mutex_groups.cpp -- `[feature-mutex-groups.*]` resolution, deferred
// `[feature-deps]` expansion, and structured diagnostics (mcpp#1071).

module mcpp.build.prepare;
import :state;

import std;
import mcpp.build.refusal;
import mcpp.diag;
import mcpp.manifest;
import mcpp.pm.dep_spec;

namespace mcpp::build {

namespace {

using Group = mcpp::manifest::Manifest::FeatureMutexGroup;

thread_local std::vector<MutexGroupResolution> g_lastMutexGroupReport;

bool names_package_id(std::string_view ns, std::string_view shortName,
                      const mcpp::manifest::Manifest& m) {
    if (shortName.empty() || shortName != m.package.name) return false;
    const bool specDefault = ns.empty() || ns == mcpp::pm::kDefaultNamespace;
    const bool pkgDefault  = m.package.namespace_.empty()
        || m.package.namespace_ == mcpp::pm::kDefaultNamespace;
    if (specDefault && pkgDefault) return true;
    return ns == m.package.namespace_;
}

std::string package_label(const PrepareState& state, std::size_t index) {
    if (index >= state.packages.size()) return "the graph";
    auto name = qualified_package_name(state.packages[index].manifest);
    return name.empty() ? std::string("the root") : name;
}

std::string package_manifest_key(const mcpp::manifest::Manifest& m) {
    if (m.package.namespace_.empty() || m.package.namespace_ == mcpp::pm::kDefaultNamespace)
        return m.package.name;
    return std::format("{}.{}", m.package.namespace_, m.package.name);
}

std::pair<std::string, std::string> split_override_origin(std::string_view declaredIn) {
    // Format from overrides.cpp: "[<table>] of <owner>"
    const auto pos = declaredIn.find(" of ");
    if (pos == std::string_view::npos)
        return {std::string(declaredIn), std::string(declaredIn)};
    return {std::string(declaredIn.substr(pos + 4)), std::string(declaredIn.substr(0, pos))};
}

struct GraphEdgeIndex {
    std::vector<std::vector<std::size_t>> outgoingByConsumer;
    std::vector<std::vector<std::size_t>> incomingByDependency;
};

GraphEdgeIndex build_edge_index(const PrepareState& state) {
    const std::size_t n = state.packages.size();
    GraphEdgeIndex idx;
    idx.outgoingByConsumer.resize(n);
    idx.incomingByDependency.resize(n);
    for (std::size_t ei = 0; ei < state.dependencyEdges.size(); ++ei) {
        const auto& e = state.dependencyEdges[ei];
        if (e.consumerPackageIndex < n)
            idx.outgoingByConsumer[e.consumerPackageIndex].push_back(ei);
        if (e.dependencyPackageIndex < n)
            idx.incomingByDependency[e.dependencyPackageIndex].push_back(ei);
    }
    return idx;
}

struct InstanceReachability {
    std::vector<bool> target;
    std::vector<bool> host;
};

InstanceReachability compute_instance_reachability(const PrepareState& state,
                                                   const GraphEdgeIndex& edgeIdx) {
    const std::size_t n = state.packages.size();
    InstanceReachability out;
    out.target.assign(n, false);
    out.host.assign(n, false);
    if (n == 0) return out;
    out.target[0] = true;
    std::vector<std::size_t> tstack{0};
    while (!tstack.empty()) {
        const auto cur = tstack.back();
        tstack.pop_back();
        for (const auto ei : edgeIdx.outgoingByConsumer[cur]) {
            const auto& e = state.dependencyEdges[ei];
            if (e.buildTable || !e.matches_mutex_instance(MutexGroupInstance::Target)) continue;
            const auto d = e.dependencyPackageIndex;
            if (d < n && !out.target[d] && !state.withdrawnSlots.contains(d)) {
                out.target[d] = true;
                tstack.push_back(d);
            }
        }
    }
    std::vector<std::size_t> hstack;
    for (auto const& e : state.dependencyEdges) {
        if (!e.buildTable || !e.matches_mutex_instance(MutexGroupInstance::Build)) continue;
        const auto d = e.dependencyPackageIndex;
        if (d < n && !out.host[d] && !state.withdrawnSlots.contains(d)) {
            out.host[d] = true;
            hstack.push_back(d);
        }
    }
    while (!hstack.empty()) {
        const auto cur = hstack.back();
        hstack.pop_back();
        for (const auto ei : edgeIdx.outgoingByConsumer[cur]) {
            const auto& e = state.dependencyEdges[ei];
            if (e.targetRowOnly || !e.matches_mutex_instance(MutexGroupInstance::Build)) continue;
            const auto d = e.dependencyPackageIndex;
            if (d < n && !out.host[d] && !state.withdrawnSlots.contains(d)) {
                out.host[d] = true;
                hstack.push_back(d);
            }
        }
    }
    return out;
}

bool edge_serves_instance(const InstanceReachability& reach, const DependencyEdge& edge,
                          bool buildProgramInstance) {
    const auto wanted = buildProgramInstance ? MutexGroupInstance::Build
                                             : MutexGroupInstance::Target;
    if (!edge.matches_mutex_instance(wanted)) return false;
    if (buildProgramInstance && edge.targetRowOnly) return false;
    const auto c = edge.consumerPackageIndex;
    const bool consumerTarget = c < reach.target.size() && reach.target[c];
    const bool consumerHost   = c < reach.host.size() && reach.host[c];
    return buildProgramInstance
        ? (edge.buildTable || consumerHost)
        : (!edge.buildTable && consumerTarget);
}

std::string version_hint_for(const mcpp::manifest::Manifest& m) {
    if (!m.package.version.empty()) return std::format("^{}", m.package.version);
    return "*";
}

std::string format_override_snippet(const mcpp::manifest::Manifest& m,
                                    const std::vector<std::string>& feats) {
    std::string flist;
    for (auto const& f : feats) {
        if (!flist.empty()) flist += ", ";
        flist += std::format("\"{}\"", f);
    }
    return std::format("{} = {{ version = \"{}\", override = true, features = [{}] }}",
                       package_manifest_key(m), version_hint_for(m), flist);
}

std::string join_quoted(const std::vector<std::string>& items) {
    std::string out;
    for (auto const& x : items) {
        if (!out.empty()) out += ", ";
        out += std::format("\"{}\"", x);
    }
    return out;
}

refusal::Code code_for_status(MutexGroupStatus status) {
    switch (status) {
        case MutexGroupStatus::Owner:    return refusal::Code::FeatureMutexGroupOwner;
        case MutexGroupStatus::Gate:     return refusal::Code::FeatureMutexGroupGate;
        case MutexGroupStatus::Decision: return refusal::Code::FeatureMutexGroupDecision;
        case MutexGroupStatus::Unset:    return refusal::Code::FeatureMutexGroupUnset;
        case MutexGroupStatus::Conflict: return refusal::Code::FeatureMutexGroupConflict;
        case MutexGroupStatus::Ok:
        case MutexGroupStatus::Dormant:  break;
    }
    return refusal::Code::FeatureMutexGroupConflict;
}

bool is_failing_status(MutexGroupStatus status) {
    return status != MutexGroupStatus::Ok && status != MutexGroupStatus::Dormant;
}

std::string format_failure_report(const mcpp::manifest::Manifest& pm,
                                  const std::string& owner,
                                  MutexGroupInstance instance,
                                  const std::vector<MutexGroupResolution>& failing,
                                  const std::string& combinedFix) {
    const auto primaryCode = code_for_status(failing.front().status);
    std::string out = std::format(
        "[{}] {} ({} instance): feature mutex group resolution failed\n",
        refusal::name(primaryCode), owner, mutex_group_instance_name(instance));
    for (auto const& g : failing) {
        const std::string gateStr = g.gate.empty()
            ? std::string("none")
            : std::format("{} ({})", g.gate, g.gateActive ? "active" : "inactive");
        const std::string defStr = g.hasDefault ? g.defaultMember : std::string("none");
        out += std::format(
            "\n  group {} (status: {}, instance: {}, default: {}, required: {}, gate: {})\n"
            "    members: [{}]\n",
            g.group, mutex_group_status_name(g.status),
            mutex_group_instance_name(g.instance), defStr,
            g.required ? "true" : "false", gateStr,
            join_quoted(g.members));
        if (!g.requests.empty()) {
            out += "    member               requester            table                          role\n";
            for (auto const& r : g.requests) {
                out += std::format("    {:<20} {:<20} {:<30} {}\n",
                                   r.member, r.requester, r.table,
                                   mutex_group_role_name(r.role));
            }
        }
    }
    out += std::format("\nhelp: decide in the root manifest or [workspace.dependencies]:\n"
                       "       {}\n", combinedFix);
    if (!pm.package.name.empty()) {
        std::string flist;
        for (auto const& g : failing) {
            if (!g.gate.empty() && !g.gateActive) {
                if (!flist.empty()) flist += ", ";
                flist += std::format("\"{}\"", g.gate);
            }
            if (!g.alternatives.empty()) {
                if (!flist.empty()) flist += ", ";
                flist += std::format("\"{}\"", g.alternatives.front());
            }
        }
        out += std::format(
            "       or for a deep transitive dependency in a single-package root:\n"
            "       [decisions.\"{}\"]\n"
            "       features = [{}]",
            package_manifest_key(pm), flist);
    }
    return out;
}

struct PackageResolutionOutcome {
    std::vector<MutexGroupResolution> resolutions;
    std::vector<std::string>          winners;
    std::vector<std::string>          additiveFromDecisions;
    std::vector<MutexGroupResolution> failing;
};

MutexGroupResolution evaluate_single_group(
    const std::string& owner,
    MutexGroupInstance instance,
    const std::string& groupKey,
    const Group& g,
    const std::map<std::string, std::vector<MutexGroupRequestRecord>>& groupVotes,
    const std::set<std::string>& activeSet) {
    const bool gateActive = g.gate.empty() || activeSet.contains(g.gate);
    MutexGroupResolution res;
    res.package       = owner;
    res.group         = groupKey;
    res.name          = g.name;
    res.gate          = g.gate;
    res.gateActive    = gateActive;
    res.instance      = instance;
    res.members       = g.members;
    res.defaultMember = g.defaultMember;
    res.hasDefault    = g.hasDefault;
    res.required      = g.required;
    res.alternatives  = g.members;
    if (auto vit = groupVotes.find(groupKey); vit != groupVotes.end())
        res.requests = vit->second;

    std::vector<std::string> decisions;
    std::vector<std::string> requests;
    for (auto const& r : res.requests) {
        auto& dst = (r.role == MutexGroupRequestRole::Decision) ? decisions : requests;
        if (std::ranges::find(dst, r.member) == dst.end()) dst.push_back(r.member);
    }
    std::ranges::sort(decisions);
    std::ranges::sort(requests);

    if (!gateActive) {
        if (!decisions.empty() || !requests.empty()) {
            res.status = MutexGroupStatus::Gate;
            res.source = MutexGroupSource::Dormant;
        } else {
            res.status = MutexGroupStatus::Dormant;
            res.source = MutexGroupSource::Dormant;
        }
    } else if (decisions.size() > 1) {
        res.status = MutexGroupStatus::Decision;
    } else if (decisions.size() == 1) {
        res.decision = decisions[0];
        res.active   = decisions[0];
        res.source   = MutexGroupSource::Decision;
        res.status   = MutexGroupStatus::Ok;
    } else if (requests.size() > 1) {
        res.status = MutexGroupStatus::Conflict;
    } else if (requests.size() == 1) {
        res.active = requests[0];
        res.source = MutexGroupSource::Request;
        res.status = MutexGroupStatus::Ok;
    } else if (g.hasDefault) {
        res.active = g.defaultMember;
        res.source = MutexGroupSource::Default;
        res.status = MutexGroupStatus::Ok;
    } else if (g.required) {
        res.status = MutexGroupStatus::Unset;
    } else {
        res.active.clear();
        res.source = MutexGroupSource::None;
        res.status = MutexGroupStatus::Ok;
    }
    return res;
}

std::expected<PackageResolutionOutcome, std::string>
evaluate_package_groups(const mcpp::manifest::Manifest& pm,
                        const std::string& owner,
                        MutexGroupInstance instance,
                        std::map<std::string, std::vector<MutexGroupRequestRecord>>& groupVotes,
                        const std::vector<std::string>& nonGroupRequested,
                        bool seedDefault,
                        bool finalPass,
                        bool recordFailureReport,
                        PackageResolutionOutcome outcome) {
    // Deterministic ordering of requests inside every group.
    for (auto& [_, vec] : groupVotes) {
        std::ranges::sort(vec, [](const MutexGroupRequestRecord& a,
                                  const MutexGroupRequestRecord& b) {
            return std::tie(a.role, a.member, a.requester, a.table)
                 < std::tie(b.role, b.member, b.requester, b.table);
        });
    }

    // Compute active non-group features, then resolve groups until gated
    // dependencies stabilize.
    const auto baseActive = feature_closure(pm, nonGroupRequested, seedDefault);
    std::set<std::string> activeSet(baseActive.begin(), baseActive.end());

    std::map<std::string, MutexGroupResolution> resolvedByGroup;
    const std::size_t maxIter = pm.featureMutexGroups.size() + 1;
    for (std::size_t iter = 0; iter < maxIter; ++iter) {
        bool grew = false;
        resolvedByGroup.clear();
        for (auto const& [groupKey, g] : pm.featureMutexGroups) {
            auto res = evaluate_single_group(owner, instance, groupKey, g, groupVotes, activeSet);
            if (!res.active.empty() && activeSet.insert(res.active).second)
                grew = true;
            resolvedByGroup.emplace(groupKey, std::move(res));
        }
        if (!grew) break;
    }

    // Collect failing groups and build per-group + combined fix lines.
    std::vector<std::string> combinedFixFeats;
    for (auto& [_, res] : resolvedByGroup) {
        if (is_failing_status(res.status)) {
            std::vector<std::string> singleFeats;
            if (!res.gate.empty() && !res.gateActive) {
                singleFeats.push_back(res.gate);
                if (std::ranges::find(combinedFixFeats, res.gate) == combinedFixFeats.end())
                    combinedFixFeats.push_back(res.gate);
            }
            std::string pick;
            if (res.hasDefault) pick = res.defaultMember;
            else if (!res.members.empty()) pick = res.members.front();
            if (!pick.empty()) {
                singleFeats.push_back(pick);
                if (std::ranges::find(combinedFixFeats, pick) == combinedFixFeats.end())
                    combinedFixFeats.push_back(pick);
            }
            res.fix = format_override_snippet(pm, singleFeats);
            outcome.failing.push_back(res);
        } else {
            if (!res.active.empty()) outcome.winners.push_back(res.active);
            if (finalPass && res.source == MutexGroupSource::Decision) {
                std::string overridden;
                for (auto const& r : res.requests) {
                    if (r.role != MutexGroupRequestRole::Request || r.member == res.active) continue;
                    if (!overridden.empty()) overridden += ", ";
                    overridden += std::format("{} ({} in {})", r.member, r.requester, r.table);
                }
                if (!overridden.empty()) {
                    std::string deciders;
                    for (auto const& r : res.requests) {
                        if (r.role != MutexGroupRequestRole::Decision || r.member != res.active) continue;
                        if (!deciders.empty()) deciders += ", ";
                        deciders += std::format("{} ({})", r.requester, r.table);
                    }
                    mcpp::diag::note("feature-mutex-group/decision", std::format(
                        "{} group '{}' ({}): decided '{}' by {}; overrides request(s): {}",
                        owner, res.group, mutex_group_instance_name(res.instance),
                        res.active, deciders, overridden));
                }
            }
        }
        outcome.resolutions.push_back(res);
    }

    if (!outcome.failing.empty()) {
        const auto combinedFix = format_override_snippet(pm, combinedFixFeats);
        for (auto& res : outcome.resolutions)
            if (is_failing_status(res.status))
                res.fix = combinedFix;
        if (recordFailureReport) {
            record_mutex_group_report(outcome.resolutions);
            refusal::record(code_for_status(outcome.failing.front().status));
        }
        return std::unexpected(format_failure_report(
            pm, owner, instance, outcome.failing, combinedFix));
    }

    return outcome;
}

struct VoteAccumulator {
    const std::map<std::string, std::string>&                   memberToGroup;
    std::map<std::string, std::vector<MutexGroupRequestRecord>> groupVotes;
    std::vector<std::string>                                    nonGroupRequested;
    std::vector<std::string>                                    additiveFromDecisions;

    void add_non_group(const std::string& f) {
        if (std::ranges::find(nonGroupRequested, f) == nonGroupRequested.end())
            nonGroupRequested.push_back(f);
    }

    void add_additive(const std::string& f) {
        if (std::ranges::find(additiveFromDecisions, f) == additiveFromDecisions.end())
            additiveFromDecisions.push_back(f);
        add_non_group(f);
    }

    void add_vote(const std::string& groupKey, MutexGroupRequestRecord rec) {
        auto& vec = groupVotes[groupKey];
        const bool dup = std::ranges::any_of(vec, [&](const MutexGroupRequestRecord& e) {
            return e.member == rec.member && e.requester == rec.requester
                && e.table == rec.table && e.role == rec.role;
        });
        if (!dup) vec.push_back(std::move(rec));
    }

    void add_decision_feature(const std::string& f, const std::string& requester,
                              const std::string& table) {
        if (auto it = memberToGroup.find(f); it != memberToGroup.end())
            add_vote(it->second, {f, requester, table, MutexGroupRequestRole::Decision});
        else
            add_additive(f);
    }
};

void collect_edge_votes(const PrepareState& state,
                        InstanceRequests& requests,
                        const GraphEdgeIndex& edgeIdx,
                        std::size_t pkgIndex,
                        bool buildProgramInstance,
                        VoteAccumulator& acc,
                        bool& anyEdge,
                        bool& seedDefault) {
    for (const auto ei : edgeIdx.incomingByDependency[pkgIndex]) {
        const auto& edge = state.dependencyEdges[ei];
        if (!requests.has(edge, buildProgramInstance)) continue;
        anyEdge = true;
        if (edge.defaultFeatures) seedDefault = true;
        const auto requester = package_label(state, edge.consumerPackageIndex);
        if (!edge.featureRequestSites.empty()) {
            for (auto const& site : edge.featureRequestSites) {
                if (!requests.asks(edge, site.feature, buildProgramInstance)) continue;
                if (auto it = acc.memberToGroup.find(site.feature); it != acc.memberToGroup.end()) {
                    acc.add_vote(it->second, {
                        site.feature, requester, site.table,
                        site.isDecision ? MutexGroupRequestRole::Decision
                                        : MutexGroupRequestRole::Request
                    });
                } else {
                    acc.add_non_group(site.feature);
                }
            }
        } else {
            const std::string tbl = edge.buildTable ? "[build-dependencies]"
                : (edge.devTable ? "[dev-dependencies]" : "[dependencies]");
            for (auto const& f : edge.requestedFeatures) {
                if (!requests.asks(edge, f, buildProgramInstance)) continue;
                if (auto it = acc.memberToGroup.find(f); it != acc.memberToGroup.end())
                    acc.add_vote(it->second, {f, requester, tbl, MutexGroupRequestRole::Request});
                else
                    acc.add_non_group(f);
            }
        }
    }
}

void collect_manifest_decisions(const mcpp::manifest::Manifest& srcManifest,
                                const std::string& requester,
                                const mcpp::manifest::Manifest& targetManifest,
                                VoteAccumulator& acc) {
    for (auto const& [_, dec] : srcManifest.decisions) {
        if (!names_package_id(dec.namespace_, dec.shortName, targetManifest)) continue;
        for (auto const& f : dec.features)
            acc.add_decision_feature(f, requester, dec.declaredIn);
    }
}

std::expected<PackageResolutionOutcome, std::string>
resolve_package_groups(PrepareState& state,
                       InstanceRequests& requests,
                       const GraphEdgeIndex& edgeIdx,
                       std::size_t pkgIndex,
                       bool buildProgramInstance,
                       bool finalPass,
                       const std::vector<std::string>& extraRootReq = {}) {
    auto& pkg = state.packages[pkgIndex];
    auto& pm  = pkg.manifest;
    const auto owner = package_label(state, pkgIndex);
    const auto instance = buildProgramInstance
        ? MutexGroupInstance::Build : MutexGroupInstance::Target;

    if (!pm.featureMutexGroupOwnerErrors.empty()) {
        MutexGroupResolution errRes;
        errRes.package  = owner;
        errRes.instance = instance;
        errRes.status   = MutexGroupStatus::Owner;
        record_mutex_group_report({errRes});
        refusal::record(refusal::Code::FeatureMutexGroupOwner);
        return std::unexpected(pm.featureMutexGroupOwnerErrors.front());
    }

    if (pm.featureMutexGroups.empty())
        return PackageResolutionOutcome{};

    std::map<std::string, std::string> memberToGroup;
    for (auto const& [groupKey, g] : pm.featureMutexGroups)
        for (auto const& mem : g.members)
            memberToGroup.emplace(mem, groupKey);

    VoteAccumulator acc{memberToGroup, {}, {}, {}};
    bool anyEdge = false;
    bool seedDefault = false;

    if (pkgIndex == 0 && !buildProgramInstance) {
        seedDefault = true;
        const auto& rootFeats = extraRootReq.empty() ? state.rootReq : extraRootReq;
        for (auto const& f : rootFeats) {
            if (auto it = memberToGroup.find(f); it != memberToGroup.end())
                acc.add_vote(it->second, {f, owner, "--features", MutexGroupRequestRole::Decision});
            else
                acc.add_non_group(f);
        }
    } else {
        collect_edge_votes(state, requests, edgeIdx, pkgIndex, buildProgramInstance,
                           acc, anyEdge, seedDefault);
        if (!anyEdge) seedDefault = true;

        for (auto const& o : state.rootOverrides) {
            if (o.buildSide != buildProgramInstance) continue;
            if (!names_package_id(o.ns, o.shortName, pm)) continue;
            auto [requester, table] = split_override_origin(o.declaredIn);
            for (auto const& f : o.spec.features)
                acc.add_decision_feature(f, requester, table);
        }

        if (!buildProgramInstance && state.m) {
            collect_manifest_decisions(*state.m, package_label(state, 0), pm, acc);
            for (std::size_t mi = 1; mi < state.packages.size(); ++mi) {
                if (!state.packages[mi].selectedMember) continue;
                collect_manifest_decisions(
                    state.packages[mi].manifest, package_label(state, mi), pm, acc);
            }
        }
    }

    PackageResolutionOutcome outcome;
    outcome.additiveFromDecisions = std::move(acc.additiveFromDecisions);
    return evaluate_package_groups(pm, owner, instance, acc.groupVotes,
                                   acc.nonGroupRequested, seedDefault, finalPass,
                                   /*recordFailureReport=*/true,
                                   std::move(outcome));
}

bool same_deferred_spec(const mcpp::manifest::DependencySpec& a,
                        const mcpp::manifest::DependencySpec& b) {
    return a.version == b.version && a.path == b.path && a.git == b.git
        && a.gitRev == b.gitRev && a.gitRefKind == b.gitRefKind
        && a.visibility == b.visibility && a.linkage == b.linkage
        && a.features == b.features && a.tools == b.tools
        && a.artifacts == b.artifacts && a.hostModule == b.hostModule
        && a.hostModuleDeclared == b.hostModuleDeclared
        && a.reexport == b.reexport && a.embed == b.embed && a.exclude == b.exclude
        && a.defaultFeatures == b.defaultFeatures;
}

std::expected<std::map<std::string, mcpp::manifest::DependencySpec>, std::string>
effective_mutex_deps(const mcpp::manifest::Manifest& dm,
                     const std::vector<std::string>& expandedFeatures) {
    auto effective = dm.dependencies;
    const auto closure = feature_closure(dm, expandedFeatures, /*seedDefault=*/false);
    if (auto r = merge_feature_deps_into(dm, effective, closure, /*skipMutexMembers=*/false); !r)
        return std::unexpected(r.error());
    return effective;
}

std::expected<bool, std::string>
expand_feature_deps_for_package(PrepareState& state, std::size_t pkgIndex,
                                const std::vector<std::string>& featuresToExpand,
                                bool buildProgramInstance) {
    if (pkgIndex == 0 || pkgIndex >= state.packages.size()) return false;
    const std::size_t depIndex = pkgIndex - 1;
    if (depIndex >= state.dep_manifests.size() || !state.dep_manifests[depIndex]) return false;

    auto& dm = *state.dep_manifests[depIndex];
    auto& expanded = buildProgramInstance
        ? state.mutexGroupExpandedBuild[pkgIndex]
        : state.mutexGroupExpandedTarget[pkgIndex];
    const auto previousExpanded = expanded;

    std::vector<std::string> newlyActive;
    for (auto const& f : featuresToExpand) {
        if (expanded.insert(f).second)
            newlyActive.push_back(f);
    }
    if (newlyActive.empty()) return false;

    const std::vector<std::string> previousFeatures(previousExpanded.begin(),
                                                    previousExpanded.end());
    const auto previousClosure = feature_closure(dm, previousFeatures, /*seedDefault=*/false);
    const auto newClosure = feature_closure(dm, newlyActive, /*seedDefault=*/false);
    std::vector<std::string> newlyActivated;
    for (auto const& f : newClosure)
        if (std::ranges::find(previousClosure, f) == previousClosure.end())
            newlyActivated.push_back(f);
    if (newlyActivated.empty()) return false;

    // A default or decided member was not among the edges' original requests,
    // so its forwards are validated here, when the member actually activates.
    if (auto fe = validateForwards(state, dm, newlyActivated, dm.package.name); !fe)
        return std::unexpected(fe.error());

    // The effective dependency view of this instance starts from the shared
    // manifest and its own earlier expansions, never from the other instance's.
    auto previous = dm.dependencies;
    if (!previousFeatures.empty()) {
        if (auto pr = merge_feature_deps_into(dm, previous, previousClosure,
                                              /*skipMutexMembers=*/false); !pr)
            return std::unexpected(pr.error());
    }
    auto effective = previous;
    if (auto er = merge_feature_deps_into(dm, effective, newlyActivated,
                                          /*skipMutexMembers=*/false); !er)
        return std::unexpected(er.error());

    const auto instance = buildProgramInstance ? MutexGroupInstance::Build
                                               : MutexGroupInstance::Target;
    // The target instance's manifest is the view the plan reads; the
    // build-program instance compiles from its own graph, so it never writes
    // the shared manifest (mcpp#1071: dual-instance packages stay isolated).
    if (!buildProgramInstance)
        state.packages[pkgIndex].manifest.dependencies = effective;

    // Resolve label, scope and dev-only provenance of this package instance.
    std::string label = dm.package.name;
    std::string scope;
    bool devOnly = false;
    for (auto const& [k, r] : state.resolved) {
        if (r.depIndex != depIndex) continue;
        if (buildProgramInstance && k.scope.empty()) continue;
        if (!buildProgramInstance && !k.scope.empty()) continue;
        label = std::format("{}{}{}@{}", k.ns, k.ns.empty() ? "" : ".", k.shortName,
                            r.source == "version" ? r.version : r.source);
        scope = k.scope;
        devOnly = r.devOnly;
        break;
    }
    const auto root = state.packages[pkgIndex].root;
    WorkItem parent;
    parent.devOnly = devOnly;
    parent.buildOnly = buildProgramInstance;
    parent.scope = scope;
    auto side = side_requests(state, dm, buildProgramInstance);
    if (!side) return std::unexpected(side.error());

    // Collect forwards from features newly activated by this expansion.
    std::map<std::string, std::vector<std::string>> addedForwards;
    for (auto const& f : newlyActivated) {
        auto fit = dm.featureForwards.find(f);
        if (fit == dm.featureForwards.end()) continue;
        for (auto const& [depKey, depFeat] : fit->second)
            addedForwards[depKey].push_back(depFeat);
    }

    bool pushedAny = false;
    for (auto const& [childName, childSpec] : effective) {
        auto was = previous.find(childName);
        auto now = childSpec;
        if (auto fit = addedForwards.find(childName); fit != addedForwards.end()) {
            for (auto const& df : fit->second)
                if (std::ranges::find(now.features, df) == now.features.end())
                    now.features.push_back(df);
        }
        if (was != previous.end() && same_deferred_spec(now, was->second))
            continue;
        auto item = side_item(*side, childName, now, label, depIndex, root, parent);
        item.mutexGroupInstance = instance;
        state.worklist.push_back(std::move(item));
        pushedAny = true;
    }
    return pushedAny;
}

std::expected<void, std::string>
check_manifest_decision_targets(const PrepareState& state,
                                const InstanceReachability& reach,
                                const mcpp::manifest::Manifest& srcManifest,
                                const std::string& ownerLabel) {
    for (auto const& [key, dec] : srcManifest.decisions) {
        bool foundInGraph = false;
        bool hasMutexGroups = false;
        for (std::size_t p = 1; p < state.packages.size(); ++p) {
            if (!reach.target[p]) continue;
            if (!names_package_id(dec.namespace_, dec.shortName, state.packages[p].manifest))
                continue;
            foundInGraph = true;
            if (!state.packages[p].manifest.featureMutexGroups.empty())
                hasMutexGroups = true;
        }
        if (!foundInGraph) {
            const auto msg = std::format(
                "{}: {} names package '{}', which is not in this build's target dependency graph",
                ownerLabel, dec.declaredIn, key);
            if (state.overrides.strict) return std::unexpected(msg);
            mcpp::diag::warning("feature-mutex-group/decisions", msg);
            continue;
        }
        if (!hasMutexGroups) {
            const auto msg = std::format(
                "{}: {} targets package '{}', which declares no [feature-mutex-groups]",
                ownerLabel, dec.declaredIn, key);
            if (state.overrides.strict) return std::unexpected(msg);
            mcpp::diag::warning("feature-mutex-group/decisions", msg);
        }
    }
    return {};
}

std::expected<void, std::string>
check_root_decision_targets(const PrepareState& state, const InstanceReachability& reach) {
    if (state.m) {
        if (auto r = check_manifest_decision_targets(
                state, reach, *state.m, package_label(state, 0)); !r)
            return r;
    }
    for (std::size_t mi = 1; mi < state.packages.size(); ++mi) {
        if (!state.packages[mi].selectedMember) continue;
        if (auto r = check_manifest_decision_targets(
                state, reach, state.packages[mi].manifest, package_label(state, mi)); !r)
            return r;
    }
    return {};
}

}  // namespace

std::expected<void, std::string>
sync_mutex_group_target_manifest(PrepareState& state, std::size_t pkgIndex) {
    if (pkgIndex == 0 || pkgIndex >= state.packages.size()) return {};
    auto it = state.mutexGroupExpandedTarget.find(pkgIndex);
    if (it == state.mutexGroupExpandedTarget.end() || it->second.empty()) return {};
    const std::size_t depIndex = pkgIndex - 1;
    if (depIndex >= state.dep_manifests.size() || !state.dep_manifests[depIndex]) return {};
    const auto& dm = *state.dep_manifests[depIndex];
    const std::vector<std::string> features(it->second.begin(), it->second.end());
    auto effective = effective_mutex_deps(dm, features);
    if (!effective) return std::unexpected(effective.error());
    state.packages[pkgIndex].manifest.dependencies = std::move(*effective);
    return {};
}

void record_mutex_group_report(std::vector<MutexGroupResolution> report) {
    g_lastMutexGroupReport = std::move(report);
}

std::vector<MutexGroupResolution> take_mutex_group_report() {
    auto out = std::move(g_lastMutexGroupReport);
    g_lastMutexGroupReport.clear();
    return out;
}

void apply_mutex_group_patches(mcpp::manifest::Manifest& m,
                               const mcpp::manifest::ConditionalConfig& cc) {
    for (auto const& [groupKey, patch] : cc.featureMutexGroupPatches) {
        auto it = m.featureMutexGroups.find(groupKey);
        if (it == m.featureMutexGroups.end()) {
            m.featureMutexGroupOwnerErrors.push_back(std::format(
                "[feature-mutex-groups.{}] is rewritten by [target.{}] and is not declared "
                "[feature-mutex-group-owner]", groupKey, cc.predicate));
            continue;
        }
        if (!patch.hasDefault) continue;
        if (it->second.required) {
            m.featureMutexGroupOwnerErrors.push_back(std::format(
                "[target.{}.feature-mutex-groups.{}] sets `default` on a `required = true` group "
                "[feature-mutex-group-owner]", cc.predicate, groupKey));
            continue;
        }
        if (std::ranges::find(it->second.members, patch.defaultMember) == it->second.members.end()) {
            m.featureMutexGroupOwnerErrors.push_back(std::format(
                "[target.{}.feature-mutex-groups.{}] default '{}' is not in members "
                "[feature-mutex-group-owner]", cc.predicate, groupKey, patch.defaultMember));
            continue;
        }
        it->second.hasDefault    = true;
        it->second.defaultMember = patch.defaultMember;
    }
}

bool is_mutex_group_member(const mcpp::manifest::Manifest& pm, std::string_view feat) {
    for (auto const& [_, g] : pm.featureMutexGroups)
        if (std::ranges::find(g.members, feat) != g.members.end())
            return true;
    return false;
}

void warn_non_root_decisions(PrepareState& state) {
    for (std::size_t i = 1; i < state.packages.size(); ++i) {
        if (state.packages[i].selectedMember) continue;
        if (state.packages[i].manifest.decisions.empty()) continue;
        if (!state.warnedNonRootDecisionPackages.insert(i).second) continue;
        const auto name = package_label(state, i);
        mcpp::diag::warning("feature-mutex-group/decisions", std::format(
            "{}: `[decisions]` is ignored in a dependency: only the root manifest "
            "or a selected workspace member may declare `[decisions]`", name));
    }
}

std::expected<std::vector<std::string>, std::string>
resolve_manifest_mutex_groups(const mcpp::manifest::Manifest& pm,
                              const std::vector<std::string>& requested,
                              bool recordFailureReport) {
    const auto owner = qualified_package_name(pm).empty()
        ? std::string("the root") : qualified_package_name(pm);
    if (!pm.featureMutexGroupOwnerErrors.empty()) {
        if (recordFailureReport) {
            MutexGroupResolution errRes;
            errRes.package  = owner;
            errRes.instance = MutexGroupInstance::Target;
            errRes.status   = MutexGroupStatus::Owner;
            record_mutex_group_report({errRes});
            refusal::record(refusal::Code::FeatureMutexGroupOwner);
        }
        return std::unexpected(pm.featureMutexGroupOwnerErrors.front());
    }
    if (pm.featureMutexGroups.empty())
        return feature_closure(pm, requested, /*seedDefault=*/true);

    std::map<std::string, std::string> memberToGroup;
    for (auto const& [groupKey, g] : pm.featureMutexGroups)
        for (auto const& mem : g.members)
            memberToGroup.emplace(mem, groupKey);

    std::map<std::string, std::vector<MutexGroupRequestRecord>> groupVotes;
    std::vector<std::string> nonGroup;
    for (auto const& f : requested) {
        if (auto it = memberToGroup.find(f); it != memberToGroup.end()) {
            auto& vec = groupVotes[it->second];
            const bool dup = std::ranges::any_of(vec, [&](const MutexGroupRequestRecord& e) {
                return e.member == f && e.requester == owner
                    && e.table == "--features" && e.role == MutexGroupRequestRole::Decision;
            });
            if (!dup) vec.push_back({f, owner, "--features", MutexGroupRequestRole::Decision});
        } else if (std::ranges::find(nonGroup, f) == nonGroup.end()) {
            nonGroup.push_back(f);
        }
    }

    auto r = evaluate_package_groups(pm, owner, MutexGroupInstance::Target, groupVotes, nonGroup,
                                     /*seedDefault=*/true, /*finalPass=*/false,
                                     recordFailureReport, {});
    if (!r) return std::unexpected(r.error());
    for (auto const& w : r->winners) nonGroup.push_back(w);
    return feature_closure(pm, nonGroup, /*seedDefault=*/true);
}

std::expected<std::vector<std::string>, std::string>
resolve_root_mutex_groups(PrepareState& state, const std::vector<std::string>& rootReq) {
    if (state.packages.empty()) return {};
    return resolve_manifest_mutex_groups(state.packages[0].manifest, rootReq);
}

std::expected<bool, std::string>
resolve_mutex_groups_round(PrepareState& state, bool buildProgramInstance, bool allowDefaults,
                           bool finalPass) {
    const auto edgeIdx = build_edge_index(state);
    const auto reach = compute_instance_reachability(state, edgeIdx);
    InstanceRequests requests(state, [&](const DependencyEdge& edge, bool buildProgram) {
        return edge_serves_instance(reach, edge, buildProgram); });

    if (finalPass) {
        if (!buildProgramInstance) {
            state.mutexGroupResolutions.clear();
            if (auto r = check_root_decision_targets(state, reach); !r)
                return std::unexpected(r.error());
        }
        // Every dependency of either instance is reported once as it enters
        // the graph: build-only packages arrive after the target's final pass.
        warn_non_root_decisions(state);
    }
    auto& winnersVec = buildProgramInstance
        ? state.buildProgramMutexGroupWinnersByPackage
        : state.mutexGroupWinnersByPackage;
    auto& additiveVec = buildProgramInstance
        ? state.buildProgramMutexGroupAdditiveByPackage
        : state.mutexGroupAdditiveByPackage;
    if (winnersVec.size() < state.packages.size()) winnersVec.resize(state.packages.size());
    if (additiveVec.size() < state.packages.size()) additiveVec.resize(state.packages.size());

    bool pushedAny = false;
    for (std::size_t i = 0; i < state.packages.size(); ++i) {
        if (buildProgramInstance) {
            if (i == 0 || !reach.host[i]) continue;
        } else {
            if (!reach.target[i]) continue;
        }
        auto outcome = resolve_package_groups(state, requests, edgeIdx, i, buildProgramInstance, finalPass);
        if (!outcome) return std::unexpected(outcome.error());

        winnersVec[i]  = outcome->winners;
        additiveVec[i] = outcome->additiveFromDecisions;

        if (finalPass) {
            for (auto& res : outcome->resolutions)
                state.mutexGroupResolutions.push_back(std::move(res));
            continue;
        }

        // Deferred expansion: only expand winning members whose source is
        // allowed in this phase (explicit decision/request before default-only),
        // plus any additive features from overrides/[decisions].
        std::vector<std::string> toExpand = outcome->additiveFromDecisions;
        for (auto const& res : outcome->resolutions) {
            if (res.active.empty()) continue;
            if (!allowDefaults && res.source == MutexGroupSource::Default) continue;
            toExpand.push_back(res.active);
        }
        if (!toExpand.empty()) {
            auto p = expand_feature_deps_for_package(state, i, toExpand, buildProgramInstance);
            if (!p) return std::unexpected(p.error());
            if (*p) pushedAny = true;
        }
    }

    if (finalPass) {
        std::ranges::sort(state.mutexGroupResolutions,
                          [](const MutexGroupResolution& a, const MutexGroupResolution& b) {
                              return std::tie(a.package, a.instance, a.group)
                                   < std::tie(b.package, b.instance, b.group);
                          });
        record_mutex_group_report(state.mutexGroupResolutions);
    }
    return pushedAny;
}

std::vector<std::string> apply_mutex_selection(const PrepareState& state,
                                               const mcpp::manifest::Manifest& pm,
                                               std::size_t pkgIndex,
                                               bool buildProgramInstance,
                                               std::vector<std::string> requested) {
    std::erase_if(requested, [&](const std::string& f) {
        return is_mutex_group_member(pm, f);
    });
    const auto& winners = buildProgramInstance
        ? state.buildProgramMutexGroupWinnersByPackage
        : state.mutexGroupWinnersByPackage;
    const auto& additive = buildProgramInstance
        ? state.buildProgramMutexGroupAdditiveByPackage
        : state.mutexGroupAdditiveByPackage;
    if (pkgIndex < winners.size()) {
        for (auto const& w : winners[pkgIndex])
            if (std::ranges::find(requested, w) == requested.end())
                requested.push_back(w);
    }
    if (pkgIndex < additive.size()) {
        for (auto const& a : additive[pkgIndex])
            if (std::ranges::find(requested, a) == requested.end())
                requested.push_back(a);
    }
    return requested;
}

}  // namespace mcpp::build
