// features.cpp -- P6 to P8: feature activation, capability and ABI
// requirements, host-tool provisioning, and the dependencies' build programs.

module mcpp.build.prepare;
import :state;
import mcpp.libs.path_identity;

import mcpp.build.prepare_inputs;

import std;
import mcpp.platform;
import mcpp.diag;
import mcpp.log;
import mcpp.build.refusal;
import mcpp.build.version_floor;
import mcpp.home;
import mcpp.home.files;  // FileLock held while a named build program runs
import mcpplibs.os.platform;
import mcpp.manifest;
import mcpp.source_kind;
import mcpp.modgraph.glob;
import mcpp.pm.compat;
import mcpp.modgraph.graph;
import mcpp.modgraph.scanner;
import mcpp.modgraph.validate;
import mcpp.graph;
import mcpp.toolchain.hostflags;   // the compile-token producer the package std module reuses
import mcpp.toolchain.detect;
import mcpp.toolchain.dialect;
import mcpp.toolchain.fingerprint;
import mcpp.toolchain.registry;
import mcpp.toolchain.linkmodel;
// For `resolve_version_match` / `list_installed_versions`: a bare compiler
// family named by the dependency graph resolves to a concrete version through
// exactly the path `mcpp toolchain default <family>` uses.
import mcpp.toolchain.lifecycle;
import mcpp.toolchain.stdmod;
import mcpp.toolchain.post_install;
import mcpp.toolchain.abi;
import mcpp.toolchain.triple;
import mcpp.build.plan;
import mcpp.build.flags;          // compute_flags — the per-role contracts (#418)
import mcpp.build.graph_shape;  // #407: the graph says which mode wrote it
import mcpp.pack.abi_tag;      // the tag a prebuilt dependency is checked against
import mcpp.pack.prebuilt;     // …and the check itself
import mcpp.pack.stage_tree;   // where `${mcpp.stage_dir}` points, and its manifest
import mcpp.build.build_program;
import mcpp.build.tool_store;   // #355 host tools: store layout + key + overrides
import mcpp.build.backend;      // BuildOptions for the tool sub-build
import mcpp.build.ninja;        // make_ninja_backend — driving that sub-build
import mcpp.build.stage;        // publishing a built tool into the store
import mcpp.provider;
import mcpp.provider.select;
import mcpp.provider.runtime_selection;
import mcpp.runtime.binding;
import mcpp.toolchain.post_install;
import mcpp.pm.resolver;
import mcpp.pm.index_spec;
import mcpp.pm.index_contract;
import mcpp.pm.index_route;
import mcpp.pm.index_refresh;
import mcpp.pm.mangle;
import mcpp.pm.dep_spec;
import mcpp.pm.dependency_selector;
import mcpp.pm.lock_io;
import mcpp.ui;
import mcpp.wire;               // Severity, for PlanNote (#699 item 2, E3)
import mcpp.invocation;
import mcpp.libs.copy;

namespace mcpp::build {

// STEP FUNCTIONS (mcpp#722 / T6), one per section phase6's own banners
// already named. Statements moved verbatim; `aggregatedRequest` (used by
// two of these sections) is promoted from a local lambda to a file-scope
// function of PrepareState&, the same treatment #719 gave every closure
// that a later phase needed.

InstanceRequests::InstanceRequests(const PrepareState& state, Serves serves)
    : state_(state), serves_(std::move(serves)), incoming_(state.packages.size()) {
    for (std::size_t i = 0; i < state.dependencyEdges.size(); ++i)
        if (const auto d = state.dependencyEdges[i].dependencyPackageIndex; d < incoming_.size())
            incoming_[d].push_back(i);
}

bool InstanceRequests::has(const DependencyEdge& edge, bool buildProgram) {
    return serves_(edge, buildProgram) && any_on(edge, edge.broughtBy, buildProgram);
}

bool InstanceRequests::asks(const DependencyEdge& edge, const std::string& feature, bool buildProgram) {
    const auto by = edge.askedBy.find(feature);
    return by == edge.askedBy.end() || any_on(edge, by->second, buildProgram);
}

// Whether the consumer has one of `features` on; no features are no condition.
// The root has one instance, and its table was merged by its own features. A
// `[build-dependencies]` edge serves the consumer's build program, which is made
// for each instance of the consumer.
bool InstanceRequests::any_on(const DependencyEdge& edge, const std::vector<std::string>& features,
                              bool buildProgram) {
    const auto consumer = edge.consumerPackageIndex;
    if (features.empty() || consumer == 0 || consumer >= incoming_.size()) return true;
    auto in = [&](bool program) {
        auto const& active = on(consumer, program);
        return std::ranges::any_of(features, [&](auto const& f) { return active.contains(f); });
    };
    return edge.buildTable ? in(false) || in(true) : in(buildProgram);
}

// The features on in one instance of a package: what the edges of that instance
// ask, with its defaults. A member of a mutex group is chosen after this is
// first asked, so whatever any member turns on is taken as on.
const std::set<std::string>& InstanceRequests::on(std::size_t package, bool buildProgram) {
    const std::pair key{package, buildProgram};
    if (auto known = on_.find(key); known != on_.end()) return known->second;
    on_.emplace(key, std::set<std::string>{});   // a package that reaches itself asks nothing of itself
    std::vector<std::string> asked;
    bool anyEdge = false, defaults = false;
    for (const auto i : incoming_[package]) {
        auto const& edge = state_.dependencyEdges[i];
        if (!has(edge, buildProgram)) continue;
        anyEdge = true;
        defaults = defaults || edge.defaultFeatures;
        for (auto const& f : edge.requestedFeatures)
            if (asks(edge, f, buildProgram)) asked.push_back(f);
    }
    auto const& m = state_.packages[package].manifest;
    std::set<std::string> active;
    for (auto& f : feature_closure(m, asked, !anyEdge || defaults)) active.insert(std::move(f));
    for (auto const& [_, group] : m.featureMutexGroups)
        for (auto& f : feature_closure(m, group.members, false)) active.insert(std::move(f));
    return on_[key] = std::move(active);
}

// The feature request for one instance of a package, aggregated over the
// edges that reach that instance (Cargo semantics: requested features union,
// `default-features` stays on unless every edge opts out). The target
// instance is asked by ordinary edges from consumers that have a target
// instance; the build-program instance by `[build-dependencies]` edges and by
// ordinary edges from consumers that have a build-program instance (mcpp#797).
static bool serves_instance(const PrepareState& state, const DependencyEdge& edge, bool buildProgram) {
    if (!edge.matches_mutex_instance(buildProgram ? MutexGroupInstance::Build : MutexGroupInstance::Target))
        return false;
    if (buildProgram && edge.targetRowOnly) return false;
    const auto c = edge.consumerPackageIndex;
    if (buildProgram)
        return edge.buildTable || (c < state.packages.size() && state.packages[c].hostInstance);
    return !edge.buildTable && (c == 0 || (c < state.packages.size() && !state.packages[c].buildTimeOnly));
}

enum class Instance { Target, BuildProgram };
static std::pair<std::vector<std::string>, bool>
aggregatedRequest(PrepareState& state, InstanceRequests& requests, std::size_t depPkgIndex, Instance instance) {
            const bool program = instance == Instance::BuildProgram;
            std::vector<std::string> feats;
            bool anyEdge = false, anyDefault = false;
            for (auto const& edge : state.dependencyEdges) {
                if (edge.dependencyPackageIndex != depPkgIndex || !requests.has(edge, program)) continue;
                anyEdge = true;
                if (edge.defaultFeatures) anyDefault = true;
                for (auto const& f : edge.requestedFeatures)
                    if (std::find(feats.begin(), feats.end(), f) == feats.end() && requests.asks(edge, f, program))
                        feats.push_back(f);
            }
            return { std::move(feats), anyEdge ? anyDefault : true };
}

// An entry the reading below turns into a dependency of a library belongs to
// each resolution that holds the library (design 2026-11-19 §21 A1), as an
// entry of `[dependencies]` resolved where its consumer is would: the walk
// resolved it as the library's own build program's, which has no program.
static void mirror_into_library_scopes(PrepareState& state, std::size_t p, std::size_t d) {
    std::optional<std::pair<ResolvedKey, ResolvedRecord>> dependency;
    for (auto const& [k, r] : state.resolved)
        if (r.depIndex + 1 == d) { dependency.emplace(k, r); break; }
    if (!dependency) return;
    std::vector<std::string> scopes;
    if (state.packages[p].selectedMember) scopes.push_back({});
    for (auto const& [k, r] : state.resolved)
        if (r.depIndex + 1 == p) scopes.push_back(k.scope);
    // The slot's link flags stay with the record that added them: a copy that
    // carried them withdrew them once more for each copy, and a flag another
    // package contributed with them (`-lm`) left the link.
    auto copy = dependency->second;
    copy.linkFlagsAdded.clear();
    for (auto const& scope : scopes) {
        auto key = dependency->first;
        key.scope = scope;
        state.resolved.try_emplace(std::move(key), copy);
    }
}

// COMPAT(plugin-imports-from-build-dependencies). Before mcpp#797 a build
// plugin's library was compiled inside its consumer's build program, so a
// package it listed in its own `[build-dependencies]` with `host-module = true`
// was importable from the library as well. In the new model a library's
// dependencies are its `[dependencies]`: where the plugin's library imports a
// module that entry provides, the entry is read as a dependency too -- an
// ordinary edge, and an entry of the manifest's `[dependencies]`, which the
// link closure follows. The condition is a fact of the two packages' sources,
// so the reading is the same in every graph that loads them.
static void step6_compat_library_edges(PrepareState& state) {
    auto declared = [&](std::size_t d) {
        std::set<std::string> out;
        for (auto const& f : mcpp::modgraph::package_source_files(state.packages[d].root,
                                                                  state.packages[d].manifest)) {
            std::ifstream in(f, std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>(in), {}};
            for (auto& m : mcpp::pm::declared_module_roots(text)) out.insert(std::move(m));
        }
        return out;
    };
    auto imported = [&](std::size_t p) {
        std::set<std::string> out;
        for (auto const& f : mcpp::modgraph::package_source_files(state.packages[p].root,
                                                                  state.packages[p].manifest)) {
            std::ifstream in(f, std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>(in), {}};
            for (auto& m : mcpp::pm::imported_module_names(text)) out.insert(std::move(m));
        }
        return out;
    };
    std::vector<DependencyEdge> added;
    for (auto const& r : state.graphRequests) {
        const auto p = r.consumerPackageIndex, d = r.dependencyPackageIndex;
        if (p == 0 || p >= state.packages.size() || d >= state.packages.size()) continue;
        if (r.table.find("build-dependencies") == std::string::npos) continue;
        auto& pm = state.packages[p].manifest;
        auto spec = pm.buildDependencies.find(r.key);
        if (spec == pm.buildDependencies.end() || !spec->second.hostModuleDeclared
            || !spec->second.hostModule || pm.dependencies.contains(r.key))
            continue;
        const auto provides = declared(d);
        const auto wants = imported(p);
        if (std::ranges::none_of(wants, [&](auto const& m) { return provides.contains(m); }))
            continue;
        auto asDependency = spec->second;
        asDependency.hostModule = false;
        asDependency.hostModuleDeclared = false;
        asDependency.declaredIn = "[dependencies]";
        pm.dependencies.emplace(r.key, asDependency);
        if (p - 1 < state.dep_manifests.size() && state.dep_manifests[p - 1])
            state.dep_manifests[p - 1]->dependencies.emplace(r.key, asDependency);
        mirror_into_library_scopes(state, p, d);
        for (auto const& e : state.dependencyEdges)
            if (e.consumerPackageIndex == p && e.dependencyPackageIndex == d && e.buildTable) {
                auto copy = e;
                copy.buildTable = false;
                copy.wantsLibrary = false;
                added.push_back(std::move(copy));
                break;
            }
        state.reportCompatUse("plugin-imports-from-build-dependencies", p,
                              std::format("[build-dependencies] {}", r.key));
    }
    for (auto& e : added) state.dependencyEdges.push_back(std::move(e));
}

// WHICH INSTANCES EACH PACKAGE HAS (mcpp#797).
//
// A package has a target instance when a chain of ordinary edges reaches it
// from the root, and a build-program instance when a `[build-dependencies]`
// edge reaches it or a package that has one. The test used to be "is every
// edge into it a host-module or build-only edge", and a host-module request
// merged onto an ordinary edge then removed a library the target imports
// (R2). Stated as reachability, a package the project depends on directly
// keeps its target instance whatever else also reaches it, and a build
// dependency's own `[dependencies]` stay out of the target with it.
//
// Nothing is cleared from a manifest: `compilesHere` reads the result, and the
// link flags a package without a target instance contributed during
// resolution are withdrawn from the root's link line.
void merge_program_platform(PrepareState& state, mcpp::manifest::platform::Statement stated,
                            std::string_view who) {
    for (auto* o : { &stated.link.driver.origin, &stated.link.inputsOrigin,
                     &stated.link.exe.origin, &stated.link.shared.origin,
                     &stated.link.sealOrigin, &stated.runner.origin })
        if (o->tier == mcpp::manifest::platform::Tier::Program)
            o->key = std::format("{} ({})", who, o->key);
    if (!stated.empty() || !stated.runner.host.empty())
        mcpp::platform::merge(state.programPlatform, stated);
}

namespace {
// Two spellings of one manifest are one file: a workspace root is reached
// through a member's relative path as well as through its own.
bool same_file(const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code ec;
    if (std::filesystem::equivalent(a, b, ec)) return true;
    return a.lexically_normal() == b.lexically_normal();
}

} // namespace

PackageInstances package_instances(const PrepareState& state) {
    const auto n = state.packages.size();
    PackageInstances out{ std::vector<bool>(n, false), std::vector<bool>(n, false) };
    if (n == 0) return out;
    auto& target = out.target;
    auto& host = out.host;
    std::vector<std::size_t> stack{0};
    target[0] = true;
    while (!stack.empty()) {
        const auto p = stack.back();
        stack.pop_back();
        for (auto const& e : state.dependencyEdges) {
            if (e.consumerPackageIndex != p || e.buildTable
                || !e.matches_mutex_instance(MutexGroupInstance::Target)) continue;
            const auto d = e.dependencyPackageIndex;
            if (d >= n || target[d]) continue;
            target[d] = true;
            stack.push_back(d);
        }
    }
    for (auto const& e : state.dependencyEdges)
        if (e.buildTable && e.matches_mutex_instance(MutexGroupInstance::Build)
            && e.dependencyPackageIndex < n && !host[e.dependencyPackageIndex]) {
            host[e.dependencyPackageIndex] = true;
            stack.push_back(e.dependencyPackageIndex);
        }
    while (!stack.empty()) {
        const auto p = stack.back();
        stack.pop_back();
        for (auto const& e : state.dependencyEdges) {
            // An edge of the target's reading of the consumer's table is not
            // the build program's (SPEC-004 §4.8); a deferred feature-dep of
            // the target instance is not either (mcpp#1071).
            if (e.consumerPackageIndex != p || e.targetRowOnly
                || !e.matches_mutex_instance(MutexGroupInstance::Build)) continue;
            const auto d = e.dependencyPackageIndex;
            if (d >= n || host[d]) continue;
            host[d] = true;
            stack.push_back(d);
        }
    }
    // A slot only build programs' resolutions hold is a module of a build
    // program and never the target's (design 2026-11-19 §21 A1), whichever
    // edges reach it.
    std::vector<bool> targetRecord(n, false), programRecord(n, false);
    for (auto const& [k, r] : state.resolved)
        if (r.depIndex + 1 < n) (k.scope.empty() ? targetRecord : programRecord)[r.depIndex + 1] = true;
    for (std::size_t i = 1; i < n; ++i)
        if (programRecord[i] && !targetRecord[i] && !state.packages[i].selectedMember) {
            target[i] = false;
            host[i] = true;
        }
    // A slot a move left with no resolution is an instance of neither.
    for (auto const i : state.withdrawnSlots)
        if (i < n) target[i] = host[i] = false;
    return out;
}

// The packages the shipped graph reaches: the root's and the selected
// members' ordinary edges and theirs, no `[build-dependencies]` and no
// `[dev-dependencies]` edge. A target instance outside it serves the tests only.
static std::vector<bool> shipped_packages(const PrepareState& state) {
    const auto n = state.packages.size();
    std::vector<bool> shipped(n, false);
    std::vector<std::size_t> stack;
    for (std::size_t i = 0; i < n; ++i)
        if (i == 0 || state.packages[i].selectedMember) { shipped[i] = true; stack.push_back(i); }
    while (!stack.empty()) {
        const auto p = stack.back();
        stack.pop_back();
        for (auto const& e : state.dependencyEdges) {
            if (e.consumerPackageIndex != p || e.buildTable || e.devTable
                || !e.matches_mutex_instance(MutexGroupInstance::Target)) continue;
            const auto d = e.dependencyPackageIndex;
            if (d >= n || shipped[d]) continue;
            shipped[d] = true;
            stack.push_back(d);
        }
    }
    return shipped;
}

static void step6_instances(PrepareState& state) {
    const auto n = state.packages.size();
    if (n == 0) return;
    const auto [target, host] = package_instances(state);
    const auto shipped = shipped_packages(state);
    for (std::size_t d = 1; d < n; ++d) {
        state.packages[d].hostInstance = host[d];
        state.packages[d].devOnly = target[d] && !shipped[d];
        // A package no edge mentions is a bookkeeping gap, not a build
        // dependency: it keeps its target instance. A slot no resolution
        // holds is compiled by neither plan.
        state.packages[d].buildTimeOnly = (!target[d] && host[d]) || state.withdrawnSlots.contains(d);
        auto const& pkg = state.packages[d].manifest.package;
        mcpp::log::info("edges", std::format(
            "{}{}: {}{}", pkg.namespace_.empty() ? "" : pkg.namespace_ + ".", pkg.name,
            target[d] ? "target" : "", host[d] ? (target[d] ? " + build-program" : "build-program")
                                               : ""));
    }
    for (std::size_t d = 1; d < n; ++d)
        if (state.packages[d].buildTimeOnly) withdraw_link_flags(state, d);
}

static void step6_check_version_floors_closure(PrepareState& state) {
    // ─── Feature activation (Cargo-style, additive) ────────────────────
    // activated(pkg) = pkg.[features].default ∪ features requested for it
    // (root: --features; deps: the root dep spec's `features = [...]`).
    // Implied features expand transitively. Each active feature becomes
    // -DMCPP_FEATURE_<NAME> on that package's compile flags.
    // (Transitive dep→dep feature requests are not yet propagated.)
    // Also captured here: the root package's active feature set, reused below
    // for the [targets.*] required_features gate.
    // Capability accumulation (Stage 3): which packages provide each capability,
    // and which (capability, requiring-package) pairs need binding. Filled by
    // apply() as each package's features activate; bound after the loops below.
    // `requires_abi`: (what, requirer). See Manifest::requiresAbiThreads.
    // Same shape, for the second `abi` member (A1/A6). Two vectors rather
    // than one tagged one, because every reader below already asks "threads
    // or exceptions" as two separate questions.
    // Who claimed sole provision of what. Separate from capProviders because
    // the question it answers is different: capProviders asks "can this
    // requirement be satisfied", this asks "can these two coexist at all".
    // Callable twice: once here, for what the manifests and the
    // dependencies' build programs declared, and once more after the
    // root's build program has run -- a rule package it imports states
    // its facts and floors from there (`mcpp::fact` / `mcpp::floor`),
    // and a check that ran only before it would never see them.
    // package name -> device-kind sources of its effective source set, filled
    // by the narrowing pass after feature application and read at both
    // build-program run sites (MCPP_DEVICE_SOURCES).
    // Keyed by the package's ROOT DIRECTORY, not by its name. Two packages in
    // one graph may share a bare name and differ only by namespace — that is
    // what namespaces are for — and a name key would hand one package's
    // device sources to the other's build program with nothing reporting it.
    state.checkVersionFloors = [&]() -> std::optional<std::string> {
        std::map<std::string, std::pair<std::string, std::string>> facts;  // name -> (version, who)
        // #634, A9: THE TARGET'S PLATFORM FLOOR IS A FACT THE ENGINE STATES,
        // in the platform's own words. A dependency that needs Android API 23
        // writes `android.api-level >= 23` as an ordinary `version-floor`
        // requirement and is refused before compiling when the application
        // targets less. The floor is not raised for it: the value is already
        // inside the compiler's `--target` by now, and which devices an
        // application installs on is the application's decision. A row that
        // states no such fact (a desktop Linux build) leaves the requirement
        // silent, so a requirement needs no selector. The engine's value is
        // entered first, so a package stating the same name cannot replace it.
        std::map<std::string, std::string> platformFactOrigin;   // name -> the key that sets it
        if (state.tc) {
            if (auto t = mcpp::toolchain::triple::parse(state.tc->targetTriple);
                t && (t->is_android() || t->is_apple())) {
                const auto value = min_platform_version(*state.m, *t, state.tc->binaryPath);
                std::string name, origin;
                if (t->is_android()) {
                    auto* row = find_target_entry(*state.m, *t);
                    name = "android.api-level";
                    origin = row && row->minApiLevel > 0
                        ? std::format("[target.{}] min_api_level", t->str())
                        : std::format("the toolchain's lowest supported level, because "
                                      "[target.{}] min_api_level is not set", t->str());
                } else if (t->is_ios()) {
                    name = "ios.deployment-target";
                    origin = state.iosFloorFromSdk
                        ? std::string("the located SDK's version, because [build] "
                                      "ios_deployment_target is not set")
                        : std::string("[build] ios_deployment_target");
                } else {
                    name = "macos.deployment-target";
                    origin = state.m->buildConfig.macosDeploymentTarget.empty()
                        ? std::string("mcpp's default for macOS, because [build] "
                                      "macos_deployment_target is not set")
                        : std::string("[build] macos_deployment_target");
                }
                if (!value.empty()) {
                    facts.emplace(name, std::pair{value, std::string{}});
                    platformFactOrigin.emplace(name, std::move(origin));
                }
            }
        }
        for (std::size_t pi = 0; pi < state.packages.size(); ++pi) {
            // The root's claims live in *m: its build program mutates
            // *m, and packages[0] is a snapshot taken before it ran.
            const auto& mf  = pi == 0 ? *state.m : state.packages[pi].manifest;
            const auto who = mf.package.name;
            for (auto const& entry : mf.runtimeConfig.provides) {
                auto fact = mcpp::build::parse_version_fact(entry);
                if (fact.valid()) facts.emplace(fact.name, std::pair{fact.version, who});
            }
        }
        for (std::size_t pi = 0; pi < state.packages.size(); ++pi) {
            // The root's claims live in *m: its build program mutates
            // *m, and packages[0] is a snapshot taken before it ran.
            const auto& mf  = pi == 0 ? *state.m : state.packages[pi].manifest;
            const auto who = mf.package.name;
            for (auto const& req : mf.runtimeConfig.requirements) {
                if (req.kind != "version-floor") continue;
                auto floor = mcpp::build::parse_version_floor(req.value);
                if (!floor.valid()) {
                    return std::format(
                        "`{}` declares a version-floor requirement mcpp "
                        "cannot read: '{}'.\n"
                        "       The shape is `<name> >= <version>`, e.g. "
                        "`cuda.driver >= 12.0`.", who, req.value);
                }
                auto it = facts.find(floor.name);
                if (it == facts.end()) continue;      // nobody stated it
                auto met = mcpp::build::version_at_least(it->second.first,
                                                        floor.version);
                if (!met || *met) continue;
                refusal::record(refusal::Code::VersionFloorUnmet);
                if (auto origin = platformFactOrigin.find(floor.name);
                    origin != platformFactOrigin.end())
                    return std::format(
                        "`{}` requires {} >= {}, and this build targets {}.\n"
                        "         set by: {}\n"
                        "       This is checked before anything is compiled "
                        "because the failure it prevents is not:\n"
                        "       a library that needs a newer platform links "
                        "cleanly and fails on the device that lacks it.",
                        who, floor.name, floor.version, it->second.first,
                        origin->second);
                return std::format(
                    "`{}` requires {} >= {}, and {} is stated as {}.\n"
                    "         stated by: {}\n"
                    "       This is checked before anything is compiled "
                    "because the failure it prevents is not:\n"
                    "       a build against too-new a runtime links "
                    "cleanly and fails at first use.",
                    who, floor.name, floor.version, floor.name,
                    it->second.first, it->second.second);
            }
        }
        return std::nullopt;
    };
}

static void apply_package_features(PrepareState& state,
                                   std::size_t packageIndex,
                                   mcpp::modgraph::PackageRoot& pkg,
                                   const std::vector<std::string>& requested,
                                   bool seedDefault = true) {
    auto sanitize = [](std::string f) {
        for (auto& c : f)
            c = std::isalnum(static_cast<unsigned char>(c))
              ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : '_';
        return f;
    };
    auto active = feature_closure(pkg.manifest, requested, seedDefault);
    // Capability accumulation: package-level provides always count;
    // feature-scoped provides/requires count only when the feature is
    // active. Requirements are bound after all packages are processed.
    const auto& pcap = pkg.manifest.package.name;
    for (auto& cap : pkg.manifest.provides) state.capProviders[cap].push_back(packageIndex);
    for (auto& cap : pkg.manifest.exclusive) state.capExclusive[cap].push_back(packageIndex);
    for (auto& f : active) {
        if (auto it = pkg.manifest.featureProvides.find(f);
            it != pkg.manifest.featureProvides.end())
            for (auto& cap : it->second) state.capProviders[cap].push_back(packageIndex);
        if (auto it = pkg.manifest.featureRequires.find(f);
            it != pkg.manifest.featureRequires.end())
            for (auto& cap : it->second) state.capRequires.emplace_back(cap, packageIndex);
        if (auto it = pkg.manifest.featureRequiresAbiThreads.find(f);
            it != pkg.manifest.featureRequiresAbiThreads.end() && it->second)
            state.abiRequires.emplace_back(std::format("feature `{}`", f), pcap);
        if (auto it = pkg.manifest.featureRequiresAbiExceptions.find(f);
            it != pkg.manifest.featureRequiresAbiExceptions.end() && it->second)
            state.abiRequiresExceptions.emplace_back(std::format("feature `{}`", f), pcap);
        // The TARGET-AXIS per-feature form (A6):
        // `[target.<sel>.feature-requires-abi] <f>`, already reduced
        // by merge_conditional_config to the selectors that matched
        // and asked. Named by the selector, as written, not "feature
        // `f`" -- the feature only decided whether the section counts;
        // the selector is what asked for the switch.
        if (auto it = pkg.manifest.targetFeatureRequiresAbiThreads.find(f);
            it != pkg.manifest.targetFeatureRequiresAbiThreads.end() && !it->second.empty())
            state.abiRequires.emplace_back(
                std::format("[target.'{}']", it->second.front()), pcap);
        if (auto it = pkg.manifest.targetFeatureRequiresAbiExceptions.find(f);
            it != pkg.manifest.targetFeatureRequiresAbiExceptions.end() && !it->second.empty())
            state.abiRequiresExceptions.emplace_back(
                std::format("[target.'{}']", it->second.front()), pcap);
    }
    if (pkg.manifest.requiresAbiThreads)
        state.abiRequires.emplace_back("the package", pcap);
    if (pkg.manifest.requiresAbiExceptions)
        state.abiRequiresExceptions.emplace_back("the package", pcap);
    // `[target.<sel>] requires_abi` (A6): the package-wide form of the
    // same target-axis requirement, one entry per matching selector
    // that asked.
    for (auto const& sel : pkg.manifest.targetRequiresAbiThreads)
        state.abiRequires.emplace_back(std::format("[target.'{}']", sel), pcap);
    for (auto const& sel : pkg.manifest.targetRequiresAbiExceptions)
        state.abiRequiresExceptions.emplace_back(std::format("[target.'{}']", sel), pcap);
    // A DEPENDENCY'S OWN `[target.<selector>.abi]` DOES NOT CHANGE THE
    // BUILD. The switch belongs to the artefact, which the root decides;
    // a table written in a dependency is reported rather than silently
    // ignored, and points at the key a dependency does have. Covers
    // BOTH members: a dependency that declares only `exceptions` must
    // be reported exactly as one that declares only `threads`.
    // A row the package inherits from this build's workspace
    // (`[workspace.target.<sel>.abi]`) is the root's statement, and is
    // not reported for each member that receives it (mcpp#954: 262
    // warnings for one table). Another workspace's row is not this
    // build's root, and is reported as the package's own is.
    const auto& abi = pkg.manifest.buildConfig;
    const auto statedIn = abi.abiDeclaredByPackage ? pkg.manifest.sourcePath : abi.abiInheritedFrom;
    const bool rootStated = !abi.abiDeclaredByPackage && !abi.abiInheritedFrom.empty()
        && state.wsManifest && same_file(abi.abiInheritedFrom, state.wsManifest->sourcePath);
    if (pcap != state.m->package.name && !rootStated
        && (abi.abiDeclaredByPackage || !abi.abiInheritedFrom.empty()))
        mcpp::diag::warning("abi/dependency-table", std::format(
            "`{}` declares [target.<selector>.abi], which only the root manifest "
            "decides ({}); a dependency states what it needs with "
            "`requires_abi = {{ threads = true }}` or "
            "`requires_abi = {{ exceptions = true }}`, and a workspace states the "
            "build's abi in [workspace.target.<selector>.abi]", pcap,
            statedIn.empty() ? std::string("its manifest") : statedIn.generic_string()));
    // `[targets.*] required_features` on a DEPENDENCY.
    //
    // THIS GATE EXISTED ONLY FOR THE ROOT. The root's targets are
    // filtered further down against the root's own active features;
    // a dependency's were never filtered at all, so a descriptor that
    // wrote `required_features` on a target got the opposite of what
    // it asked for: the target was built for EVERY consumer, whether
    // or not the feature was active. For a `kind = "shared"` target
    // that is not a cosmetic difference — its mere presence changes
    // how the whole package is linked into every consumer.
    //
    // Gated against THIS package's active set, not the root's. A
    // feature name is package-scoped, so the root's set is a different
    // vocabulary that happens to share a type.
    //
    // LIBRARY TARGETS ONLY, and the exclusion is load-bearing.
    //
    // A target requested as a HOST TOOL is what was ASKED FOR, so its
    // `required_features` become that sub-build's INPUTS instead of a
    // gate — docs/05 §2.2 says so in as many words. An earlier
    // revision of this gate erased every kind, with a comment claiming
    // the tool path "re-enters prepare_build with the dependency as
    // the ROOT, so it never reaches this code". That was written from
    // memory rather than read: the tool LOOKUP runs several hundred
    // lines BELOW this point, against this very manifest, and it found
    // an empty target list. `187_dep_host_tool.sh` caught it.
    //
    // Restricting the gate to libraries is not a workaround, it is the
    // rule: a dependency's `bin` target produces no link unit in this
    // build (make_plan only walks the ROOT's targets), so leaving it in
    // place costs nothing. What the gate exists for is the shape where
    // a target's mere presence changes how the package is linked into
    // every consumer — and that is exactly a `shared` or `lib` target.
    // A selected workspace member builds every target, so every one
    // of its targets is gated, as a root's are (§15).
    for (auto& t : pkg.manifest.targets) {
        if (t.kind != mcpp::manifest::Target::Entry) continue;
        t.inactiveFeatures.clear();
        for (auto const& rf : t.requiredFeatures)
            if (std::find(active.begin(), active.end(), rf) == active.end())
                t.inactiveFeatures.push_back(rf);
    }
    std::erase_if(pkg.manifest.targets,
                  [&](const mcpp::manifest::Target& t) {
        if (t.kind == mcpp::manifest::Target::Entry) return false;
        if (!pkg.selectedMember
            && t.kind != mcpp::manifest::Target::Library
            && t.kind != mcpp::manifest::Target::SharedLibrary)
            return false;
        for (auto const& rf : t.requiredFeatures)
            if (std::find(active.begin(), active.end(), rf) == active.end())
                return true;
        return false;
    });

    // IN THE ORDER OF THEIR NAMES, NOT OF THEIR ACTIVATION. `active`
    // holds a package's features in the order the root's graph turned
    // them on, so the same set gave one command line under one root and
    // another under the next; members of a workspace share a build
    // directory, and every unit of the package was compiled again for
    // an order (mcpp#945: `-DMCPP_FEATURE_ENGINE -DMCPP_FEATURE_PROGRAM`
    // against `-DMCPP_FEATURE_OBJECT -DMCPP_FEATURE_ENGINE`, 34 edges).
    auto named = active;
    std::ranges::sort(named);
    for (auto& f : named) {
        auto def = "-DMCPP_FEATURE_" + sanitize(f);
        pkg.manifest.buildConfig.cflags.push_back(def);
        pkg.manifest.buildConfig.cxxflags.push_back(def);
        pkg.privateBuild.cflags.push_back(def);
        pkg.privateBuild.cxxflags.push_back(def);
        // Feature System v2 Stage 1: package-owned `defines` declared on
        // this feature ride alongside the automatic MCPP_FEATURE_ macro.
        // Bare names desugar to -D<x>, matching [targets.*] `defines`.
        if (auto it = pkg.manifest.buildConfig.featureDefines.find(f);
            it != pkg.manifest.buildConfig.featureDefines.end())
            for (auto& d : it->second) {
                auto fdef = mcpp::manifest::flag_element("-D" + d);
                pkg.manifest.buildConfig.cflags.push_back(fdef);
                pkg.manifest.buildConfig.cxxflags.push_back(fdef);
                pkg.privateBuild.cflags.push_back(fdef);
                pkg.privateBuild.cxxflags.push_back(fdef);
                // Interface-propagate the user-declared feature define:
                // a header-only dependency's switch (e.g. EIGEN_USE_BLAS)
                // only takes effect in the TU that includes its headers,
                // so consumers that enable the feature must see it too.
                // computeUsageRequirements() flows publicUsage flags into
                // each consumer's privateBuild along Public/Interface
                // edges, mirroring include_dirs. The automatic
                // MCPP_FEATURE_<NAME> macro stays private to the owning
                // package (it is a build signal, not a public contract).
                pkg.publicUsage.cflags.push_back(fdef);
                pkg.publicUsage.cxxflags.push_back(fdef);
            }
    }
    // The same set, in the same order, gives the package's include directories: the
    // headers a consumer is handed belong to the configuration its macros name.
    joinFeatureIncludeDirs(state, pkg, named);
    // Feature-gated sources (e.g. gtest's gtest_main.cc behind "main"):
    // drop EVERY feature-listed glob from the default build, then add
    // back only the ones whose feature is active. Runs even when no
    // feature is active, so a gated source is excluded by default.
    //
    // The DROP is build-mode only (!state.includeDevDeps). `mcpp test`
    // (state.includeDevDeps) keeps the full surface so the dev-dependency
    // track's per-test main detection (run_tests / make_plan) still sees
    // gtest_main.cc and prunes it per test — the two tracks stay
    // decoupled; gtest's descriptor keeps gtest_main.cc in base `sources`
    // too, so skipping the drop leaves it visible.
    //
    // The ADD runs in BOTH modes. A descriptor may list a glob ONLY under
    // `features` and never in base `sources` (xpkg's `features.X.sources`
    // lands in featureSources alone — compat.spdlog's `compiled`,
    // compat.cjson's `utils`, compat.eigen's `eigen_blas`). Gating the add
    // on !state.includeDevDeps meant those sources were never compiled under
    // `mcpp test` → link-time `undefined reference` (the eigen_blas
    // `dgemm_` failure, long misread as a linking follow-up: it was
    // source-set resolution, not linking). Add is dedup'd so gtest's
    // doubly-listed gtest_main.cc cannot land twice.
    auto& bc = pkg.manifest.buildConfig;
    if (!bc.featureSources.empty()) {
        // WHETHER A FEATURE *GATES* A SOURCE OR *PROVIDES* IT, AND
        // THE ANSWER IS WRITTEN IN THE MANIFEST ALREADY.
        //
        // Two families of package reach this code and they want
        // opposite things under `mcpp test`:
        //
        //   gtest         lists `*/googletest/src/gtest_main.cc` in
        //                 base `sources` AND under `features.main`.
        //                 The package provides the file unconditionally;
        //                 the feature is a gate over it. The
        //                 dev-dependency track's per-test main detection
        //                 must still SEE it in order to prune it per
        //                 test, so an inactive gate must not make it
        //                 vanish.
        //
        //   riscv-virt-rt names `src/kal/**` under `features.openkal`
        //                 and nowhere else. The package does not provide
        //                 those files at all without the feature — the
        //                 headers they include arrive through that
        //                 feature's `[feature-deps]` — so compiling them
        //                 fails on `'openkal/abort.h' file not found`.
        //
        // The discriminator is membership in base `sources`, evaluated
        // BEFORE the drop below removes it. A glob in both places is a
        // gate; a glob in one place is a provider.
        //
        // THIS IS THE FOURTH ATTEMPT, AND THE THIRD WAS ABANDONED ON
        // A MISTAKEN READING. It was recorded as failing because
        // "gtest's base entry is a glob that MATCHES the file rather
        // than the same string". Measured against the descriptor the
        // index actually carries, the two entries are byte-identical
        // (`compat.gtest.lua` lines 71 and 90). The criterion was
        // sound; what it was applied to was not — the earlier attempt
        // compared against `bc.sources` AFTER `drop()` had already
        // removed the entry, so the membership test could only ever be
        // false.
        std::set<std::string> baseGlobs(bc.sources.begin(), bc.sources.end());
        baseGlobs.insert(pkg.manifest.modules.sources.begin(),
                         pkg.manifest.modules.sources.end());
        if (!state.includeDevDeps) {
            // glob → owned by at least one ACTIVE feature?
            std::set<std::string> activeNow(active.begin(), active.end());
            std::map<std::string, bool> gated;
            for (auto& [f, globs] : bc.featureSources)
                for (auto& g : globs)
                    gated[g] = gated[g] || activeNow.contains(f);
            auto drop = [&](std::vector<std::string>& v) {
                std::erase_if(v, [&](const std::string& s) { return gated.contains(s); });
            };
            drop(bc.sources);
            drop(pkg.manifest.modules.sources);
            // Dropping the glob STRING is not enough: files it matches
            // may still be covered by a broader base glob (the default
            // src/** — the mcpp.toml G5 case). An inactive gate becomes
            // a `!` exclusion so the gate actually gates; active gates
            // are re-added below.
            for (auto& [g, isActive] : gated) {
                if (isActive || g.starts_with("!")) continue;
                bc.sources.push_back("!" + g);
                pkg.manifest.modules.sources.push_back("!" + g);
            }
        }
        else {
            // `mcpp test`. The gate that build mode applies wholesale is
            // applied here only to the globs the package provides
            // NOWHERE ELSE, which leaves gtest's doubly-listed source
            // visible and stops riscv-virt-rt's feature-only sources
            // from being compiled without their feature.
            //
            // THE `!` EXCLUSION IS THE WHOLE MECHANISM, NOT THE GLOB
            // REMOVAL. `src/kal/**` is never IN `bc.sources` — the
            // package declares no `sources` at all and its files are
            // matched by the inferred `src/**`. Erasing the string
            // erases nothing; only an exclusion gates.
            std::set<std::string> activeNow(active.begin(), active.end());
            std::map<std::string, bool> gated;
            for (auto& [f, globs] : bc.featureSources)
                for (auto& g : globs)
                    gated[g] = gated[g] || activeNow.contains(f);
            for (auto& [g, isActive] : gated) {
                if (isActive || g.starts_with("!")) continue;
                if (baseGlobs.contains(g)) continue;   // a gate, not a provider
                bc.sources.push_back("!" + g);
                pkg.manifest.modules.sources.push_back("!" + g);
            }
        }
        std::set<std::string> activeSet(active.begin(), active.end());
        auto add = [](std::vector<std::string>& v, const std::string& g) {
            if (std::ranges::find(v, g) == v.end()) v.push_back(g);
        };
        for (auto& [f, globs] : bc.featureSources) {
            if (!activeSet.contains(f)) continue;
            for (auto& g : globs) {
                add(bc.sources, g);
                add(pkg.manifest.modules.sources, g);
            }
        }
    }
    // #253: per-feature per-glob flags — fold each ACTIVE feature's
    // entries into the base globFlags funnel. Everything downstream
    // (scanner glob match, per-TU flag landing, zero-hit warning,
    // fingerprint serialization) consumes the ONE vector unchanged.
    // Appended AFTER base entries, features in map (= name) order, so
    // application order is deterministic and a feature rule wins over
    // a broader base rule via "last flag wins". An inactive feature
    // contributes nothing — its dead globs no longer exist to warn
    // about. Deliberately OUTSIDE any state.includeDevDeps gate: like the
    // sources ADD above, `mcpp build` and `mcpp test` must agree
    // (0.0.94 dual-path invariant). featureOrigin tags the entry so
    // the scanner's zero-hit warning can name the owning feature.
    //
    // Routed through the SAME append(BuildInputs&) the cfg axis uses
    // (#258): both axes are contributing additive build inputs, so
    // "how does a contribution combine with the base" must have one
    // answer. Only the flags half of the feature axis is expressible
    // that way — feature `sources` above carry DROP-then-ADD
    // semantics, and feature `defines` are interface contributions
    // that propagate along Public edges, so neither is a plain
    // append and neither belongs in BuildInputs.
    for (auto& [f, entries] : bc.featureFlags) {
        if (std::ranges::find(active, f) == active.end()) continue;
        mcpp::manifest::BuildInputs contribution;
        for (auto const& gf : entries) {
            auto tagged = gf;
            tagged.featureOrigin = f;
            contribution.globFlags.push_back(std::move(tagged));
        }
        mcpp::manifest::append(bc, contribution);
    }
}

static std::expected<void, std::string> step6_activate_features(PrepareState& state) {
        if (!state.packages.empty()) {
            auto rootReq = parse_feature_request(state.overrides.features);
            // Strict schema check: a requested feature must exist in the
            // target package's [features] table when one is declared (a
            // package with no [features] accepts any request — pure-define
            // usage). Covers backend= sugar (feature backend-<x>) too.
            auto unknown_requested = [](const mcpp::manifest::Manifest& pm,
                                        const std::vector<std::string>& requested)
                -> std::optional<std::string> {
                if (pm.featuresMap.empty()) return std::nullopt;
                for (auto& f : requested)
                    if (!pm.featuresMap.contains(f)) return f;
                return std::nullopt;
            };
            if (auto bad = unknown_requested(state.packages[0].manifest, rootReq)) {
                auto msg = std::format(
                    "--features requests '{}' which [features] does not declare", *bad);
                if (state.overrides.strict) return std::unexpected(msg);
                mcpp::diag::warning("features/request", msg);
            }
            auto resolvedRootReq = apply_mutex_selection(
                state, state.packages[0].manifest, 0, /*buildProgramInstance=*/false, rootReq);
            apply_package_features(state, 0, state.packages[0], resolvedRootReq);
            for (auto& f : feature_closure(*state.m, resolvedRootReq)) state.activeRootFeatures.insert(f);
            state.activeFeaturesByPackage[0] = feature_closure(state.packages[0].manifest, resolvedRootReq, true);
        }
        // #242/#243: the feature request for a dependency PACKAGE, aggregated
        // over ALL its incoming edges (a package may be depended on by several
        // consumers — diamond — or reached only transitively). Cargo semantics:
        // requested features UNION; default-features stays on unless EVERY
        // consumer opted out. Sourcing this from the authoritative edge graph —
        // rather than scanning only the root manifest's direct deps — makes
        // activation AGREE with resolution (mergeActiveFeatureDeps, which reads
        // the true per-edge spec): a transitive dep's requested features and its
        // consumer's `default-features = false` are no longer silently dropped.
        InstanceRequests requests(state, [&](const DependencyEdge& edge, bool buildProgram) {
            return serves_instance(state, edge, buildProgram); });
        state.buildProgramFeaturesByPackage.assign(state.packages.size(), {});
        for (std::size_t i = 1; i < state.packages.size(); ++i) {
            auto& pname = state.packages[i].manifest.package.name;
            if (state.packages[i].hostInstance) {
                auto [hreq, hdef] = aggregatedRequest(state, requests, i, Instance::BuildProgram);
                auto resolvedHreq = apply_mutex_selection(
                    state, state.packages[i].manifest, i, /*buildProgramInstance=*/true, std::move(hreq));
                state.buildProgramFeaturesByPackage[i] =
                    feature_closure(state.packages[i].manifest, resolvedHreq, hdef);
            }
            const bool isBuildOnly = state.packages[i].buildTimeOnly;
            auto [req, depDefaultFeatures] = aggregatedRequest(
                state, requests, i, isBuildOnly ? Instance::BuildProgram : Instance::Target);
            auto resolvedReq = apply_mutex_selection(
                state, state.packages[i].manifest, i, isBuildOnly, std::move(req));
            if (!resolvedReq.empty() && !state.packages[i].manifest.featuresMap.empty()) {
                for (auto& f : resolvedReq) {
                    if (state.packages[i].manifest.featuresMap.contains(f)) continue;
                    auto msg = std::format(
                        "dependency '{}' does not declare requested feature '{}' "
                        "in its [features] table", pname, f);
                    if (state.overrides.strict) return std::unexpected(msg);
                    mcpp::diag::warning("features/request", msg);
                }
            }
            // Always apply: even with no requested/default feature, a dep with
            // feature-gated sources must have those sources dropped by default.
            // depDefaultFeatures carries the consumer's `default-features = false`
            // (#242): when opted out, the dep's [features].default is not seeded.
            apply_package_features(state, i, state.packages[i], resolvedReq, depDefaultFeatures);
            if (state.activeFeaturesByPackage.size() <= i)
                state.activeFeaturesByPackage.resize(i + 1);
            state.activeFeaturesByPackage[i] =
                feature_closure(state.packages[i].manifest, resolvedReq, depDefaultFeatures);
        }

    return {};
}

static std::expected<void, std::string> step6_device_extensions_and_rules(PrepareState& state) {
        // ─── Device extensions a rule dependency declared ──────────────────
        //
        // A rule package states which device extensions it compiles, on the
        // feature that provides the rule. Collected here, after features are
        // activated, because only an ACTIVE feature's declaration applies: a
        // collection carrying a CUDA rule and a shader rule must not make `.cu`
        // a device source in a project that asked for the shader rule alone.
        //
        // Written into the CONSUMER's `[build]` so every site that already
        // builds an extension table for a package picks it up without a second
        // plumbing route.
        //
        // THE POSITION IS LOAD-BEARING. It sits after feature activation and
        // before the extension table that narrows the constrained globs, which
        // is the first reader. Placed after that table instead, the declared
        // extensions arrive too late to classify anything: the device source
        // list comes out empty, the rule is handed nothing, it generates no
        // module, and the failure surfaces three edges away as `failed to read
        // compiled module` on the interface the consumer imported. Measured.
        //
        // It is what makes a new device language cost no engine change. Adding
        // `.slang` to the built-in table required an mcpp release and a version
        // bump in the rule package's CI before its rule could route one file;
        // a language arriving this way needs neither.
        // What each package's active rules claim, kept until its device
        // sources are known (#715, the filter below).
        struct RuleClaim {
            std::string              module;
            std::vector<std::string> extensions;
            std::string              provider;   // "<ns>:<name>", for the report
        };
        std::vector<std::vector<RuleClaim>> ruleClaims(state.packages.size());
        for (std::size_t ci = 0; ci < state.packages.size(); ++ci) {
            std::vector<std::string> collected;
            std::vector<std::string> ruleModules;
            for (auto const& edge : state.dependencyEdges) {
                if (edge.consumerPackageIndex != ci) continue;
                if (edge.dependencyPackageIndex >= state.packages.size()) continue;
                auto const& dep = state.packages[edge.dependencyPackageIndex];
                // The features of the instance this edge reaches: a rule is
                // requested through `[build-dependencies]` (mcpp#797), or the
                // deferred feature-deps of that instance (mcpp#1071).
                const bool buildInstance = edge.mutexGroupInstance
                    ? *edge.mutexGroupInstance == MutexGroupInstance::Build
                    : edge.buildTable;
                const auto& byInstance = buildInstance ? state.buildProgramFeaturesByPackage
                                                       : state.activeFeaturesByPackage;
                const auto& depFeatures =
                    edge.dependencyPackageIndex < byInstance.size()
                        ? byInstance[edge.dependencyPackageIndex]
                        : edge.requestedFeatures;
                for (auto const& f : depFeatures) {
                    auto it = dep.manifest.featureDeviceExtensions.find(f);
                    if (it == dep.manifest.featureDeviceExtensions.end()) continue;
                    for (auto const& e : it->second)
                        if (std::ranges::find(collected, e) == collected.end())
                            collected.push_back(e);
                    // The module a synthesised build program imports for this
                    // rule. Declared by the feature rather than scanned out of
                    // its source, because the program has to be WRITTEN before
                    // anything is compiled and a build that scanned a
                    // dependency to decide what to write would order the two
                    // the wrong way round.
                    // `rule_module` names one of the modules the feature's
                    // own sources declare (SPEC-008 I2 as amended, mcpp#797):
                    // a name nothing declares would be imported by the
                    // synthesised program and fail as an unknown module.
                    if (auto mit = dep.manifest.featureRuleModule.find(f);
                        mit != dep.manifest.featureRuleModule.end()) {
                        std::vector<std::string> declared;
                        if (auto fs = dep.manifest.buildConfig.featureSources.find(f);
                            fs != dep.manifest.buildConfig.featureSources.end())
                            for (auto const& g : fs->second)
                                for (auto const& file : mcpp::modgraph::expand_glob(dep.root, g)) {
                                    std::ifstream in(file, std::ios::binary);
                                    const std::string text{std::istreambuf_iterator<char>(in), {}};
                                    for (auto& d : mcpp::pm::declared_module_roots(text))
                                        declared.push_back(std::move(d));
                                }
                        if (std::ranges::find(declared, mit->second) == declared.end()) {
                            std::string list;
                            for (auto const& d : declared) list += (list.empty() ? "" : ", ") + d;
                            return std::unexpected(std::format(
                                "{}: feature \"{}\" states `rule_module = \"{}\"`, and no unit "
                                "among its sources declares that module (they declare: {})",
                                dep.manifest.package.name, f, mit->second,
                                list.empty() ? "nothing" : list));
                        }
                    }
                    if (auto mit = dep.manifest.featureRuleModule.find(f);
                        mit != dep.manifest.featureRuleModule.end()
                        && std::ranges::find(ruleModules, mit->second) == ruleModules.end()) {
                        ruleModules.push_back(mit->second);
                        ruleClaims[ci].push_back(RuleClaim{
                            mit->second, it->second,
                            std::format("{}:{}", dep.manifest.package.namespace_,
                                        dep.manifest.package.name)});
                    }
                }
            }
            if (!collected.empty()) {
                if (ci == 0) state.m->buildConfig.deviceExtensions = collected;
                state.packages[ci].manifest.buildConfig.deviceExtensions = std::move(collected);
            }
            if (!ruleModules.empty()) {
                // THE ROOT'S MANIFEST IS TWO OBJECTS. `packages[0]` holds a COPY
                // made by `makePackageRoot`, and the build-program environment for the
                // root reads `*m`. Writing only the copy left the synthesis with
                // an empty list and the shaders uncompiled, with a refusal that
                // named the missing build program rather than the missing write.
                if (ci == 0) state.m->buildConfig.ruleModules = ruleModules;
                state.packages[ci].manifest.buildConfig.ruleModules = std::move(ruleModules);
            }
        }

        // ── Constrained source globs: narrow to what this build targets ────
        //
        // A `{ glob = "...", accel = "..." }` entry in `[build] sources` says
        // what its files are FOR. Three outcomes, all decided here and none in
        // the scanner, which keeps reading a plain list of globs:
        //
        //   - the glob matches nothing: refused, naming the glob. An empty
        //     match is a typo or a moved directory, not a no-op, and the
        //     failure it would otherwise become is a kernel that is never
        //     compiled and a link that resolves nothing.
        //   - the build asks for no accelerator: the glob is EXCLUDED, with the
        //     same `!` mechanism feature gates use -- removing the string is not
        //     enough when a broader glob (the default `src/**`) covers the same
        //     files. This is how `--no-accel` yields the CPU-only variant.
        //   - the build asks for one: the constraint must lie within it, or the
        //     build is refused naming both. A file compiled for sm_89 under a
        //     build that targets sm_80 is not a variant, it is a mismatch.
        //
        // Device-kind files the effective set still matches are collected per
        // package for the build program (MCPP_DEVICE_SOURCES); the engine has
        // no compile rule for them and never will.
        {
            const auto buildAccel = mcpp::pack::parse_accel(state.resolvedAccel());
            for (std::size_t i = 0; i < state.packages.size(); ++i) {
                auto& pkg = state.packages[i];
                auto& bc  = pkg.manifest.buildConfig;
                std::set<std::string> excludedGlobs;
                for (auto const& sc : bc.sourceConstraints) {
                    const auto checked = mcpp::pack::parse_accel_request(sc.accel);
                    if (!checked) return std::unexpected(std::format(
                        "`{}`: [build] sources entry '{}': {}",
                        pkg.manifest.package.name, sc.glob, checked.error()));
                    const auto hits = mcpp::modgraph::expand_glob(pkg.root, sc.glob);
                    if (hits.empty()) {
                        return std::unexpected(std::format(
                            "`{}`: [build] sources entry '{}' (accel = \"{}\") matches no file.\n"
                            "       A constrained glob names the files a device build needs; an\n"
                            "       empty match would leave nothing to compile for that device\n"
                            "       and say so only at the link, or never.",
                            pkg.manifest.package.name, sc.glob, sc.accel));
                    }
                    // A backend the package never declared. Checked BEFORE
                    // the build's own accel is consulted, because it is a
                    // property of the manifest alone and because the exclusion
                    // below would otherwise turn `accel = "cude12.9"` into a
                    // glob that is quietly never built. Only when the package
                    // states its backends -- `[package] accelerators` is
                    // optional, and a package that omits it has said nothing to
                    // contradict.
                    if (!pkg.manifest.package.accelerators.empty()) {
                        for (auto const& w : *checked) {
                            if (std::ranges::find(pkg.manifest.package.accelerators,
                                                  w.backend)
                                != pkg.manifest.package.accelerators.end()) continue;
                            std::string declared;
                            for (auto const& a : pkg.manifest.package.accelerators)
                                declared += (declared.empty() ? "" : ", ") + a;
                            refusal::record(refusal::Code::AccelBackendUndeclared);
                            return std::unexpected(std::format(
                                "`{}`: [build] sources entry '{}' names accelerator "
                                "backend \"{}\", which this package does not declare.\n"
                                "         [package] accelerators = [{}]\n"
                                "       A constrained glob is left out of builds that do "
                                "not name its\n"
                                "       backend, so a backend spelled wrong here is a file "
                                "that is never\n"
                                "       compiled and never mentioned.\n"
                                "       fix: correct the spelling, or add the backend to "
                                "`[package] accelerators`.",
                                pkg.manifest.package.name, sc.glob, w.backend, declared));
                        }
                    }
                    if (buildAccel.empty()) { excludedGlobs.insert(sc.glob); continue; }
                    const auto& want = *checked;

                    // A GLOB WHOSE BACKEND THIS BUILD NEVER NAMED IS NOT A
                    // MISMATCH, IT IS ABSENT.
                    //
                    // The refusal below is about a real disagreement: a file
                    // written for sm_89 in a build that targets sm_80 is not a
                    // variant. Across DIFFERENT backends there is no such
                    // disagreement. A package with a CUDA island and a Vulkan
                    // one, built with `--accel vulkan1.2`, is asking for the
                    // Vulkan half; refusing it made a build that names a SUBSET
                    // of a package's backends impossible, so a package could
                    // have several device backends only if every build took all
                    // of them.
                    //
                    // The glob is dropped exactly as `--no-accel` drops it, and
                    // the `cfg(accelerator = ...)` section carrying that
                    // backend's host half does not activate either, so the two
                    // halves stay together.
                    //
                    // What keeps a TYPO from becoming a silent exclusion is the
                    // check below, against `[package] accelerators`: a backend
                    // the package never declared is refused before this point.
                    bool backendNamed = false;
                    for (auto const& w : want)
                        for (auto const& b : buildAccel)
                            if (b.backend == w.backend) backendNamed = true;
                    if (!backendNamed) { excludedGlobs.insert(sc.glob); continue; }

                    if (!mcpp::pack::accel_accepts(buildAccel, want)) {
                        refusal::record(refusal::Code::AccelMismatch);
                        return std::unexpected(std::format(
                            "`{}`: [build] sources entry '{}' is constrained to accel \"{}\",\n"
                            "       which this build does not cover.\n"
                            "         this build targets: {}\n"
                            "       fix: build with `--accel` covering it, or `--no-accel` to\n"
                            "       leave every constrained glob out (the CPU-only variant).",
                            pkg.manifest.package.name, sc.glob,
                            mcpp::pack::accel_str(want),
                            mcpp::pack::accel_str(buildAccel)));
                    }
                }
                for (auto const& g : excludedGlobs) {
                    bc.sources.push_back("!" + g);
                    pkg.manifest.modules.sources.push_back("!" + g);
                }
                // The device-kind files the EFFECTIVE set matches, for the
                // build program, selected as the scanner selects them.
                const auto extTable = mcpp::extension_table_for(bc.moduleExtensions,
                                                                bc.deviceExtensions);
                const auto matched = mcpp::modgraph::select_sources(pkg.root, pkg.manifest.modules.sources,
                                                                    /*literals=*/false);
                std::vector<std::string> device;
                for (auto const& f : matched) {
                    if (mcpp::classify(f, extTable) != mcpp::SourceKind::Device) continue;
                    device.push_back(f.lexically_relative(pkg.root).generic_string());
                }
                state.deviceSourcesByPackage[pkg.root.string()] = std::move(device);
            }
        }

        // ── A rule applies to a package through a source it claims (#715) ──
        //
        // A feature activates a rule for the consumer; whether the rule has
        // anything to do there is answered by the consumer's sources. The
        // synthesised build program used to be written for every active rule,
        // so a package that only imports Qt -- no `.ui`, `.qrc` or `.ts`, no
        // `build.mcpp` -- compiled and ran a program that could only report
        // "nothing to do", on every configure. A rule now reaches the program
        // only when one of the package's device sources has an extension the
        // rule declared, classified by the same table the source scan uses. A
        // device source no active rule claims is still the orphan refused
        // below, and a package that wants a rule to run without claimed
        // sources writes its own `build.mcpp`.
        for (std::size_t ci = 0; ci < state.packages.size(); ++ci) {
            if (ruleClaims[ci].empty()) continue;
            auto& bc = state.packages[ci].manifest.buildConfig;
            const auto dit = state.deviceSourcesByPackage.find(state.packages[ci].root.string());
            std::vector<std::string> applies;
            for (auto const& claim : ruleClaims[ci]) {
                const auto table = mcpp::extension_table_for(bc.moduleExtensions,
                                                             claim.extensions);
                const bool claimed = dit != state.deviceSourcesByPackage.end()
                    && std::ranges::any_of(dit->second, [&](const std::string& rel) {
                           return mcpp::classify(std::filesystem::path(rel), table)
                               == mcpp::SourceKind::Device;
                       });
                if (!claimed) continue;
                applies.push_back(claim.module);
                // Said out loud, for the same reason the resolved toolchain is:
                // the manifest states the intent and the build states what that
                // came to.
                mcpp::ui::info("Rules", std::format("{} ({})", claim.module, claim.provider));
            }
            if (ci == 0) state.m->buildConfig.ruleModules = applies;
            bc.ruleModules = std::move(applies);
        }
        state.activeFeaturesByPackage.resize(state.packages.size());
    return {};
}

static std::expected<void, std::string> step6_xlings_workspace_from_graph(PrepareState& state) {
        // ── The GRAPH's `[xlings.workspace]`, provisioned BEFORE build.mcpp ──
        //
        // Same ordering rule as the host-tool block directly below, and for the
        // same reason: a build program consumes what was provisioned, so
        // provisioning after it has run is provisioning that did not happen.
        //
        // MEASURED, on the published `ggml-org:llamacpp@b10069.2`. That package
        // declares its shader compiler under the feature that needs it:
        //
        //     [feature-xlings.backend-vulkan]
        //     "xim:shaderc" = "2026.3"
        //
        // and its build program asks for it with `xpkg_dir`. As the ROOT it
        // works, because the root's pass runs early. As a DEPENDENCY it did
        // not: the graph's pass ran ~1700 lines further down, after every
        // build.mcpp, so `xpkg_dir` answered "" and the package refused its own
        // headline feature with the very declaration it had already made. A
        // clean `MCPP_HOME` pulled twenty-four xim payloads for that graph and
        // not shaderc.
        //
        // IT WAS INVISIBLE ON ANY MACHINE THAT HAD BUILT THE PACKAGE ITSELF.
        // Once `xim:shaderc` is in the registry for any reason, `xpkg_dir`
        // finds it and the ordering stops mattering; only an empty registry can
        // see this. The sandbox run is what caught it.
        //
        {
            // ONE CHECK OVER THE WHOLE GRAPH, at the site whose consequence it
            // describes. `merge_conditional_config` has three call sites and
            // returns void; this loop sees the root and every package that
            // reached the graph, and it runs before the first payload is
            // fetched, so a refusal costs nothing that has to be undone.
            if (auto why = layer_predicated_xlings_refusal(*state.runtimeOwnerManifest))
                return std::unexpected(*why);
            for (auto const& pkg : state.packages)
                if (auto why = layer_predicated_xlings_refusal(pkg.manifest))
                    return std::unexpected(*why);
            if (auto why = dependency_override_refusal(state))
                return std::unexpected(*why);
            auto split = state.graph_xlings_split();
            if (!split) {
                refusal::record(refusal::Code::ToolVersionConflict);
                return std::unexpected(split.error());
            }
            auto const& fromGraph = split->second;
            state.statedXlingsSpecs = split->first;
            state.statedXlingsSpecs.insert(state.statedXlingsSpecs.end(), fromGraph.begin(), fromGraph.end());
            if (!fromGraph.empty()) {
                if (auto cfg = state.get_cfg(true)) {
                    if (auto pv = provision_xlings_addresses(
                            **cfg, fromGraph, *state.root,
                            "[xlings.dependencies] entries declared by dependencies");
                        !pv) return std::unexpected(pv.error());
                }
            }
        }
    return {};
}

// The tools the active features of `library`'s build-program instance declare.
static std::vector<std::string> active_feature_tools(const PrepareState& state, std::size_t library) {
    std::vector<std::string> out;
    auto const& declared = state.packages[library].manifest.featureTools;
    for (auto const& f : state.buildProgramFeaturesByPackage[library]) {
        auto it = declared.find(f);
        if (it == declared.end()) continue;
        out.insert(out.end(), it->second.begin(), it->second.end());
    }
    return out;
}

// A FEATURE'S TOOLS REACH EVERY BUILD PROGRAM THAT LINKS THE PACKAGE'S LIBRARY
// (design 2026-11-19 §8.4, mcpp#955). A plugin's library runs inside the
// build program of whichever package links it -- a framework's user, reached
// through the framework -- and asks for its own program with
// `mcpp::dep_bin`. The edge into the plugin is the framework's, so the
// visibility above stopped at the framework and the user's program received
// "". With the feature active for the build-program instance, the program
// that links the library sees the tool, as the library's author declared.
static void grant_library_feature_tools(PrepareState& state, std::size_t consumer) {
    for (const auto library : state.buildProgramLibrariesByConsumer[consumer]) {
        if (library >= state.packages.size() || library >= state.buildProgramFeaturesByPackage.size())
            continue;
        for (auto const& tool : active_feature_tools(state, library))
            state.provisionGraph.visible[consumer].insert(
                prov::Provision{prov::Kind::Tool, library, tool});
    }
}

static std::expected<std::map<std::size_t, std::set<std::string>>, std::string>
step6_tool_requests(PrepareState& state) {
        // ── #355: HOST tool provisioning ────────────────────────────────────
        //
        // Runs AFTER feature activation (a tool target's gate is a feature) and
        // BEFORE any build.mcpp (which is what consumes the tools). That
        // ordering is the whole point: build.mcpp runs inside prepare, so a
        // tool produced by the main ninja graph would arrive far too late —
        // and under --target it would be the wrong architecture besides.
        //
        // Each tool is built by re-entering prepare_build with the DEPENDENCY
        // as the root and no --target, i.e. for the build machine. That is
        // Cargo's [build-dependencies] / Bazel's exec configuration shape.
        // It is affordable because an executable has zero ABI contact with the
        // main build: the sub-build may use the tool package's own toolchain,
        // its own profile, and its own resolution — none of it has to agree
        // with the consumer.
            // Aggregate off the authoritative edge graph, exactly like feature
            // activation — a transitive consumer's request must not be
            // silently dropped (#242/#243).
            // A FEATURE'S TOOLS ARE REQUESTED ON EVERY EDGE INTO ITS PACKAGE
            // (#709). `[features.<f>] tools` states that enabling `f` needs
            // those programs, so a consumer enabling it receives them exactly
            // as if its edge had written `tools = [...]`. Features are unified
            // per package, so the set is the package's active features, the
            // same set `[feature-xlings]` is answered from. Added before the
            // aggregation below, so building, visibility (`dep_bin`) and the
            // store key are the edge-requested tool's in every respect.
            for (auto& edge : state.dependencyEdges) {
                const auto d = edge.dependencyPackageIndex;
                // The features of the instance this edge reaches (mcpp#797).
                const bool buildInstance = edge.mutexGroupInstance
                    ? *edge.mutexGroupInstance == MutexGroupInstance::Build
                    : edge.buildTable;
                const auto& byInstance = buildInstance ? state.buildProgramFeaturesByPackage
                                                       : state.activeFeaturesByPackage;
                if (d >= state.packages.size() || d >= byInstance.size()) continue;
                auto const& ft = state.packages[d].manifest.featureTools;
                if (ft.empty()) continue;
                for (auto const& f : byInstance[d])
                    if (auto it = ft.find(f); it != ft.end())
                        for (auto const& t : it->second)
                            if (std::ranges::find(edge.requestedTools, t)
                                == edge.requestedTools.end())
                                edge.requestedTools.push_back(t);
            }
            std::map<std::size_t, std::set<std::string>> toolRequests;
            for (auto const& edge : state.dependencyEdges)
                for (auto const& t : edge.requestedTools)
                    toolRequests[edge.dependencyPackageIndex].insert(t);

            // #359: one fixpoint decides who SEES what. `toolRequests` above
            // still decides what gets BUILT — the two questions are separate,
            // and conflating them is what made a re-exported tool impossible:
            // the tool was built, but its path was recorded against the library
            // that asked for it rather than the project that needs it.
            std::vector<DependencyEdge> provisionEdges;
            provisionEdges.reserve(state.dependencyEdges.size());
            for (auto const& e : state.dependencyEdges)
                if (e.matches_mutex_instance(MutexGroupInstance::Build))
                    provisionEdges.push_back(e);
            state.provisionGraph = prov::propagate(provisionEdges, state.packages.size());

            // Each consumer's build program's graph: the libraries it uses and
            // everything they reach (mcpp#797).
            for (std::size_t c = 0; c < state.provisionGraph.visible.size(); ++c) {
                std::vector<std::size_t> work;
                for (auto const& pr : state.provisionGraph.visible[c])
                    if (pr.kind == prov::Kind::HostModule && pr.provider < state.packages.size())
                        work.push_back(pr.provider);
                if (work.empty()) continue;
                std::set<std::size_t> seen(work.begin(), work.end());
                while (!work.empty()) {
                    const auto p = work.back();
                    work.pop_back();
                    for (auto const& e : state.dependencyEdges)
                        if (e.consumerPackageIndex == p
                            && e.matches_mutex_instance(MutexGroupInstance::Build)
                            && e.dependencyPackageIndex < state.packages.size()
                            && seen.insert(e.dependencyPackageIndex).second)
                            work.push_back(e.dependencyPackageIndex);
                }
                state.buildProgramLibrariesByConsumer[c].assign(seen.begin(), seen.end());
                grant_library_feature_tools(state, c);
            }

            if (state.overrides.tool_depth >= mcpp::build::tool_store::kMaxDepth
                && !toolRequests.empty()) {
                return std::unexpected(std::format(
                    "tool provisioning nested more than {} levels deep — this is "
                    "almost certainly a cycle.\n  chain: {}",
                    mcpp::build::tool_store::kMaxDepth, state.overrides.tool_chain));
            }

    return toolRequests;
}

// A phase-local struct passed by reference to the steps of ONE requested
// host tool, the same way WorklistItemCtx (graph.cpp) is passed to the steps
// of one worklist item and TargetSideGather (target_side.cpp) to the steps
// of one target. Each field is a local the original single-function loop
// body declared once and read again in a later part of the same tool's
// provisioning.
struct HostToolCtx {
    std::size_t depIdx = 0;
    bool groupBound = false;   // a group member's tool (`tool_of_group_member`)
    std::string toolName;
    std::string depName;
    std::string depShort;
    const mcpp::manifest::Target* tgt = nullptr;
    prov::Provision want{};
    std::string toolSource;
    std::vector<std::string> closure;
    std::string toolTcSpec;
    mcpp::build::tool_store::Key key;
    std::filesystem::path cacheRoot;
    std::filesystem::path entry;
    std::filesystem::path binOut;
    BuildOverrides sub;
    std::filesystem::path goal;
    std::filesystem::path subOutputDir;
    // The shared objects of the graph the tool loads (relative to the
    // sub-build's output directory), published beside it (mcpp#535).
    std::vector<std::filesystem::path> sharedObjects;
};

// The body of the `record` closure the single-function version of this step
// captured per requested tool. It is called from four sites below (an
// override, a store cache hit, a deferred plan-only tool, and a freshly
// built one), so it is a named helper taking the context rather than a
// per-tool closure.
static void step6_record_tool_provision(PrepareState& state, HostToolCtx& ctx,
                                         const std::filesystem::path& p) {
    for (std::size_t c = 0; c < state.provisionGraph.visible.size(); ++c) {
        if (!state.provisionGraph.visible[c].contains(ctx.want)) continue;
        // The root's own, and a member this build selects, which declares as
        // the root does: in a workspace the selected package is not package 0.
        if (c == 0 || (c < state.packages.size() && state.packages[c].selectedMember))
            state.rootTools[ctx.toolName] = p;
        auto& v = state.toolEnvByConsumer[c];
        std::vector<std::string> vars;
        for (auto const& n : state.publishedNamesFor(ctx.depIdx, state.bareBindingsFor(c))) {
            auto var = mcpp::build::tool_store::env_var_name(n, ctx.toolName);
            if (std::ranges::find(vars, var) != vars.end()) continue;
            vars.push_back(var);
            // The owner is the providing package: two packages building one
            // tool name under one variable are two owners (§3.7).
            v.push_back({std::move(var), p.string(),
                         std::format("dep_bin(\"{}\", \"{}\")", n, ctx.toolName),
                         state.packages[ctx.depIdx].root.string(),
                         mcpp::build::tool_store::ambiguous_env_var_name(n, ctx.toolName)});
        }
    }
}

static std::expected<void, std::string>
step6_resolve_tool_target(PrepareState& state, HostToolCtx& ctx) {
    auto& depPkg = state.packages[ctx.depIdx];
    // The target must exist and be a binary. Naming the
    // alternatives matters: the consumer wrote a string, and a
    // typo is the likeliest cause.
    //
    // #622 A3: deliberately still `Binary`, not `is_program()`.
    // A host tool is exec'd directly ON THE BUILD MACHINE
    // during THIS build, so it is "literally an executable
    // link" — the question this site was already asking — and
    // an `app` whose row form happened to be a library (never
    // the host row in practice, but the check would be a
    // silent trap if the host itself were ever Android) could
    // not stand in for it. A build-time tool is declared
    // `kind = "bin"`; that is what the word means here.
    std::string binList;
    for (auto const& t : depPkg.manifest.targets) {
        if (t.kind != mcpp::manifest::Target::Binary) continue;
        if (!binList.empty()) binList += ", ";
        binList += t.name;
        if (t.name == ctx.toolName) ctx.tgt = &t;
    }
    if (!ctx.tgt) {
        // A package may declare a bin target on some platforms
        // only. When the request came from a LIBRARY rather
        // than from the user, the user cannot edit it away, so
        // point at the knob that library needs (#359 D3a).
        return std::unexpected(std::format(
            "dependency '{}' has no `kind = \"bin\"` target named "
            "'{}' (requested via tools = [...]).\n"
            "  available bin targets: [{}]\n"
            "  If the requesting package is a library, it can "
            "scope the request per platform with\n"
            "  [target.'cfg(...)'.feature-deps.<feature>].",
            ctx.depName, ctx.toolName,
            binList.empty() ? std::string("none") : binList));
    }
    return {};
}

// Returns true when the tool is already resolved (an escape-hatch override
// found and recorded), in which case the caller's per-tool work is done.
static std::expected<bool, std::string>
step6_check_tool_override(PrepareState& state, HostToolCtx& ctx) {
    // Escape hatch first: it is the cheapest resolution and the
    // one a user reaches for precisely when building is not an
    // option. Deliberately not part of the store key — see
    // tool_store.cppm.
    if (auto ovr = mcpp::build::tool_store::find_override(
            *state.m, ctx.depName, ctx.depShort, ctx.toolName)) {
        if (!std::filesystem::exists(*ovr)) {
            return std::unexpected(std::format(
                "tool override for '{}:{}' points at '{}', which "
                "does not exist", ctx.depName, ctx.toolName, ovr->string()));
        }
        mcpp::ui::info("Tool", std::format(
            "{}:{} → {} (override)", ctx.depName, ctx.toolName, ovr->string()));
        step6_record_tool_provision(state, ctx, *ovr);
        return true;
    }
    return false;
}

static std::expected<void, std::string>
step6_check_tool_self_request(PrepareState& state, HostToolCtx& ctx) {
    auto& depPkg = state.packages[ctx.depIdx];
    // A TOOL WHOSE OWN BUILD REQUESTS IT AGAIN IS REFUSED AT
    // THE FIRST REPETITION (#649 E6). The depth bound below
    // caught it only after four nested sub-builds, with the
    // same prefix repeated four times and no word about which
    // edge asked. The edge is the one whose request reached
    // this package in THIS graph.
    ctx.toolSource = std::format(
        "{}|{}", depPkg.root.lexically_normal().generic_string(), ctx.toolName);
    if (std::ranges::find(state.overrides.tool_chain_sources, ctx.toolSource)
        != state.overrides.tool_chain_sources.end()) {
        std::string askedBy;
        for (auto const& edge : state.dependencyEdges) {
            if (edge.dependencyPackageIndex != ctx.depIdx) continue;
            if (std::ranges::find(edge.requestedTools, ctx.toolName)
                == edge.requestedTools.end()) continue;
            if (edge.consumerPackageIndex < state.packages.size()) {
                askedBy = mcpp::build::qualified_package_name(
                    state.packages[edge.consumerPackageIndex].manifest);
                break;
            }
        }
        return std::unexpected(std::format(
            "the host tool '{}:{}' is requested by its own build: "
            "{} -> {}:{}.\n"
            "       The request comes from '{}', which the tool's "
            "sub-build resolves with the feature or dependency that "
            "asks for the tool.\n"
            "       fix: the tool's own graph must not activate "
            "that request (a feature it does not enable, or a "
            "`[target.<sel>.feature-deps]` row it does not match).",
            ctx.depName, ctx.toolName,
            state.overrides.tool_chain.empty() ? "root" : state.overrides.tool_chain,
            ctx.depName, ctx.toolName,
            askedBy.empty() ? std::string("a package of its graph") : askedBy));
    }
    return {};
}

// The dependency closure a host tool's own build resolves (mcpp#874): its
// package's `[dependencies]`, transitively, read from the manifests. A path
// package is its version and the digest of its tree's content (mcpp#974), and
// is walked into; a git or index package is what the manifest asks for.
// Dev-dependencies are never in it: the tool's build builds no tests.
static std::vector<std::string> tool_upstream_keys(PrepareState& state, const std::filesystem::path& root,
                                                   const mcpp::manifest::Manifest& manifest) {
    namespace fs = std::filesystem;
    std::vector<std::string> keys;
    std::set<fs::path> seen{mcpp::libs::path_identity::resolved(root)};
    std::vector<std::pair<fs::path, mcpp::manifest::Manifest>> work{{root, manifest}};
    while (!work.empty()) {
        auto [dir, m] = std::move(work.back());
        work.pop_back();
        for (auto const& [name, spec] : m.dependencies) {
            if (!spec.git.empty()) {
                keys.push_back(std::format("{}@git.{}#{}", name, spec.git, spec.gitRev));
                continue;
            }
            if (spec.path.empty()) {
                keys.push_back(std::format("{}@{}", name, spec.version));
                continue;
            }
            const auto at = mcpp::libs::path_identity::given(dir / spec.path);
            auto dm = mcpp::manifest::load(at / "mcpp.toml", {.insideWorkspace = true});
            keys.push_back(std::format("{}@{}+path.{}", name, dm ? dm->package.version : std::string{},
                                       tree_content_digest(state, at).substr(0, 16)));
            if (dm && seen.insert(mcpp::libs::path_identity::resolved(at)).second) work.emplace_back(at, std::move(*dm));
        }
    }
    std::ranges::sort(keys);
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    return keys;
}

// Returns true when the tool is already resolved (a valid store entry, or a
// plan-only deferral), in which case the caller's per-tool work is done.
static std::expected<bool, std::string>
step6_resolve_tool_key(PrepareState& state, HostToolCtx& ctx) {
    auto& depPkg = state.packages[ctx.depIdx];
    // Build it. The feature set is the tool package's own
    // defaults PLUS the target's required_features — in a tool
    // sub-build the target is what was ASKED FOR, so its
    // requirements are inputs rather than a gate. (Same field,
    // opposite resolution direction; docs/05 says so.)
    std::vector<std::string> feats = ctx.tgt->requiredFeatures;
    auto resolved = resolve_manifest_mutex_groups(depPkg.manifest, feats);
    if (!resolved) return std::unexpected(resolved.error());
    ctx.closure = std::move(*resolved);

    // WHICH COMPILER BUILDS THE TOOL IS DECIDED HERE, ONCE
    // (#710). The key used to record this build's host
    // toolchain while the sub-build chose its own -- the tool
    // package's `[toolchain]`, else the global default -- so an
    // entry could name gcc 15.1 over a binary gcc 16.1 had
    // produced, and a member tool built for a consumer used a
    // different compiler than `mcpp build -p <tool>`. The
    // choice is `--toolchain` when given, else the tool
    // package's own (its workspace's, for a member), else the
    // compiler this build compiles its build programs with. It
    // is handed to the sub-build as an override and recorded in
    // the key, so the two cannot disagree.
    if (auto e = mcpp::invocation::get("MCPP_TOOLCHAIN"))
        ctx.toolTcSpec = *e;
    else if (auto own = host_tool_declared_toolchain(
                 depPkg.manifest, depPkg.root, kCurrentPlatform))
        ctx.toolTcSpec = *own;
    std::string compilerIdentity;
    if (ctx.toolTcSpec.empty()) {
        auto hostTc = state.host_tc_for_build_program();
        if (!hostTc) return std::unexpected(hostTc.error());
        ctx.toolTcSpec = state.host_spec_for_build_program();
        compilerIdentity = std::format("{}|{}|{}",
            hostTc->second.label(), hostTc->second.version,
            hostTc->first.string());
    } else {
        compilerIdentity = "spec|" + ctx.toolTcSpec;
    }

    ctx.key.indexName = ctx.depIdx >= 1 && ctx.depIdx - 1 < state.dep_cache_identities.size()
                  ? state.dep_cache_identities[ctx.depIdx - 1].indexName
                  : std::string(mcpp::pm::kDefaultNamespace);
    ctx.key.packageName      = ctx.depName;
    // THE VERSION IDENTIFIES THE SOURCES ONLY FOR AN INDEX
    // PACKAGE. A `git` package is keyed by its commit and a
    // `path` package by the digest of its tree's content,
    // because both change under an unchanged version and the
    // store then serves a binary built from sources that no
    // longer exist (#630, item 6; measured 2026-09-08 with
    // examples/12). The same rule applies to every upstream
    // below, and is the dependency cache's (mcpp#974).
    auto source_keyed_version = [&](std::size_t pkgIdx) {
        return state.packages[pkgIdx].manifest.package.version + source_identity_suffix(state, pkgIdx);
    };
    ctx.key.version          = source_keyed_version(ctx.depIdx);
    ctx.key.targetName       = ctx.toolName;
    ctx.key.hostTriple       = mcpp::toolchain::triple::host_triple().str();
    ctx.key.compilerIdentity = compilerIdentity;
    ctx.key.profile          = "release";
    ctx.key.features         = ctx.closure;
    std::ranges::sort(ctx.key.features);
    // The tool package's TRANSITIVE dependency closure, not just
    // its direct edges. Direct-only would be enough for index
    // packages (a frozen version cannot change its own deps),
    // but a path dependency can: bump something two levels down
    // and the tool's direct list is unchanged, so a stale binary
    // stays in the store — a silently wrong artifact.
    //
    // Read from the manifests, as the tool's own build resolves them, and
    // not from this graph (mcpp#874). How much of the tool package's closure
    // this graph walked depends on the command and the member it serves: a
    // package only a build dependency's `tools` reach is not walked at all
    // (the closure was empty under `mcpp test --workspace` and complete under
    // `mcpp build`), and a root's dev-dependencies are walked while its tests
    // are built. Either way the key changed between commands, the tool's path
    // with it, and every action that ran the tool ran again.
    ctx.key.upstreamKeys = tool_upstream_keys(state, state.packages[ctx.depIdx].root,
                                              state.packages[ctx.depIdx].manifest);
    ctx.groupBound = tool_of_group_member(state, ctx.depShort);
    if (ctx.groupBound)
        for (auto const& [name, version] : state.platformGroup)
            ctx.key.upstreamKeys.push_back(std::format("{}@={} (the version group of {})", name, version,
                                                       state.platformGroupFrom));
    std::ranges::sort(ctx.key.upstreamKeys);

    ctx.cacheRoot = mcpp::home::cache_root();
    ctx.entry     = mcpp::build::tool_store::entry_dir(ctx.cacheRoot, ctx.key);
    const auto exeSuffix = std::string(mcpplibs::os::conventions().exe_suffix);
    ctx.binOut    = mcpp::build::tool_store::bin_path(
        ctx.entry, ctx.toolName, exeSuffix);

    if (mcpp::build::tool_store::entry_valid(ctx.entry, ctx.key, ctx.toolName,
                                             exeSuffix)) {
        mcpp::build::tool_store::touch(ctx.entry);
        mcpp::build::tool_store::add_user(ctx.entry, ctx.key, tool_source_tree(state, ctx.depIdx));
        state.usedCacheRecords.insert((ctx.entry / "entry.json").string());
        step6_record_tool_provision(state, ctx, ctx.binOut);
        return true;
    }

    // PLANNING BUILDS NO TOOL (SPEC-005 R2.5, v1.4; #707).
    // `emit build-database` describes a build; it does not
    // perform one (R2.2), and a tool sub-build is a whole
    // compile of another package, with its own prepare
    // actions -- measured on a fresh store, a single `emit`
    // compiled the tool and ran the tool package's `prepare`
    // action. A tool already in the store is used as above. One
    // that is not is deferred: the build program receives the
    // path the tool will be published at (`binOut`, fixed
    // before anything is built), which is the answer it gets
    // after a successful build, and a note names the tool. A
    // build program that must RUN the tool while configuring
    // meets the same missing file it meets when the tool fails
    // to build (SPEC-007 R5.3), so no new contract follows.
    if (state.overrides.describes()) {
        state.planNotes.push_back({"MCPP_BUILD_DATABASE_HOST_TOOL_DEFERRED",
            std::format("host tool '{}' of package '{}' is not in "
                        "the tool store and is not built while "
                        "planning; the plan names the path it will "
                        "be published at: {}",
                        ctx.toolName, ctx.depName, ctx.binOut.string()),
            mcpp::wire::Severity::Note});
        step6_record_tool_provision(state, ctx, ctx.binOut);
        return true;
    }

    return false;
}

static std::expected<void, std::string>
step6_build_tool(PrepareState& state, HostToolCtx& ctx) {
    auto& depPkg = state.packages[ctx.depIdx];
    mcpp::ui::status("Building", std::format(
        "host tool {}:{} from {} v{} (once per package source and "
        "host toolchain)", ctx.depName, ctx.toolName, ctx.depName,
        depPkg.manifest.package.version));

    auto& sub = ctx.sub;
    sub.project_root = depPkg.root;
    // Never the package root: it is shared across projects and
    // may be read-only. This is the reason work_dir exists.
    //
    // Scratch is keyed on the CONSUMING project, not shared:
    // the store is GLOBAL, so two projects can want the same
    // tool at once. A single `<entry>/build` would have them
    // writing one ninja tree concurrently, and whichever
    // finished first would `remove_all` it out from under the
    // other. The published binary is what gets shared; the
    // scratch is not.
    //
    // Hashed rather than random so a re-run reuses its own
    // scratch (ninja stays incremental if the publish step
    // never got to delete it).
    //
    // Beside the entries rather than inside one: every
    // directory name of the entry is repeated in each object
    // path the sub-build writes, and on Windows those paths
    // crossed the 260-character limit (mcpp#641, item 3).
    sub.work_dir     = mcpp::build::tool_store::scratch_dir(
        ctx.cacheRoot, ctx.entry, state.workRoot);
    sub.target_triple = "";            // HOST — the whole point
    sub.host_target   = true;
    sub.toolchain     = ctx.toolTcSpec;
    sub.profile       = "release";
    sub.cache_mode    = state.overrides.cache_mode;
    sub.tool_depth    = state.overrides.tool_depth + 1;
    sub.tool_chain_sources = state.overrides.tool_chain_sources;
    sub.tool_chain_sources.push_back(ctx.toolSource);
    sub.own_roots     = state.overrides.own_roots;
    sub.own_roots.push_back(state.workRoot);
    // The PRISTINE manifest the resolver produced for this
    // package — `packages[depIdx].manifest` is a copy that
    // feature activation has already mutated, and re-activating
    // on top of it would fold the same feature sources in
    // twice. A `compat` (Form B) package has no mcpp.toml on
    // disk at all, so without this the sub-build could not read
    // a manifest for it in the first place.
    //
    // UNMERGED, because the sub-build targets the HOST: the
    // resolver merged this manifest's conditional sections for
    // the consumer's target, and the sub-build merges them for
    // its own (#690, F12).
    if (ctx.depIdx >= 1 && ctx.depIdx - 1 < state.dep_manifests.size()
        && state.dep_manifests[ctx.depIdx - 1]) {
        auto const& dep = *state.dep_manifests[ctx.depIdx - 1];
        sub.preloaded_manifest = dep.beforeConditionalMerge
            ? dep.beforeConditionalMerge
            : std::make_shared<const mcpp::manifest::Manifest>(dep);
    }
    if (ctx.groupBound) inherit_version_group(state, sub);
    sub.inherited_runtime_selection = std::make_shared<
        const mcpp::provider::runtime::RuntimeSelection>(
            state.runtimeSelection);
    sub.inherited_runtime_binding = std::make_shared<
        const mcpp::runtime::RuntimeBinding>(
            state.runtimeBindingSnapshot);
    sub.inherited_lock = state.lockReadPath.empty() ? state.overrides.inherited_lock : state.lockReadPath;
    sub.tool_chain    = state.overrides.tool_chain.empty()
        ? std::format("root → {}:{}", ctx.depName, ctx.toolName)
        : std::format("{} → {}:{}", state.overrides.tool_chain, ctx.depName,
                      ctx.toolName);
    for (auto const& f : ctx.closure) {
        if (!sub.features.empty()) sub.features += ",";
        sub.features += f;
    }

    // #359 (D3b): a sub-build failure must be attributable and
    // REPRODUCIBLE. The Windows tool sub-build has been failing
    // on three abseil TUs since #355 and is still unlocated,
    // because what reached the log was a one-line summary with
    // no scratch path, no chain, and — on the ninja branch below
    // — a filtered view of the inner output. Naming the scratch
    // directory is what lets a maintainer re-run the exact inner
    // build; MCPP_TOOL_BUILD_VERBOSE turns off the filtering.
    auto subContext = [&] {
        return std::format(
            "\n  chain: {}\n  sub-build scratch: {}\n"
            "  re-run it directly:  mcpp build -p {} --release\n"
            "  (set MCPP_TOOL_BUILD_VERBOSE=1 for the inner "
            "build's unfiltered output)",
            sub.tool_chain, sub.work_dir.string(),
            depPkg.root.string());
    };
    auto subCtx = prepare_build(/*print_fingerprint=*/false,
                                /*includeDevDeps=*/false,
                                /*extraTargets=*/{}, sub);
    if (!subCtx) {
        return std::unexpected(std::format(
            "building host tool '{}:{}' failed: {}{}",
            ctx.depName, ctx.toolName, subCtx.error(), subContext()));
    }

    // Build ONLY the requested target (#274 gave the backend
    // explicit goals) — a tool request must not drag the whole
    // package's other artifacts along.
    std::filesystem::path goal;
    for (auto const& lu : subCtx->plan.linkUnits) {
        if (lu.targetName == ctx.toolName) { goal = lu.output; break; }
    }
    if (goal.empty()) {
        return std::unexpected(std::format(
            "host tool '{}:{}' produced no link unit — its "
            "required_features may not be satisfiable on this "
            "platform", ctx.depName, ctx.toolName));
    }

    auto be = mcpp::build::make_ninja_backend();
    mcpp::build::BuildOptions bopt;
    bopt.ninjaTargets = { goal.generic_string() };
    // A build inside planning: its output is this function's error message,
    // not lines of the command's report (pack drive and selection design
    // 2026-10-01, A2).
    bopt.report = mcpp::build::BuildOptions::Report::Caller;
    // Unfiltered inner output on demand: the filter drops
    // ninja's own progress and command echoes, which is right
    // for a normal build and wrong when the question is "what
    // did the inner build actually do".
    // A build program's inner build is filtered whatever the command's
    // verbosity: its lines are the program's, not the user's build.
    bopt.verbose = mcpp::invocation::get("MCPP_TOOL_BUILD_VERBOSE").value_or("0") != "0";
    auto br = be->build(subCtx->plan, bopt);
    if (!br) {
        auto diag = br.error().diagnosticOutput;
        if (diag.empty())
            diag = "(the inner build produced no diagnostic "
                   "output; re-run with MCPP_TOOL_BUILD_VERBOSE=1)";
        return std::unexpected(std::format(
            "building host tool '{}:{}' failed: {}{}\n{}",
            ctx.depName, ctx.toolName, br.error().message,
            subContext(), diag));
    }
    if (br->exitCode != 0) {
        return std::unexpected(std::format(
            "building host tool '{}:{}' failed (exit {}){}",
            ctx.depName, ctx.toolName, br->exitCode, subContext()));
    }

    // `goal` and the sub-build's output directory outlive this step: the
    // publish step below re-derives `produced` from them, the same way this
    // function derived it the first time in the single-function version.
    ctx.goal = goal;
    ctx.subOutputDir = subCtx->plan.outputDir;
    ctx.sharedObjects = tool_shared_objects(subCtx->plan, goal);
    return {};
}

static std::expected<void, std::string>
step6_publish_tool(PrepareState& state, HostToolCtx& ctx) {
    // Publish into the store through mcpp.build.stage: a temporary of this
    // writer's own beside the entry, then a rename, so a concurrent consumer
    // never observes a half-written entry. Two processes that built the same
    // key publish the same bytes; a destination already equal to them is
    // published. With one temporary name for every writer, one writer removed
    // the other's temporary before its rename ("publishing host tool
    // 'openkal-tools:okld' failed: No such file or directory", the target
    // matrix's cells side by side, run 43636471152).
    std::error_code cpEc;
    auto produced = ctx.subOutputDir / ctx.goal;
    if (!std::filesystem::exists(produced, cpEc)) {
        return std::unexpected(std::format(
            "host tool '{}:{}' built but '{}' is missing",
            ctx.depName, ctx.toolName, produced.string()));
    }
    std::filesystem::create_directories(ctx.binOut.parent_path(), cpEc);
    if (auto staged = mcpp::build::stage::stage_file(produced, ctx.binOut); !staged) {
        return std::unexpected(std::format(
            "publishing host tool '{}:{}' failed: {}",
            ctx.depName, ctx.toolName, staged.error().message));
    }
    cpEc = mcpp::libs::copy::mark_executable(ctx.binOut);
    std::vector<std::string> published, programs{std::format("bin/{}", ctx.binOut.filename().string())};
    for (auto const& so : ctx.sharedObjects) {
        const auto into = ctx.binOut.parent_path() / so.filename();
        if (auto staged = mcpp::build::stage::stage_file(ctx.subOutputDir / so, into); !staged)
            return std::unexpected(std::format(
                "publishing host tool '{}:{}' failed: its shared library '{}': {}",
                ctx.depName, ctx.toolName, so.filename().string(), staged.error().message));
        published.push_back(so.filename().string());
        programs.push_back("bin/" + published.back());
    }
    mcpp::build::tool_store::record_shared_objects(ctx.entry, published);
    // A path package's tree, so that its superseded entries are collected.
    mcpp::build::tool_store::write_entry(ctx.entry, ctx.key, programs, tool_source_tree(state, ctx.depIdx));
    state.usedCacheRecords.insert((ctx.entry / "entry.json").string());
    // The sub-build tree is large (protoc is several hundred
    // objects) and the key covers every input, so a hit never
    // needs it again. Removes only THIS consumer's scratch.
    std::filesystem::remove_all(ctx.sub.work_dir, cpEc);
    step6_record_tool_provision(state, ctx, ctx.binOut);
    return {};
}

// Drives one requested tool through resolution, override/cycle checks,
// store lookup, sub-build and publish -- the sequence the single-function
// version ran as one pass down its loop body, with each `continue` above
// becoming an early `return {}` here (there is no next iteration inside a
// per-tool function; the outer loop in step6_provision_host_tools moves on
// on its own).
static std::expected<void, std::string>
step6_provision_one_tool(PrepareState& state, HostToolCtx& ctx) {
    if (auto r = step6_resolve_tool_target(state, ctx); !r)
        return std::unexpected(r.error());

    // #359: every consumer that can SEE this tool gets it, not
    // just the one whose edge asked for it. The bare spelling
    // is emitted only where the namespace ladder binds the tail
    // to this package — otherwise two libraries re-exporting a
    // same-tailed tool would decide the winner by append order.
    // The spellings are `publishedNamesFor`'s, so a tool is
    // addressed by exactly the names its directory is.
    ctx.want = prov::Provision{ prov::Kind::Tool, ctx.depIdx, ctx.toolName };

    auto overridden = step6_check_tool_override(state, ctx);
    if (!overridden) return std::unexpected(overridden.error());
    if (*overridden) return {};

    if (auto r = step6_check_tool_self_request(state, ctx); !r)
        return std::unexpected(r.error());

    auto resolved = step6_resolve_tool_key(state, ctx);
    if (!resolved) return std::unexpected(resolved.error());
    if (*resolved) return {};

    if (auto r = step6_build_tool(state, ctx); !r)
        return std::unexpected(r.error());

    return step6_publish_tool(state, ctx);
}

static std::expected<void, std::string>
step6_provision_host_tools(PrepareState& state,
                           const std::map<std::size_t, std::set<std::string>>& toolRequests) {
            for (auto const& [depIdx, wanted] : toolRequests) {
                auto& depPkg = state.packages[depIdx];
                const auto& depName = depPkg.manifest.package.name;
                std::string depShort = depName;
                if (auto dot = depName.rfind('.');
                    dot != std::string::npos && dot + 1 < depName.size())
                    depShort = depName.substr(dot + 1);

                for (auto const& toolName : wanted) {
                    HostToolCtx ctx;
                    ctx.depIdx = depIdx;
                    ctx.toolName = toolName;
                    ctx.depName = depName;
                    ctx.depShort = depShort;
                    if (auto r = step6_provision_one_tool(state, ctx); !r)
                        return std::unexpected(r.error());
                }
            }

    return {};
}

static std::expected<void, std::string> step6_dependency_build_programs(PrepareState& state) {
        // ── G2: dependency build.mcpp (Cargo build.rs model) ────────────────
        // Runs AFTER feature activation (the env contract exposes the dep's
        // active features) and BEFORE the modgraph scan (generated sources
        // must be visible to the glob walk). Scope is Cargo's: flag directives
        // land in the dep's own buildConfig (its TUs only); link directives
        // ride the dep's ldflags to the final link. Artifacts and generated
        // files live in the CONSUMING project's tree — a registry package
        // root is shared across projects and may be read-only; it is never
        // written to.
        // EVERY PROGRAM THIS PLAN RUNS IS COMPILED IN ONE BUILD of the build
        // programs' graph, the dependencies', the members' and the root's
        // (mcpp#797). They run one at a time, in their order, below and in
        // phase 9; their compiles have no order and share their libraries.
        // A failure here is not reported here: each program asks for its
        // binary at its turn, alone, so the failure that reaches the user is
        // the first in the order the programs run.
        {
            std::vector<std::size_t> programs;
            for (std::size_t i = 0; i < state.packages.size(); ++i) {
                if (i == 0 && state.m->package.virtualRoot) continue;
                if (i > 0 && !state.compilesHere(i)) continue;
                programs.push_back(i);
            }
            if (auto r = ensure_build_programs(state, programs); !r)
                mcpp::log::verbose("host-graph", std::format(
                    "the build programs' graph failed; each program is compiled at its turn: {}",
                    r.error()));
        }
        for (std::size_t i = 1; i < state.packages.size(); ++i) {
            auto& pkg = state.packages[i];
            // A package of programs runs its build program in its own tool
            // sub-build, where its sources are compiled (#649 E6).
            if (!state.compilesHere(i)) continue;
            // A workspace member's program runs where a root's does
            // (target_side.cpp, step9_member_build_programs).
            if (state.isWorkspaceMemberPackage(i)) continue;
            std::error_code bpEc;
            if (!std::filesystem::exists(pkg.root / "build.mcpp", bpEc)
                && pkg.manifest.buildConfig.ruleModules.empty()) continue;
            auto host = state.host_tc_for_build_program();
            if (!host) return std::unexpected(host.error());
            // Same resolved active feature set step6_activate_features computed
            // for this dependency (including mutex-group defaults and root
            // arbitration), so build.mcpp sees the exact features this package
            // is compiled with.
            mcpp::build::BuildProgramEnv bpEnv;
            bpEnv.targetTriple = state.resolvedTargetCanonical;
            bpEnv.targetProvider = state.targetChoice.provider;
            {
                auto kernelAbi = kernel_abi_for(state, i);
                bpEnv.kernelAbi = std::move(kernelAbi.implementation);
                bpEnv.kernelAbiProvider = std::move(kernelAbi.provider);
                bpEnv.kernelAbiInterfaces = std::move(kernelAbi.interfaces);
            }
            // Everything the engine already knows and a build program would
            // otherwise hardcode: the payload ROOT (not the driver), the
            // target's C library, which compiler and which C++ standard
            // library resolved, and the three answers that keep a board
            // package from naming a toolchain. One call, so a new answer
            // reaches every build program at once — see fill_target_build_env.
            fill_target_build_env(bpEnv, *state.m, state.tc ? &*state.tc : nullptr, state.cfg_opt ? &*state.cfg_opt : nullptr);
            apply_graph_cxx_abi(bpEnv, state.packages);
            set_build_program_path(bpEnv, state);
            bpEnv.profile      = state.effectiveProfile;
            bpEnv.accel        = state.resolvedAccel();
            // The DECLARING package's setting, not the root project's: a rule
            // generating a declaration for this package must match how this
            // package is compiled.
            fill_package_build_env(bpEnv, pkg.manifest);
            state.fillPackEnv(bpEnv, i);
            bpEnv.requested       = pkg.selectedMember;
            // A registry or git dependency: its tree is the package store's,
            // and its program may not watch files outside it (#766).
            // The record of this slot, whichever resolution holds it (§21 A1).
            for (auto const& [k, rec] : state.resolved)
                if (rec.depIndex + 1 == i) {
                    bpEnv.sealedPackage = rec.source != "path";
                    break;
                }
            // THE PLATFORM'S PLUGIN (SPEC-013 §4.2): the platform package's
            // program runs in the `platform` phase, and states only the
            // platform's build, link and runner fields.
            const bool platformPhase = state.platform.active && state.platformData.plugin.set
                && mcpp::libs::path_identity::same(pkg.root, state.platform.root);
            if (platformPhase) bpEnv.phase = "platform";
            bpEnv.languageModules = pkg.manifest.language.modules;
            bpEnv.ruleModules  = pkg.manifest.buildConfig.ruleModules;
            if (auto dit = state.deviceSourcesByPackage.find(pkg.root.string()); dit != state.deviceSourcesByPackage.end())
                bpEnv.deviceSources = dit->second;
            bpEnv.features     = i < state.activeFeaturesByPackage.size()
                ? state.activeFeaturesByPackage[i]
                : std::vector<std::string>{};
            bpEnv.artifactsDir = build_program_dir(state, i);
            bpEnv.outDir       = state.programOutDir(state.workRoot, pkg.manifest, bpEnv.features);
            bpEnv.genBase      = bpEnv.outDir;
            // mcpp#241: this package's resolved dependencies as
            // MCPP_DEP_<NAME>_DIR, from the authoritative edge graph (no
            // name-guessing); covers feature-activated deps too
            // (mergeActiveFeatureDeps folded them in before the edges were
            // recorded). Shared owner — see fillDepDirs.
            state.fillDepDirs(bpEnv, i, nullptr);
            // …and the xlings packages this package itself declared. Its own
            // manifest, not the root's: a dependency's `[xlings] deps` is what
            // its build.mcpp asks about.
            state.fillXpkgDirs(bpEnv, state.packages[i].manifest, i);
            // #355: the host tools THIS package requested (resolved above).
            if (auto tit = state.toolEnvByConsumer.find(i); tit != state.toolEnvByConsumer.end())
                bpEnv.toolPaths = tit->second;
            // The program, as the build programs' graph compiled it (mcpp#797).
            auto program = build_program_binary(state, i);
            if (!program && !state.overrides.describes()) return std::unexpected(program.error());
            if (program) {
                bpEnv.programBinary   = program->path;
                bpEnv.programRunner   = program->runner;
                bpEnv.programIdentity = program->identity;
                bpEnv.programCompile  = program->compile;
            } else {
                bpEnv.programError = program.error();
            }
            // A PACKAGE WHOSE SOURCES ARE NAMED RUNS ITS PROGRAM IN THE HOME
            // (design 2026-11-20 §5.2): its OUT_DIR and run record are keyed by
            // its contract, so every project that builds it in one
            // configuration states the same include directories and shares
            // its cache entry. Held while the program runs: a second project
            // waits, then replays the directives the first recorded. A program
            // run in a packing pass is not: what it writes is a function of the
            // pack's request and the member's staged tree, which its contract
            // does not hold, and two
            // projects packing through one provider read each other's archive
            // (measured: e2e 868 found its provider's package in the home).
            std::optional<mcpp::build::HeldProgramOut> heldOut;
            std::string homeLabel;
            if (program && sources_named(state, i) && !state.overrides.describes() && bpEnv.packFormat.empty()
                && bpEnv.packStageDir.empty()) {
                homeLabel = std::format("{}@{}", pkg.manifest.package.name, pkg.manifest.package.version);
                for (auto& c : homeLabel)
                    if (c == '/' || c == '\\' || c == ':') c = '_';
                auto held = mcpp::build::hold_named_program_out(homeLabel, pkg.root, bpEnv);
                if (!held) return std::unexpected(held.error());
                heldOut = std::move(*held);
                state.programOutDirs[i] = bpEnv.outDir;
            }
            auto& bcDep = pkg.manifest.buildConfig;
            const auto cxxN = bcDep.cxxflags.size();
            const auto cN = bcDep.cflags.size();
            const auto mark = state.markDirectiveTail(pkg.manifest);
            const auto ldN = bcDep.ldflags.size();
            const auto actN = bcDep.actions.size();
            const auto runnerN = bcDep.runner.size();
            auto namedBefore = bcDep.namedRunners;   // by value: the delta below
            const bool exclusiveBefore = bcDep.runExclusive;
            if (auto r = run_answering_requests(state, pkg.manifest, bpEnv, i,
                    pkg.manifest.package.name, [&] {
                        return mcpp::build::run_build_program(
                            pkg.manifest, pkg.root, host->first, host->second,
                            pkg.manifest.cppStandard, bpEnv);
                    });
                !r) {
                // #699 item 2 (E3): under `emit build-database` (`PrepareIntent::Describe`),
                // a failing build program describes its package without that
                // program's directives, instead of costing the whole plan —
                // the manifest's own configuration, the toolchain and the
                // module graph are still worth describing. Nothing is applied
                // either way: `run_build_program` returns before
                // `Directives::apply` on every failure path. A later failure
                // that follows from the missing directives (a source the
                // program would have added, say) fails the member under the
                // ordinary rule (E1).
                if (state.overrides.describes()) {
                    state.planNotes.push_back({"MCPP_BUILD_DATABASE_PROGRAM_FAILED",
                        std::format("dependency '{}': {}",
                                    pkg.manifest.package.name, r.error()),
                        mcpp::wire::Severity::Error,
                        (pkg.root / "build.mcpp").string()});
                    // Same reason as the root's mirror of this in
                    // target_side.cpp: a later check whose premise is this
                    // program's directives (the device-source check) must be
                    // able to tell this package apart from one with no program
                    // at all.
                    state.programFailedPackages.insert(pkg.root.string());
                    continue;
                }
                return std::unexpected(std::format(
                    "dependency '{}': {}", pkg.manifest.package.name, r.error()));
            }
            if (heldOut)
                mcpp::build::note_program_rerun_names(homeLabel, bpEnv.artifactsDir, *heldOut);
            // Cargo scope wiring: compile-visible tail → privateBuild (the
            // shared fold above; the dep's TUs read privateBuild, not bc —
            // its consumers read publicUsage, which the fold never touches;
            // the bcDep entries themselves are inert here: the descriptor
            // include_dirs propagation snapshotted publicUsage at
            // makePackageRoot, long before this pass). Dep residue: link
            // flags — dep ldflags were propagated to the root during the
            // BFS walk, which ran before this pass — forward the new tail
            // (link-search paths are already absolute from parse_line).
            state.foldDirectiveTailIntoPrivateBuild(pkg, pkg.manifest, mark);
            state.adoptActionOutputs(pkg.manifest, pkg.root, actN);

            // Scope::RunGlobal — how the artifact is EXECUTED, forwarded to
            // the root like link flags but with the opposite merge rule.
            //
            // EXACTLY ONE provider. Link flags from two dependencies
            // concatenate and that is correct; two runners cannot — appending
            // produces an argv that is neither one's and fails at exec time
            // with nothing to say which package contributed which token. So
            // the second provider is a hard error that names BOTH, because
            // naming only the loser tells the reader half of what they need.
            // THE DEFAULT RUNNER AND EVERY NAMED ONE, BY ONE RULE.
            //
            // Link flags from two dependencies concatenate and that is correct;
            // two runners for the same name cannot — appending produces an argv
            // that is neither one's and fails at exec with nothing to say which
            // package contributed which token.
            //
            // MISSING THIS SITE IS HOW THE FEATURE FAILED FIRST. `apply()`
            // merges a package's directives into its OWN config; this is where a
            // dependency's RunGlobal entries reach the ROOT. Wiring only the
            // first left `mcpp run --runner flash` reporting "no such runner"
            // while `mcpp run` found the runner the same build program emitted
            // three lines away — measured.
            if (bcDep.runner.size() > runnerN) {
                std::vector<std::string> supplied(
                    bcDep.runner.begin() + static_cast<std::ptrdiff_t>(runnerN),
                    bcDep.runner.end());
                if (!state.m->buildConfig.runner.empty() && !state.runnerProvider.empty()) {
                    return std::unexpected(std::format(
                        "two dependencies both supply a runner for this target: "
                        "'{}' and '{}'.\n"
                        "       A runner is how the artifact is reached — there "
                        "can only be one.\n"
                        "       Drop one of them, or override both with an "
                        "explicit [target.<triple>].runner.",
                        state.runnerProvider, pkg.manifest.package.name));
                }
                state.m->buildConfig.runner = std::move(supplied);
                state.m->buildConfig.runnerFields = bcDep.runnerFields;
                state.runnerProvider = pkg.manifest.package.name;
            }
            for (auto const& [name, nr] : bcDep.namedRunners) {
                auto before = namedBefore.find(name);
                const bool grew = (before == namedBefore.end())
                               || nr.argv.size() > before->second.argv.size()
                               || (nr.longLived && !before->second.longLived);
                if (!grew) continue;
                auto& slot = state.m->buildConfig.namedRunners[name];
                auto& who  = state.namedRunnerProvider[name];
                if (!slot.argv.empty() && !who.empty()) {
                    return std::unexpected(std::format(
                        "two dependencies both supply a runner named '{}' for "
                        "this target: '{}' and '{}'.\n"
                        "       Drop one of them, or override both with an "
                        "explicit [target.<triple>.runners].{}.",
                        name, who, pkg.manifest.package.name, name));
                }
                slot = nr;
                who  = pkg.manifest.package.name;
            }
            // A CLAIM THAT ONLY EVER TIGHTENS.
            if (bcDep.runExclusive && !exclusiveBefore)
                state.m->buildConfig.runExclusive = true;
            state.m->buildConfig.ldflags.insert(state.m->buildConfig.ldflags.end(),
                bcDep.ldflags.begin() + ldN, bcDep.ldflags.end());
            // THE PLATFORM'S FIELDS A PROGRAM STATED (protocol 17), at the
            // build-program tier of the build's platform statement, named
            // after the package (SPEC-013 §4.1). A plugin's compile flags are
            // the platform's, for every unit of the target, not its own.
            {
                auto stated = std::exchange(bcDep.programPlatform, {});
                if (platformPhase) {
                    stated.build.cxxflags.assign(bcDep.cxxflags.begin() + static_cast<std::ptrdiff_t>(cxxN),
                                                 bcDep.cxxflags.end());
                    stated.build.cflags.assign(bcDep.cflags.begin() + static_cast<std::ptrdiff_t>(cN),
                                               bcDep.cflags.end());
                }
                merge_program_platform(state, std::move(stated), pkg.manifest.package.name);
            }
        }

        // apply() may have added interface defines to packages' publicUsage
        // flags (a dependency's active-feature `defines`). Re-run the usage
        // fixpoint so those flags flow into each consumer's privateBuild — the
        // first pass (above) ran before features were activated. Idempotent:
        // include-dir/flag propagation is unique-append.
        state.computeUsageRequirements();
    return {};
}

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

static std::expected<void, std::string> step6_capability_binding(PrepareState& state) {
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

std::expected<void, std::string> phase6_features_and_host_tools(PrepareState& state) {
    step6_check_version_floors_closure(state);
    step6_compat_library_edges(state);
    step6_instances(state);

    if (auto r = step6_activate_features(state); !r) return std::unexpected(r.error());
    if (auto r = step6_device_extensions_and_rules(state); !r) return std::unexpected(r.error());
    if (auto r = step6_xlings_workspace_from_graph(state); !r) return std::unexpected(r.error());

    // THE PACKAGES' PROGRAMS AND TOOLS, compiled and run here: a preparation
    // that compiles nothing (PrepareIntent::RunBuilt) has none to run.
    if (state.overrides.compiles()) {
        auto toolRequests = step6_tool_requests(state);
        if (!toolRequests) return std::unexpected(toolRequests.error());
        // The root build program's toolchain phase (mcpp#755): its host modules
        // are registered, and nothing that depends on the build toolchain has
        // been built. A statement ends this pass; prepare starts again with it.
        if (auto r = step6_toolchain_phase(state); !r) return std::unexpected(r.error());
        if (auto r = step6_provision_host_tools(state, *toolRequests); !r)
            return std::unexpected(r.error());
        if (auto r = step6_dependency_build_programs(state); !r) return std::unexpected(r.error());
    }
    if (auto r = step6_capability_binding(state); !r) return std::unexpected(r.error());


    return {};
}

} // namespace mcpp::build
