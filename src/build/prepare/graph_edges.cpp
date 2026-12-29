// graph_edges.cpp -- P4b: the edges the dependency worklist records, one per
// consumer, dependency, visibility and table, with what each edge asks of its
// dependency, the usage requirements the edges carry, and what a package gives
// its consumers by them. Split from graph.cpp at the boundary of what an edge
// is, when the edge learned to carry `embed' and `exclude' (design 2026-11-02
// §14.1).

module mcpp.build.prepare;
import :state;

import std;
import mcpp.build.linkage_form;
import mcpp.build.plan;   // qualified_package_name
import mcpp.manifest;
import mcpp.modgraph.graph;
import mcpp.modgraph.scanner;
import mcpp.pm.compat;
import mcpp.pm.dep_spec;
import mcpp.source_kind;
import mcpp.ui;
import mcpp.diag;

namespace mcpp::build {

static mcpp::modgraph::DependencyVisibility parseVisibility(std::string_view visibility) {
        if (visibility == "private")
            return mcpp::modgraph::DependencyVisibility::Private;
        if (visibility == "interface")
            return mcpp::modgraph::DependencyVisibility::Interface;
        return mcpp::modgraph::DependencyVisibility::Public;
}

std::size_t packageIndexForConsumer(std::size_t consumerDepIndex) {
        if (consumerDepIndex == kMainConsumer) return std::size_t{0};
        return consumerDepIndex + 1;
}

// Another declaration of one edge joins it: what either asks without a
// condition is asked without one, and what both ask by features of the consumer
// is asked where any of those is on (mcpp#1134).
static void join_askers(DependencyEdge& edge, const mcpp::manifest::DependencySpec& spec) {
    auto add = [](std::vector<std::string>& to, const std::vector<std::string>& from) {
        for (auto const& f : from)
            if (!std::ranges::contains(to, f)) to.push_back(f);
    };
    for (auto const& f : spec.features) {
        const auto by = spec.askedBy.find(f);
        if (by == spec.askedBy.end()) edge.askedBy.erase(f);
        else if (edge.askedBy.contains(f) || !std::ranges::contains(edge.requestedFeatures, f))
            add(edge.askedBy[f], by->second);
    }
    if (spec.broughtBy.empty()) edge.broughtBy.clear();
    else if (!edge.broughtBy.empty()) add(edge.broughtBy, spec.broughtBy);
}

void recordDependencyEdge(
        PrepareState& state,
        std::size_t consumerDepIndex,
        std::size_t dependencyPackageIndex,
        const mcpp::manifest::DependencySpec& spec,
        bool buildTable,
        const std::string& writtenKey,
        bool targetRowOnly,
        const std::string& scope,
        std::optional<MutexGroupInstance> mutexGroupInstance)
{
        const auto consumerPackageIndex = packageIndexForConsumer(consumerDepIndex);
        if (consumerPackageIndex >= state.packages.size()
            || dependencyPackageIndex >= state.packages.size()) {
            return;
        }
        if (std::ranges::none_of(state.graphRequests, [&](const GraphRequest& r) {
                return r.consumerPackageIndex == consumerPackageIndex
                    && r.dependencyPackageIndex == dependencyPackageIndex
                    && r.key == writtenKey && r.table == spec.declaredIn;
            }))
            state.graphRequests.push_back(GraphRequest{
                .consumerPackageIndex = consumerPackageIndex,
                .dependencyPackageIndex = dependencyPackageIndex,
                .key = writtenKey,
                .table = spec.declaredIn,
            });

        // A REQUESTED FEATURE THAT IS A BUILD RULE IMPLIES THE LIBRARY.
        //
        // A feature declaring `rule_module` is usable only by a build program,
        // so requesting it asks for the dependency's library there. Requiring
        // `host-module` beside it was a second spelling of one fact.
        bool ruleFeature = false;
        {
            auto const& depManifest = state.packages[dependencyPackageIndex].manifest;
            for (auto const& f : spec.features)
                if (depManifest.featureRuleModule.contains(f)) { ruleFeature = true; break; }
        }
        // COMPAT(host-module-in-dependencies): a `[dependencies]` entry asking
        // for `host-module = true`, or for a rule feature, served the build
        // program and not the target before the section decided the
        // configuration (mcpp#797). It keeps that meaning, reported where the
        // manifest can be edited.
        // Not in the build programs' graph: every package there is a build-program
        // instance already, and a library's rule features are what its edge asks.
        if (!buildTable && !state.overrides.build_program_graph
            && ((spec.hostModuleDeclared && spec.hostModule) || ruleFeature)) {
            buildTable = true;
            // The remedy is the two commands that move it (#993): the entry is
            // the user's, and `mcpp add` cannot tell a build plugin from its
            // descriptor, so it is told which table to write.
            const auto spelling = spec.namespace_.empty() || spec.namespace_ == mcpp::pm::kDefaultNamespace
                ? spec.shortName.empty() ? writtenKey : spec.shortName
                : std::format("{}.{}", spec.namespace_, spec.shortName);
            state.reportCompatUseInstead("host-module-in-dependencies", consumerPackageIndex,
                                         std::format("[dependencies] {}", writtenKey),
                                         spec.isVersion()
                                             ? std::format("it in [build-dependencies]: `mcpp remove {0}`, then "
                                                           "`mcpp add --build {0}@{1}`", spelling, spec.version)
                                             : std::string("the same entry in [build-dependencies]"));
        }
        const bool wantsLibrary = buildTable
            && (ruleFeature
                || (spec.hostModuleDeclared ? spec.hostModule
                                            : spec.tools.empty() && spec.artifacts.empty()));

        // One edge per (consumer, dependency, visibility, configuration). The
        // same package written in [dependencies] and [build-dependencies] of
        // one consumer is two edges and two instances (mcpp#797, R2): merging
        // them made the build-program request read as "not in the target".
        const auto visibility = parseVisibility(spec.visibility);
        const bool devTable = !buildTable && spec.declaredIn.ends_with("dev-dependencies]");
        auto same = [&](const DependencyEdge& edge) {
            return edge.consumerPackageIndex == consumerPackageIndex
                && edge.dependencyPackageIndex == dependencyPackageIndex
                && edge.visibility == visibility
                && edge.buildTable == buildTable
                && edge.devTable == devTable
                && edge.mutexGroupInstance == mutexGroupInstance;
        };
        const bool rootSpeaker = consumerPackageIndex == 0
            || (consumerPackageIndex < state.packages.size()
                && state.packages[consumerPackageIndex].selectedMember);
        const bool isDecision = spec.override_ && rootSpeaker;
        const std::string tableName = spec.declaredIn.empty()
            ? (buildTable ? std::string("[build-dependencies]")
                          : (devTable ? std::string("[dev-dependencies]")
                                      : std::string("[dependencies]")))
            : spec.declaredIn;
        auto it = std::find_if(state.dependencyEdges.begin(), state.dependencyEdges.end(), same);
        if (it != state.dependencyEdges.end()) {
            // One consumer restating one dependency in one table (an
            // unconditional entry and a `[target.<sel>.*]` or `[feature-deps]`
            // row): every declaration's requests are requested of the one edge
            // (#649 E7). Additive fields union, `default-features` stays on
            // unless every declaration opts out.
            for (auto const& t : spec.tools)
                if (std::ranges::find(it->requestedTools, t) == it->requestedTools.end())
                    it->requestedTools.push_back(t);
            for (auto const& a : spec.artifacts)
                if (std::ranges::find(it->requestedArtifacts, a)
                    == it->requestedArtifacts.end())
                    it->requestedArtifacts.push_back(a);
            join_askers(*it, spec);
            for (auto const& f : spec.features) {
                if (std::ranges::find(it->requestedFeatures, f)
                    == it->requestedFeatures.end())
                    it->requestedFeatures.push_back(f);
                const bool haveSite = std::ranges::any_of(it->featureRequestSites, [&](const auto& s) {
                    return s.feature == f && s.table == tableName && s.isDecision == isDecision;
                });
                if (!haveSite)
                    it->featureRequestSites.push_back({f, tableName, isDecision});
            }
            it->defaultFeatures = it->defaultFeatures || spec.defaultFeatures;
            it->wantsLibrary = it->wantsLibrary || wantsLibrary;
            // Of the target's reading alone only while every declaration is.
            it->targetRowOnly = it->targetRowOnly && targetRowOnly;
            it->reexport = it->reexport || spec.reexport;
            it->embed = it->embed || spec.embed;
            for (auto const& x : spec.exclude)
                if (std::ranges::find(it->exclude, x) == it->exclude.end()) it->exclude.push_back(x);
            // The target's resolution makes the edge as well: it is no longer
            // one program's alone (§21 A1).
            if (scope.empty()) it->scope.clear();
            const auto site = consumerPackageIndex < state.packages.size()
                ? state.packages[consumerPackageIndex].manifest.package.name
                : std::string{};
            for (auto const& [name, value] : spec.defines) {
                auto have = it->requestedDefines.find(name);
                if (have == it->requestedDefines.end())
                    it->requestedDefines.emplace(name, value);
                else if (have->second != value) {
                    mcpp::pm::DefineDisagreement d;
                    d.macro = name;
                    d.workspace = have->second;
                    d.member = value;
                    d.decision = rootSpeaker;
                    d.firstSite = site;
                    d.secondSite = site;
                    it->defineDisagreements.push_back(std::move(d));
                }
            }
            for (auto const& d : spec.defineDisagreements)
                it->defineDisagreements.push_back(d);
            for (auto const& e : spec.defineValueErrors)
                if (std::ranges::find(it->defineValueErrors, e) == it->defineValueErrors.end())
                    it->defineValueErrors.push_back(e);
            return;
        }
        state.dependencyEdges.push_back(DependencyEdge{
            .consumerPackageIndex = consumerPackageIndex,
            .dependencyPackageIndex = dependencyPackageIndex,
            .visibility = visibility,
            .requestedFeatures = spec.features,
            .defaultFeatures = spec.defaultFeatures,
            .askedBy = spec.askedBy,
            .broughtBy = spec.broughtBy,
            .requestedTools = spec.tools,
            .requestedArtifacts = spec.artifacts,
            .buildTable = buildTable,
            .devTable = devTable,
            .wantsLibrary = wantsLibrary,
            .reexport = spec.reexport,
            .embed = spec.embed,
            .exclude = spec.exclude,
            .requestedDefines = spec.defines,
            .defineDisagreements = spec.defineDisagreements,
            .defineValueErrors = spec.defineValueErrors,
            .mutexGroupInstance = mutexGroupInstance,
        });
        auto& sites = state.dependencyEdges.back().featureRequestSites;
        for (auto const& f : spec.features)
            sites.push_back({f, tableName, isDecision});
        state.dependencyEdges.back().targetRowOnly = targetRowOnly;
        state.dependencyEdges.back().scope = scope;
}

// THE PACKAGE BEING BUILT STANDS FOR ITSELF IN ITS TESTS' GRAPH. A dependency
// reached through its `[dev-dependencies]` may name it: a library tested with a
// framework that itself uses the library (mcpplibs.os under mtest). A second
// copy from the index would provide every module of the package twice in one
// program, and what is under test is the package as it is here; so the edge is
// the root's, whatever version it asked for, and a version it did not ask for
// is said. Outside the tests' graph such an edge is a cycle, refused as one.
bool names_the_root(PrepareState& state, const WorkItem& item, const ResolvedKey& key) {
    const auto& root = state.m->package;
    if (!item.devOnly || item.consumerDepIndex == kMainConsumer || root.virtualRoot || !key.variant.empty()
        || key.shortName != root.name || key.ns != root.namespace_)
        return false;
    recordDependencyEdge(state, item.consumerDepIndex, 0, item.spec, item.fromBuildTable, item.name,
                         /*targetRowOnly=*/false, item.scope, item.mutexGroupInstance);
    if (!item.originalConstraint.empty() && item.originalConstraint != root.version
        && item.originalConstraint != "*")
        mcpp::diag::note("build", std::format(
            "{} asks for {} {}; it is the package being built, {}, which stands for itself",
            item.requestedBy, state.qualifiedKey(key), item.originalConstraint, root.version));
    return true;
}


// The usage requirements every edge carries to its consumer: a dependency's
// public usage reaches the consumer's own units (Private, Public), its users
// (Public, Interface), or, on a dev edge, the consumer's tests only. A fixpoint
// over `dependencyEdges`, run again whenever a pass changed what a package
// publishes.
void define_usage_requirements(PrepareState& state) {
    state.computeUsageRequirements = [&state] {
        // DEPENDENCIES BEFORE THEIR CONSUMERS, WHATEVER THE ROOT. The edges are
        // recorded in the order the root's graph was walked, and a pass over
        // them in that order hands a consumer its dependencies' directories in
        // an order that depends on which package is the root: what one edge
        // carried had or had not arrived yet. The set was the same and the
        // order was not, so a package's units had one command line under one
        // workspace member and another under the next, and a workspace's
        // members share a build directory. Measured on a workspace of 31
        // members (mcpp#945, 2026-11-17): between two members 753 of 3544
        // edges differed in the order of `-I` alone, and a run with no source
        // changed compiled them again (`ninja explain: command line changed`,
        // 2779 times in one pass).
        //
        // Ordered by depth -- a package after everything it depends on -- a
        // dependency's usage is complete before a consumer reads it, so a
        // consumer's directories are its own, then each dependency's in the
        // order the consumer states its edges: a function of the package.
        std::vector<std::size_t> depth(state.packages.size(), 0);
        for (std::size_t pass = 0, grew = 1; grew && pass <= state.packages.size(); ++pass) {
            grew = 0;
            for (auto const& edge : state.dependencyEdges) {
                if (edge.consumerPackageIndex >= depth.size() || edge.dependencyPackageIndex >= depth.size()
                    || edge.consumerPackageIndex == edge.dependencyPackageIndex) continue;
                if (depth[edge.consumerPackageIndex] <= depth[edge.dependencyPackageIndex]) {
                    depth[edge.consumerPackageIndex] = depth[edge.dependencyPackageIndex] + 1;
                    grew = 1;
                }
            }
        }
        std::vector<std::size_t> order(state.dependencyEdges.size());
        std::ranges::iota(order, std::size_t{0});
        std::ranges::stable_sort(order, {}, [&](std::size_t i) {
            const auto consumer = state.dependencyEdges[i].consumerPackageIndex;
            return consumer < depth.size() ? depth[consumer] : std::size_t{0};
        });
        // A DEPENDENCY WHOSE SOURCE IS IMMUTABLE (an index version, a git
        // commit) reaches its consumers' compiles as system headers (design
        // 2026-12-18 D17, mcpp#1095): its directories, and those it carries,
        // are not this project's code. A path dependency is the project's own
        // code, so its directories stay `-I` and the ones it carries keep the
        // attribute they arrived with.
        auto immutable = [&](std::size_t i) {
            if (i == 0 || i - 1 >= state.dep_cache_identities.size()) return false;
            const auto& kind = state.dep_cache_identities[i - 1].sourceKind;
            return kind == "version" || kind == "git";
        };
        // `to` receives what `from` publishes, by the attribute above.
        auto receive = [&](mcpp::modgraph::UsageRequirements& to,
                           const mcpp::modgraph::UsageRequirements& from, bool system) {
            bool grew = state.appendUniquePaths(system ? to.includeDirsSystem : to.includeDirs,
                                                from.includeDirs);
            grew = state.appendUniquePaths(to.includeDirsSystem, from.includeDirsSystem) || grew;
            return grew;
        };
        bool changed = true;
        while (changed) {
            changed = false;
            for (const auto at : order) {
                auto const& edge = state.dependencyEdges[at];
                if (edge.consumerPackageIndex >= state.packages.size()
                    || edge.dependencyPackageIndex >= state.packages.size()) {
                    continue;
                }
                auto& consumer = state.packages[edge.consumerPackageIndex];
                auto const& dependency = state.packages[edge.dependencyPackageIndex];
                // A build dependency serves the build program, which is planned
                // in its own graph: its include directories and interface
                // defines do not reach this consumer's target compile (mcpp#797).
                // A deferred feature-dep edge of the build-program instance is
                // the same: it is not part of the target instance (mcpp#1071).
                if (edge.buildTable
                    || !edge.matches_mutex_instance(MutexGroupInstance::Target)) continue;
                // A package of programs publishes no usage requirements to its
                // consumers (#649 E6): nothing of it is compiled or linked here.
                if (edge.dependencyPackageIndex > 0
                    && state.isProgramOnlyPackage(dependency.manifest)) continue;

                // A dev-dependency serves the consumer's tests: its usage
                // reaches the test units and neither the consumer's own
                // sources nor the consumer's users, so those sources compile
                // under `mcpp test` as under `mcpp build`.
                const bool system = immutable(edge.dependencyPackageIndex);
                if (edge.devTable) {
                    auto& tests = consumer.testBuild;
                    changed = receive(tests, dependency.publicUsage, system) || changed;
                    changed = state.appendUniquePaths(tests.includeDirsAfter,
                                                      dependency.publicUsage.includeDirsAfter)
                              || changed;
                    changed = state.appendUniqueFlags(tests.cflags, dependency.publicUsage.cflags) || changed;
                    changed = state.appendUniqueFlags(tests.cxxflags, dependency.publicUsage.cxxflags) || changed;
                    continue;
                }

                if (edge.visibility == mcpp::modgraph::DependencyVisibility::Private
                    || edge.visibility == mcpp::modgraph::DependencyVisibility::Public) {
                    changed = receive(consumer.privateBuild, dependency.publicUsage, system) || changed;
                    // #249: after-dirs ride the same edges but keep their
                    // after-ness — consumers receive them as -idirafter,
                    // never upgraded to -I.
                    changed = state.appendUniquePaths(consumer.privateBuild.includeDirsAfter,
                                                dependency.publicUsage.includeDirsAfter)
                              || changed;
                    // Interface defines (a dependency's active-feature `defines`)
                    // ride the same edges as include dirs: they must reach the
                    // consumer's own TUs so header-only switches like
                    // EIGEN_USE_BLAS take effect where the headers are used.
                    changed = state.appendUniqueFlags(consumer.privateBuild.cflags,
                                                dependency.publicUsage.cflags)
                              || changed;
                    changed = state.appendUniqueFlags(consumer.privateBuild.cxxflags,
                                                dependency.publicUsage.cxxflags)
                              || changed;
                    changed = state.appendUniqueFlags(consumer.privateBuild.interfacePackages,
                                                dependency.publicUsage.interfacePackages)
                              || changed;
                }
                if (edge.visibility == mcpp::modgraph::DependencyVisibility::Public
                    || edge.visibility == mcpp::modgraph::DependencyVisibility::Interface) {
                    changed = receive(consumer.publicUsage, dependency.publicUsage, system) || changed;
                    changed = state.appendUniquePaths(consumer.publicUsage.includeDirsAfter,
                                                dependency.publicUsage.includeDirsAfter)
                              || changed;
                    changed = state.appendUniqueFlags(consumer.publicUsage.cflags,
                                                dependency.publicUsage.cflags)
                              || changed;
                    changed = state.appendUniqueFlags(consumer.publicUsage.cxxflags,
                                                dependency.publicUsage.cxxflags)
                              || changed;
                    changed = state.appendUniqueFlags(consumer.publicUsage.interfacePackages,
                                                dependency.publicUsage.interfacePackages)
                              || changed;
                }
            }
        }
    };
}

// Whether a package of `consumer` names dependency `d` by a version (docs/12, "Dependencies"): one of an index, or one
// reached by a path or a revision that states the version it is published under.
static bool named_by_version(const PrepareState& state, std::size_t consumer, std::size_t d) {
    if (d - 1 >= state.dep_cache_identities.size()) return false;
    if (state.dep_cache_identities[d - 1].sourceKind == "version") return true;
    auto const& table = state.packages[consumer].manifest.dependencies;
    return std::ranges::any_of(state.graphRequests, [&](auto const& r) {
        const auto it = r.consumerPackageIndex == consumer && r.dependencyPackageIndex == d ? table.find(r.key) : table.end();
        return it != table.end() && !it->second.version.empty(); });
}

std::set<std::size_t> libraries_apart(const PrepareState& state) {
    std::set<std::size_t> out, packed;
    if (!state.overrides.library_package || !state.platform.fields.interfaceProgram.set) return out;
    const auto of_a_graph = [](const mcpp::manifest::Manifest& m) {
        return std::ranges::any_of(m.targets, [](auto const& t) {
            return t.kind == mcpp::manifest::Target::SharedLibrary && !t.libraryWord.empty(); });
    };
    for (std::size_t i = 0; i < state.packages.size(); ++i)
        if (i == 0 ? of_a_graph(*state.m) : state.packages[i].selectedMember && of_a_graph(state.packages[i].manifest))
            packed.insert(i);
    std::vector<std::size_t> work(packed.begin(), packed.end());
    while (!work.empty()) {
        const auto at = work.back();
        work.pop_back();
        for (auto const& e : state.dependencyEdges) {
            const auto d = e.dependencyPackageIndex;
            if (e.consumerPackageIndex != at || e.buildTable || e.devTable || d == 0 || d >= state.packages.size()
                || (packed.contains(at) && !named_by_version(state, at, d)))
                continue;
            if (out.insert(d).second) work.push_back(d);
        }
    }
    return out;
}

// Whether package `i` is linked as a library of its own in this build.
static bool linked_apart(const PrepareState& state, std::size_t i) {
    const auto form = state.dependencyLinkForms.find(i);
    return form != state.dependencyLinkForms.end()
        && form->second.answer.linkage == linkage_form::DepLinkage::Shared;
}

bool asks_for(const mcpp::pm::DependencySpec& spec, const mcpp::manifest::Manifest& m) {
    // A patched variant is named `<name>+p<digest>` in the graph, and is what the declaration asks for.
    if (spec.shortName.empty() || spec.shortName != m.package.name.substr(0, m.package.name.find("+p"))) return false;
    const auto is_default = [](std::string_view ns) { return ns.empty() || ns == mcpp::pm::kDefaultNamespace; };
    return is_default(spec.namespace_) ? is_default(m.package.namespace_) : spec.namespace_ == m.package.namespace_;
}

std::vector<std::size_t> link_heights(const PrepareState& state) {
    // A circle goes through `[dev-dependencies]`, which orders nothing here.
    std::vector<std::size_t> height(state.packages.size(), 0);
    for (std::size_t pass = 0, grew = 1; grew && pass <= state.packages.size(); ++pass) {
        grew = 0;
        for (auto const& e : state.dependencyEdges) {
            const auto from = e.consumerPackageIndex, to = e.dependencyPackageIndex;
            if (e.buildTable || e.devTable || from == to || height[from] > height[to]) continue;
            height[from] = height[to] + 1;
            grew = 1;
        }
    }
    return height;
}

// Whether package `d` is in the graph by the platform's statement alone: package `index` does not ask for it.
static bool of_the_platform(const PrepareState& state, std::size_t index, std::size_t d) {
    auto const& m = state.packages[d].manifest;
    auto const& own = index == 0 ? *state.m : state.packages[index].manifest;
    return state.platformInjected.contains(mcpp::pm::compat::qualified_name(m.package.namespace_, m.package.name))
        && std::ranges::none_of(own.dependencies, [&](auto const& entry) {
               return !entry.second.platformSupplied && asks_for(entry.second, m); });
}

// The version dependencies of package `index`, the suppliers of target-side
// layers excepted: a consumer's platform supplies those.
static std::vector<PublishedDependency> published_dependencies(const PrepareState& state, std::size_t index) {
    std::vector<PublishedDependency> out;
    for (auto const& e : state.dependencyEdges) {
        const auto d = e.dependencyPackageIndex;
        if (e.consumerPackageIndex != index || d == 0 || d >= state.packages.size() || e.buildTable || e.devTable
            || std::ranges::contains(state.layerProviderIndices, d) || of_the_platform(state, index, d))
            continue;
        const auto name = qualified_package_name(state.packages[d].manifest);
        const bool cxx = std::ranges::any_of(state.scan.graph.units, [&](auto const& u) {
            return u.packageName == name
                && mcpp::is_cxx_like(u.kind); });
        for (auto const& [key, record] : state.resolved) {
            if (!key.scope.empty() || record.source != "version" || record.depIndex + 1 != d) continue;
            PublishedDependency dep{ .name = name, .version = record.version, .cxx = cxx,
                .isPrivate = e.visibility == mcpp::modgraph::DependencyVisibility::Private,
                .apart = linked_apart(state, d) };
            if (auto it = state.entryPrebuilts.find({key.ns, key.shortName, record.version});
                it != state.entryPrebuilts.end())
                dep.prebuilt = it->second;
            out.push_back(std::move(dep));
            break;
        }
    }
    return out;
}

// What a consumer of package `index` is given by the package itself. The
// directories of a dependency it names by version are left out: a library package
// names that dependency in `[dependencies]`, which gives them.
PublishedUsage published_usage(const PrepareState& state, std::size_t index) {
    auto const& pkg = state.packages[index];
    PublishedUsage out{ .includeDirs      = pkg.publicUsage.includeDirs,
                        .includeDirsAfter = pkg.publicUsage.includeDirsAfter,
                        .linkWords        = pkg.linkUsage.ldflags };
    const auto without = [&](std::size_t provider) {
        auto const& shown = state.packages[provider].publicUsage;
        for (auto const& dir : shown.includeDirs) std::erase(out.includeDirs, dir);
        for (auto const& dir : shown.includeDirsAfter) std::erase(out.includeDirsAfter, dir);
    };
    // The headers of the target's C library and C++ run-time reach every package; a consumer has its own.
    for (auto provider : state.layerProviderIndices)
        if (provider != index) without(provider);
    for (auto const& e : state.dependencyEdges) {
        const auto d = e.dependencyPackageIndex;
        if (e.consumerPackageIndex != index || d == 0 || d >= state.packages.size() || e.buildTable || e.devTable
            || std::ranges::contains(state.layerProviderIndices, d))
            continue;
        if (named_by_version(state, index, d)) without(d);
        else {
            const auto asked = std::ranges::find_if(state.graphRequests, [&](auto const& r) {
                return r.consumerPackageIndex == index && r.dependencyPackageIndex == d; });
            const auto name = qualified_package_name(state.packages[d].manifest);
            out.unnamed.push_back({ .name = name, .key = asked == state.graphRequests.end() ? name : asked->key,
                                    .apart = linked_apart(state, d) });
        }
    }
    out.dependencies = published_dependencies(state, index);
    for (auto const& [key, spec] : (index == 0 ? *state.m : pkg.manifest).dependencies)
        if (auto at = std::ranges::find_if(state.packages, [&](auto const& p) { return asks_for(spec, p.manifest); });
            at != state.packages.end())
            out.packageOf.emplace(key, qualified_package_name(at->manifest));
    if (auto it = state.interfaceDefines.find(index); it != state.interfaceDefines.end()) out.defines = it->second;
    if (index == 0)
        out.features.assign(state.activeRootFeatures.begin(), state.activeRootFeatures.end());
    else if (index < state.activeFeaturesByPackage.size())
        out.features = state.activeFeaturesByPackage[index];
    return out;
}

} // namespace mcpp::build
