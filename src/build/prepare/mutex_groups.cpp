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

struct InstanceReachability {
    std::vector<bool> target;
    std::vector<bool> host;
};

InstanceReachability compute_instance_reachability(const PrepareState& state) {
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
        for (auto const& e : state.dependencyEdges) {
            if (e.consumerPackageIndex != cur || e.buildTable) continue;
            const auto d = e.dependencyPackageIndex;
            if (d < n && !out.target[d] && !state.withdrawnSlots.contains(d)) {
                out.target[d] = true;
                tstack.push_back(d);
            }
        }
    }
    std::vector<std::size_t> hstack;
    for (auto const& e : state.dependencyEdges) {
        if (!e.buildTable) continue;
        const auto d = e.dependencyPackageIndex;
        if (d < n && !out.host[d] && !state.withdrawnSlots.contains(d)) {
            out.host[d] = true;
            hstack.push_back(d);
        }
    }
    while (!hstack.empty()) {
        const auto cur = hstack.back();
        hstack.pop_back();
        for (auto const& e : state.dependencyEdges) {
            if (e.consumerPackageIndex != cur) continue;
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

refusal::Code code_for_status(std::string_view status) {
    if (status == "owner")    return refusal::Code::FeatureMutexGroupOwner;
    if (status == "gate")     return refusal::Code::FeatureMutexGroupGate;
    if (status == "decision") return refusal::Code::FeatureMutexGroupDecision;
    if (status == "unset")    return refusal::Code::FeatureMutexGroupUnset;
    return refusal::Code::FeatureMutexGroupConflict;
}

std::string format_failure_report(const mcpp::manifest::Manifest& pm,
                                  const std::string& owner,
                                  const std::string& instanceName,
                                  const std::vector<MutexGroupResolution>& failing,
                                  const std::string& combinedFix) {
    const auto primaryCode = code_for_status(failing.front().status);
    std::string out = std::format(
        "[{}] {} ({} instance): feature mutex group resolution failed\n",
        refusal::name(primaryCode), owner, instanceName);
    for (auto const& g : failing) {
        const std::string gateStr = g.gate.empty()
            ? std::string("none")
            : std::format("{} ({})", g.gate, g.gateActive ? "active" : "inactive");
        const std::string defStr = g.hasDefault ? g.defaultMember : std::string("none");
        out += std::format(
            "\n  group {} (status: {}, instance: {}, default: {}, required: {}, gate: {})\n"
            "    members: [{}]\n",
            g.group, g.status, g.instance, defStr, g.required ? "true" : "false", gateStr,
            join_quoted(g.members));
        if (!g.requests.empty()) {
            out += "    member               requester            table                          role\n";
            for (auto const& r : g.requests) {
                out += std::format("    {:<20} {:<20} {:<30} {}\n",
                                   r.member, r.requester, r.table, r.role);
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

std::expected<PackageResolutionOutcome, std::string>
evaluate_package_groups(const mcpp::manifest::Manifest& pm,
                        const std::string& owner,
                        const std::string& instanceName,
                        std::map<std::string, std::vector<MutexGroupRequestRecord>>& groupVotes,
                        const std::vector<std::string>& nonGroupRequested,
                        bool seedDefault,
                        bool finalPass,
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
            const bool gateActive = g.gate.empty() || activeSet.contains(g.gate);
            MutexGroupResolution res;
            res.package       = owner;
            res.group         = groupKey;
            res.name          = g.name;
            res.gate          = g.gate;
            res.gateActive    = gateActive;
            res.instance      = instanceName;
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
                auto& dst = (r.role == "decision") ? decisions : requests;
                if (std::ranges::find(dst, r.member) == dst.end()) dst.push_back(r.member);
            }
            std::ranges::sort(decisions);
            std::ranges::sort(requests);

            if (!gateActive) {
                if (!decisions.empty() || !requests.empty()) {
                    res.status = "gate";
                    res.source = "dormant";
                } else {
                    res.status = "dormant";
                    res.source = "dormant";
                }
            } else if (decisions.size() > 1) {
                res.status = "decision";
            } else if (decisions.size() == 1) {
                res.decision = decisions[0];
                res.active   = decisions[0];
                res.source   = "decision";
                res.status   = "ok";
            } else if (requests.size() > 1) {
                res.status = "conflict";
            } else if (requests.size() == 1) {
                res.active = requests[0];
                res.source = "request";
                res.status = "ok";
            } else if (g.hasDefault) {
                res.active = g.defaultMember;
                res.source = "default";
                res.status = "ok";
            } else if (g.required) {
                res.status = "unset";
            } else {
                res.active.clear();
                res.source = "none";
                res.status = "ok";
            }

            if (!res.active.empty() && activeSet.insert(res.active).second)
                grew = true;
            resolvedByGroup.emplace(groupKey, std::move(res));
        }
        if (!grew) break;
    }

    // Collect failing groups and build per-group + combined fix lines.
    std::vector<std::string> combinedFixFeats;
    for (auto& [_, res] : resolvedByGroup) {
        if (res.status != "ok" && res.status != "dormant") {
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
            if (finalPass && res.source == "decision") {
                std::string overridden;
                for (auto const& r : res.requests) {
                    if (r.role != "request" || r.member == res.active) continue;
                    if (!overridden.empty()) overridden += ", ";
                    overridden += std::format("{} ({} in {})", r.member, r.requester, r.table);
                }
                if (!overridden.empty()) {
                    std::string deciders;
                    for (auto const& r : res.requests) {
                        if (r.role != "decision" || r.member != res.active) continue;
                        if (!deciders.empty()) deciders += ", ";
                        deciders += std::format("{} ({})", r.requester, r.table);
                    }
                    mcpp::diag::note("feature-mutex-group/decision", std::format(
                        "{} group '{}' ({}): decided '{}' by {}; overrides request(s): {}",
                        owner, res.group, res.instance, res.active, deciders, overridden));
                }
            }
        }
        outcome.resolutions.push_back(res);
    }

    if (!outcome.failing.empty()) {
        const auto combinedFix = format_override_snippet(pm, combinedFixFeats);
        for (auto& res : outcome.resolutions)
            if (res.status != "ok" && res.status != "dormant")
                res.fix = combinedFix;
        record_mutex_group_report(outcome.resolutions);
        refusal::record(code_for_status(outcome.failing.front().status));
        return std::unexpected(format_failure_report(
            pm, owner, instanceName, outcome.failing, combinedFix));
    }

    return outcome;
}

std::expected<PackageResolutionOutcome, std::string>
resolve_package_groups(PrepareState& state, const InstanceReachability& reach,
                       std::size_t pkgIndex, bool buildProgramInstance,
                       bool finalPass, const std::vector<std::string>& extraRootReq = {}) {
    auto& pkg = state.packages[pkgIndex];
    auto& pm  = pkg.manifest;
    const auto owner = package_label(state, pkgIndex);
    const std::string instanceName = buildProgramInstance ? "build" : "target";

    if (!pm.featureMutexGroupOwnerErrors.empty()) {
        MutexGroupResolution errRes;
        errRes.package  = owner;
        errRes.instance = instanceName;
        errRes.status   = "owner";
        record_mutex_group_report({errRes});
        refusal::record(refusal::Code::FeatureMutexGroupOwner);
        return std::unexpected(pm.featureMutexGroupOwnerErrors.front());
    }

    PackageResolutionOutcome outcome;
    if (pm.featureMutexGroups.empty()) {
        // Still collect additive features from root overrides / [decisions]
        // for packages without mutex groups (e.g. override = true adding a normal feature).
        for (auto const& o : state.rootOverrides) {
            if (o.buildSide != buildProgramInstance) continue;
            if (!names_package_id(o.ns, o.shortName, pm)) continue;
            for (auto const& f : o.spec.features)
                if (std::ranges::find(outcome.additiveFromDecisions, f)
                    == outcome.additiveFromDecisions.end())
                    outcome.additiveFromDecisions.push_back(f);
        }
        if (!buildProgramInstance && state.m) {
            for (auto const& [_, dec] : state.m->decisions) {
                if (!names_package_id(dec.namespace_, dec.shortName, pm)) continue;
                for (auto const& f : dec.features)
                    if (std::ranges::find(outcome.additiveFromDecisions, f)
                        == outcome.additiveFromDecisions.end())
                        outcome.additiveFromDecisions.push_back(f);
            }
        }
        return outcome;
    }

    std::map<std::string, std::string> memberToGroup;
    for (auto const& [groupKey, g] : pm.featureMutexGroups)
        for (auto const& mem : g.members)
            memberToGroup.emplace(mem, groupKey);

    std::map<std::string, std::vector<MutexGroupRequestRecord>> groupVotes;
    std::vector<std::string> nonGroupRequested;
    bool anyEdge = false;
    bool seedDefault = false;

    auto add_non_group = [&](const std::string& f) {
        if (std::ranges::find(nonGroupRequested, f) == nonGroupRequested.end())
            nonGroupRequested.push_back(f);
    };
    auto add_additive = [&](const std::string& f) {
        if (std::ranges::find(outcome.additiveFromDecisions, f)
            == outcome.additiveFromDecisions.end())
            outcome.additiveFromDecisions.push_back(f);
        add_non_group(f);
    };
    auto add_vote = [&](const std::string& groupKey, MutexGroupRequestRecord rec) {
        auto& vec = groupVotes[groupKey];
        const bool dup = std::ranges::any_of(vec, [&](const MutexGroupRequestRecord& e) {
            return e.member == rec.member && e.requester == rec.requester
                && e.table == rec.table && e.role == rec.role;
        });
        if (!dup) vec.push_back(std::move(rec));
    };

    if (pkgIndex == 0 && !buildProgramInstance) {
        seedDefault = true;
        const auto& rootFeats = extraRootReq.empty() ? state.rootReq : extraRootReq;
        for (auto const& f : rootFeats) {
            if (auto it = memberToGroup.find(f); it != memberToGroup.end())
                add_vote(it->second, {f, owner, "--features", "decision"});
            else
                add_non_group(f);
        }
    } else {
        for (auto const& edge : state.dependencyEdges) {
            if (edge.dependencyPackageIndex != pkgIndex) continue;
            if (!edge_serves_instance(reach, edge, buildProgramInstance)) continue;
            anyEdge = true;
            if (edge.defaultFeatures) seedDefault = true;
            const auto requester = package_label(state, edge.consumerPackageIndex);
            if (!edge.featureRequestSites.empty()) {
                for (auto const& site : edge.featureRequestSites) {
                    if (auto it = memberToGroup.find(site.feature); it != memberToGroup.end()) {
                        add_vote(it->second, {
                            site.feature, requester, site.table,
                            site.isDecision ? "decision" : "request"
                        });
                    } else {
                        add_non_group(site.feature);
                    }
                }
            } else {
                const std::string tbl = edge.buildTable ? "[build-dependencies]"
                    : (edge.devTable ? "[dev-dependencies]" : "[dependencies]");
                for (auto const& f : edge.requestedFeatures) {
                    if (auto it = memberToGroup.find(f); it != memberToGroup.end())
                        add_vote(it->second, {f, requester, tbl, "request"});
                    else
                        add_non_group(f);
                }
            }
        }
        if (!anyEdge) seedDefault = true;

        for (auto const& o : state.rootOverrides) {
            if (o.buildSide != buildProgramInstance) continue;
            if (!names_package_id(o.ns, o.shortName, pm)) continue;
            auto [requester, table] = split_override_origin(o.declaredIn);
            for (auto const& f : o.spec.features) {
                if (auto it = memberToGroup.find(f); it != memberToGroup.end())
                    add_vote(it->second, {f, requester, table, "decision"});
                else
                    add_additive(f);
            }
        }

        if (!buildProgramInstance && state.m) {
            for (auto const& [_, dec] : state.m->decisions) {
                if (!names_package_id(dec.namespace_, dec.shortName, pm)) continue;
                const auto requester = package_label(state, 0);
                for (auto const& f : dec.features) {
                    if (auto it = memberToGroup.find(f); it != memberToGroup.end())
                        add_vote(it->second, {f, requester, dec.declaredIn, "decision"});
                    else
                        add_additive(f);
                }
            }
            for (std::size_t mi = 1; mi < state.packages.size(); ++mi) {
                if (!state.packages[mi].selectedMember) continue;
                for (auto const& [_, dec] : state.packages[mi].manifest.decisions) {
                    if (!names_package_id(dec.namespace_, dec.shortName, pm)) continue;
                    const auto requester = package_label(state, mi);
                    for (auto const& f : dec.features) {
                        if (auto it = memberToGroup.find(f); it != memberToGroup.end())
                            add_vote(it->second, {f, requester, dec.declaredIn, "decision"});
                        else
                            add_additive(f);
                    }
                }
            }
        }
    }

    return evaluate_package_groups(pm, owner, instanceName, groupVotes,
                                   nonGroupRequested, seedDefault, finalPass,
                                   std::move(outcome));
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

    std::vector<std::string> newlyActive;
    for (auto const& f : featuresToExpand) {
        if (expanded.insert(f).second)
            newlyActive.push_back(f);
    }
    if (newlyActive.empty()) return false;

    // Expand transitive non-group implies of the newly active features too.
    const auto closure = feature_closure(dm, newlyActive, /*seedDefault=*/false);
    bool pushedAny = false;
    const auto previous = dm.dependencies;

    for (auto const& f : closure) {
        auto it = dm.featureDeps.find(f);
        if (it == dm.featureDeps.end()) continue;
        for (auto const& [k, spec] : it->second) {
            auto [pos, fresh] = dm.dependencies.try_emplace(k, spec);
            if (fresh) continue;
            auto& dst = pos->second;
            for (auto const& t : spec.tools)
                if (std::ranges::find(dst.tools, t) == dst.tools.end()) dst.tools.push_back(t);
            for (auto const& f2 : spec.features)
                if (std::ranges::find(dst.features, f2) == dst.features.end())
                    dst.features.push_back(f2);
            dst.hostModule = dst.hostModule || spec.hostModule;
            dst.hostModuleDeclared = dst.hostModuleDeclared || spec.hostModuleDeclared;
            dst.reexport = dst.reexport || spec.reexport;
        }
    }
    state.packages[pkgIndex].manifest.dependencies = dm.dependencies;

    // Resolve label and scope for work items.
    std::string label = dm.package.name;
    std::string scope;
    for (auto const& [k, r] : state.resolved) {
        if (r.depIndex != depIndex) continue;
        if (buildProgramInstance && k.scope.empty()) continue;
        if (!buildProgramInstance && !k.scope.empty()) continue;
        label = std::format("{}{}{}@{}", k.ns, k.ns.empty() ? "" : ".", k.shortName,
                            r.source == "version" ? r.version : r.source);
        scope = k.scope;
        break;
    }
    const auto root = state.packages[pkgIndex].root;

    // Collect forwards from newly active features.
    std::map<std::string, std::vector<std::string>> addedForwards;
    for (auto const& f : closure) {
        auto fit = dm.featureForwards.find(f);
        if (fit == dm.featureForwards.end()) continue;
        for (auto const& [depKey, depFeat] : fit->second)
            addedForwards[depKey].push_back(depFeat);
    }

    for (auto const& [childName, childSpec] : dm.dependencies) {
        auto was = previous.find(childName);
        auto now = childSpec;
        if (auto fit = addedForwards.find(childName); fit != addedForwards.end()) {
            for (auto const& df : fit->second)
                if (std::ranges::find(now.features, df) == now.features.end())
                    now.features.push_back(df);
        }
        if (was != previous.end() && now.features == was->second.features
            && now.tools == was->second.tools)
            continue;
        state.worklist.push_back({childName, now, label, now.version, depIndex, root,
                                  /*devOnly=*/false, /*buildOnly=*/buildProgramInstance});
        state.worklist.back().scope = scope;
        pushedAny = true;
    }
    return pushedAny;
}

}  // namespace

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
        const auto name = package_label(state, i);
        mcpp::diag::warning("feature-mutex-group/decisions", std::format(
            "{}: `[decisions]` is ignored in a dependency: only the root manifest "
            "or a selected workspace member may declare `[decisions]`", name));
    }
}

std::expected<std::vector<std::string>, std::string>
resolve_manifest_mutex_groups(const mcpp::manifest::Manifest& pm,
                              const std::vector<std::string>& requested) {
    const auto owner = qualified_package_name(pm).empty()
        ? std::string("the root") : qualified_package_name(pm);
    if (!pm.featureMutexGroupOwnerErrors.empty()) {
        MutexGroupResolution errRes;
        errRes.package  = owner;
        errRes.instance = "target";
        errRes.status   = "owner";
        record_mutex_group_report({errRes});
        refusal::record(refusal::Code::FeatureMutexGroupOwner);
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
                    && e.table == "--features" && e.role == "decision";
            });
            if (!dup) vec.push_back({f, owner, "--features", "decision"});
        } else if (std::ranges::find(nonGroup, f) == nonGroup.end()) {
            nonGroup.push_back(f);
        }
    }

    auto r = evaluate_package_groups(pm, owner, "target", groupVotes, nonGroup,
                                     /*seedDefault=*/true, /*finalPass=*/false, {});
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
    if (finalPass && !buildProgramInstance) {
        state.mutexGroupResolutions.clear();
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

    const auto reach = compute_instance_reachability(state);
    bool pushedAny = false;
    for (std::size_t i = 0; i < state.packages.size(); ++i) {
        if (buildProgramInstance) {
            if (i == 0 || !reach.host[i]) continue;
        } else {
            if (!reach.target[i]) continue;
        }
        auto outcome = resolve_package_groups(state, reach, i, buildProgramInstance, finalPass);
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
            if (!allowDefaults && res.source == "default") continue;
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
