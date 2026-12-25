// plan.cpp -- P13: the BuildContext: the plan, prebuilt dependencies,
// assembly units and Windows resources. mcpp.lock and resolution.json are
// written by records.cpp, the global dependency cache by dependency_cache.cpp.

module mcpp.build.prepare;
import :state;
import mcpp.libs.path_identity;

import mcpp.build.prepare_inputs;

import std;
import mcpp.diag;
import mcpp.build.stage;
import mcpp.build.dirlock;
import mcpp.buildopt.registry;   // plan-locks: whether a plan holds a lock of its own
import mcpp.build.cxx_runtime;   // the C++ island (design 2026-10-26 §6.3)
import mcpp.toolchain.provider;   // capabilities_for: the payload's C++ runtime
import mcpp.runtime.elf;          // DT_NEEDED of a library the line names
import mcpp.build.refusal;
import mcpp.build.version_floor;
import mcpp.home;
import mcpplibs.os.platform;
import mcpp.invocation;
import mcpp.effects;
import mcpp.build.capacity;
import mcpp.log;
import mcpp.manifest;
import mcpp.source_kind;
import mcpp.toolchain.clang;
import mcpp.toolchain.hostflags;   // the compile-token producer the package std module reuses
import mcpp.toolchain.cppfly;
import mcpp.toolchain.detect;
import mcpp.toolchain.dialect;
import mcpp.toolchain.model;      // is_msvc_target — the MSVC-ABI default (#718)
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
import mcpp.build.linkage_form;   // #519 — which form each dependency takes
import mcpp.build.plan;
import mcpp.build.schedule.policy;
import mcpp.build.flags;          // compute_flags — the per-role contracts (#418)
import mcpp.build.distribution;   // dist::Role / dist::Contract to_string
import mcpp.build.graph_shape;  // #407: the graph says which mode wrote it
import mcpp.build.runtime_validation;  // declared artifact -> identity verdict
import mcpp.build.cache_key;
import mcpp.build.graph_engine;
import mcpp.pack.abi_tag;      // the tag a prebuilt dependency is checked against
import mcpp.build.linked_files;
import mcpp.pack.prebuilt;     // …and the check itself
import mcpp.pack.stage_tree;   // where `${mcpp.stage_dir}` points, and its manifest
import mcpp.build.build_program;
import mcpp.build.resources;    // #365 Windows resources: synthesise / scan / find rc
import mcpp.build.backend;      // BuildOptions for the tool sub-build
import mcpp.build.ninja;        // make_ninja_backend — driving that sub-build
import mcpp.lockfile;
import mcpp.config;
import mcpp.provider;
import mcpp.provider.select;
import mcpp.runtime.binding;
import mcpp.toolchain.post_install;
import mcpp.build.runner_lookup;
import mcpp.fetcher;
import mcpp.fetcher.progress;
import mcpp.pm.resolver;
import mcpp.pm.index_spec;
import mcpp.pm.index_contract;
import mcpp.pm.index_route;
import mcpp.pm.index_refresh;
import mcpp.pm.mangle;
import mcpp.pm.compat;
import mcpp.pm.dep_spec;
import mcpp.pm.dependency_selector;
import mcpp.pm.lock_io;
import mcpp.version_req;
import mcpp.ui;
import mcpp.log;

namespace mcpp::build {


// SUB-STEPS (mcpp#722 / T6). Each function below is one section of
// phase13_finish, named for what its own banner already called it,
// extracted verbatim: statements moved, not reordered or rewritten. Every
// step takes the same (PrepareState&, BuildContext&) pair phase13_finish
// held locally, called in the original order from the slimmed-down
// phase13_finish at the bottom of this file. Internal linkage: these
// names are this file's own, not part of mcpp.build.prepare's surface;
// the two records steps live in records.cpp and are declared in `:state`.

static void step13_report_packages(PrepareState& state, BuildContext& ctx);


// The version dependencies of package `index`, the suppliers of target-side
// layers excepted: a consumer's platform supplies those.
static std::vector<mcpp::build::PublishedDependency> published_dependencies(const PrepareState& state,
                                                                            std::size_t index) {
    std::vector<mcpp::build::PublishedDependency> out;
    for (auto const& e : state.dependencyEdges) {
        const auto d = e.dependencyPackageIndex;
        if (e.consumerPackageIndex != index || d == 0 || d >= state.packages.size() || e.buildTable || e.devTable
            || std::ranges::contains(state.layerProviderIndices, d))
            continue;
        const auto name = mcpp::build::qualified_package_name(state.packages[d].manifest);
        const bool cxx = std::ranges::any_of(state.scan.graph.units, [&](auto const& u) {
            return u.packageName == name
                && (u.kind == mcpp::SourceKind::ModuleInterface || u.kind == mcpp::SourceKind::Cxx); });
        for (auto const& [key, record] : state.resolved) {
            if (!key.scope.empty() || record.source != "version" || record.depIndex + 1 != d) continue;
            mcpp::build::PublishedDependency dep{ .name = name, .version = record.version, .cxx = cxx };
            if (auto it = state.entryPrebuilts.find({key.ns, key.shortName, record.version});
                it != state.entryPrebuilts.end())
                dep.prebuilt = it->second;
            out.push_back(std::move(dep));
            break;
        }
    }
    return out;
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

// What a consumer of package `index` is given by the package itself. The
// directories of a dependency it names by version are left out: a library package
// names that dependency in `[dependencies]`, which gives them.
static mcpp::build::PublishedUsage published_usage(const PrepareState& state, std::size_t index) {
    auto const& pkg = state.packages[index];
    mcpp::build::PublishedUsage out{ .includeDirs      = pkg.publicUsage.includeDirs,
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
        else out.unnamed.push_back(mcpp::build::qualified_package_name(state.packages[d].manifest));
    }
    out.dependencies = published_dependencies(state, index);
    if (auto it = state.interfaceDefines.find(index); it != state.interfaceDefines.end()) out.defines = it->second;
    if (index == 0)
        out.features.assign(state.activeRootFeatures.begin(), state.activeRootFeatures.end());
    else if (index < state.activeFeaturesByPackage.size())
        out.features = state.activeFeaturesByPackage[index];
    return out;
}

// The shared libraries the plan links for a package, and those in a directory
// a package states for its run time.
static std::vector<std::string> supplied_libraries(const PrepareState& state,
                                                   const mcpp::build::BuildPlan& plan) {
    std::set<std::string> names, layers;
    std::vector<mcpp::modgraph::PackageRoot> others;
    for (std::size_t i = 0; i < state.packages.size(); ++i) {
        if (std::ranges::contains(state.layerProviderIndices, i))
            layers.insert(mcpp::build::qualified_package_name(state.packages[i].manifest));
        else
            others.push_back(state.packages[i]);
    }
    for (auto const& lu : plan.linkUnits)
        if (lu.kind == mcpp::build::LinkUnit::SharedLibrary && !layers.contains(lu.package))
            names.insert(lu.soname.empty() ? lu.output.filename().string() : lu.soname);
    std::error_code ec;
    for (auto const& dir : mcpp::build::resolve_runtime_contract(others).linkIntent.runtimeSearchDirs)
        for (auto const& entry : std::filesystem::directory_iterator(dir, ec))
            if (auto name = mcpp::modgraph::try_narrow(entry.path().filename())) names.insert(std::move(*name));
    names.erase(plan.builtRuntime.sharedName);
    return {names.begin(), names.end()};
}

// The dependency of the root `BuildOverrides::subject_name` names.
static std::optional<mcpp::build::SubjectDependency> subject_dependency(const PrepareState& state) {
    auto const& name = state.overrides.subject_name;
    if (name.empty()) return std::nullopt;
    auto spelled = [](std::string const& ns) {
        return ns == mcpp::pm::kDefaultNamespace ? std::string{} : ns;
    };
    for (auto const& [key, record] : state.resolved) {
        if (!key.scope.empty() || key.shortName != name || record.source != "version"
            || spelled(key.ns) != spelled(state.overrides.subject_namespace)
            || record.depIndex >= state.dep_manifests.size())
            continue;
        auto const& manifest = *state.dep_manifests[record.depIndex];
        mcpp::build::SubjectDependency out{
            .root     = state.packages[record.depIndex + 1].root,
            .manifest = manifest.beforeConditionalMerge
                            ? manifest.beforeConditionalMerge
                            : std::make_shared<const mcpp::manifest::Manifest>(manifest),
            .version  = record.version,
        };
        if (auto it = state.entryDigests.find({key.ns, key.shortName, record.version});
            it != state.entryDigests.end())
            out.sha256 = it->second;
        return out;
    }
    return std::nullopt;
}

static std::expected<void, std::string> step13_source_packages(PrepareState& state, BuildContext& ctx) {
    {
        std::error_code ec;
        const bool firstPlan = !std::filesystem::exists(ctx.outputDir / "build.ninja", ec);
        for (auto const& [what, hint] : pending_flag_words_notes())
            if (firstPlan) mcpp::diag::warning("build/flag-words", what, hint);
        pending_flag_words_notes().clear();
    }
    ctx.stdBmi     = state.stdBmiPath;
    ctx.stdObject  = state.stdObjectPath;
    // Copied, not moved: `describedStdModule` is read again once `ctx.plan`
    // exists (below), to recover the standard-library units' commands onto
    // it (StdModuleUnit, C5 / D5a-b). A `std::optional` move leaves the
    // source engaged with a moved-from value, so a plain move here would
    // hand build_database.cppm's render() a value and the plan an empty one.
    ctx.stdModule  = state.describedStdModule;
    // Every directory a package payload may legitimately have been INSTALLED
    // into. There is more than one: the global registry, plus the two
    // project-local data roots a custom git index installs into
    // (`config::project_xlings_data_roots`). make_plan uses these to anchor the
    // cache address of a dependency source that lives outside its own package
    // root, and the cacheability gate below uses the same list to decide
    // whether a package's sources really came from a store. ONE definition,
    // two uses — deriving the same fact twice is how the object layout and the
    // cache key drifted apart in the first place (#344).
    // Which source trees does the fast path have to watch besides this one?
    //
    // A package whose root is neither under `projectRoot` nor under a directory
    // mcpp OWNS is a `path` dependency — the shape every workspace member takes
    // towards its siblings — and its sources are read on every build. See
    // BuildContext::depSourceRoots for what the list is for.
    //
    // WHAT IS EXCLUDED, AND WHY IT IS "WHO WROTE THE DIRECTORY" RATHER THAN
    // "WHICH KIND OF DEPENDENCY". An xpkg payload under the store is written
    // once at install time and never edited. A git checkout under
    // `<mcpp home>/git/<hash>` is a pinned revision in a hash-addressed
    // directory: changing the revision changes the directory name, and the
    // manifest that names it is already swept. Neither can change under a warm
    // build, so sweeping them would buy nothing and cost a directory walk per
    // dependency on every invocation — which is the fast path this whole change
    // exists to keep.
    //
    // A `path` dependency is the opposite on both counts: it is the user's
    // working tree, and editing it is the point.
    {
        std::vector<std::filesystem::path> owned = state.storeRoots;
        owned.push_back(mcpp::home::root());
        std::vector<DepSourceRoot> roots;
        auto rootOf = [&](std::size_t i, std::filesystem::path n) {
            const auto& bc = state.packages[i].manifest.buildConfig;
            return DepSourceRoot{std::move(n), bc.moduleExtensions, bc.deviceExtensions};
        };
        auto recorded = [&](const std::filesystem::path& n) {
            return std::ranges::any_of(roots, [&](const DepSourceRoot& r) { return r.root == n; });
        };
        // The same enumeration answers a second reader: which packages were
        // read from an editable tree, with their source globs (the build
        // database lists them as the inputs that change the plan).
        auto qualified = [](const mcpp::manifest::Manifest& pm) {
            return pm.package.namespace_.empty()
                ? pm.package.name
                : pm.package.namespace_ + "." + pm.package.name;
        };
        for (std::size_t i = 0; i < state.packages.size(); ++i) {
            const auto& pkgRoot = state.packages[i].root;
            if (pkgRoot.empty()) continue;
            if (i > 0 && mcpp::build::path_is_under_any(pkgRoot, owned)) continue;
            auto normalized = pkgRoot.lexically_normal();
            const bool known = std::ranges::any_of(ctx.sourcePackages,
                [&](const BuildContext::SourcePackage& sp) {
                    return sp.root.lexically_normal() == normalized;
                });
            // Legacy project-local index payloads can lie outside storeRoots.
            // Their version, not an editable source tree, is the input (#807).
            const bool versionPayload = i > 0 && i - 1 < state.dep_cache_identities.size()
                && state.dep_cache_identities[i - 1].sourceKind == "version";
            if (!known && !versionPayload)
                ctx.sourcePackages.push_back({qualified(state.packages[i].manifest),
                                              normalized,
                                              state.packages[i].manifest.modules.sources});
            if (i == 0 || normalized == state.root->lexically_normal()) continue;
            if (!recorded(normalized))
                roots.push_back(rootOf(i, std::move(normalized)));
        }
        // What was read and is no package of the graph.
        for (auto const& read : state.readPackages) {
            auto normalized = read.lexically_normal();
            if (!mcpp::build::path_is_under_any(normalized, owned) && !recorded(normalized))
                roots.push_back({std::move(normalized), {}, {}});
        }
        // A workspace plan's members are its projects: their trees are what
        // the fast path sweeps, the workspace's own package included.
        if (state.workspacePlan())
            for (std::size_t i = 1; i < state.packages.size(); ++i) {
                if (!state.packages[i].selectedMember) continue;
                auto normalized = state.packages[i].root.lexically_normal();
                if (!recorded(normalized))
                    roots.push_back(rootOf(i, std::move(normalized)));
            }
        ctx.depSourceRoots = std::move(roots);
    }
    // The selected members, in selection order (§15).
    if (state.workspacePlan()) {
        for (auto const& mp : state.selectedMemberPaths) {
            const auto dir = state.runtimeWorkspaceRoot / mp;
            for (std::size_t i = 1; i < state.packages.size(); ++i) {
                auto const& pkg = state.packages[i];
                if (!pkg.selectedMember) continue;
                if (!mcpp::libs::path_identity::same(pkg.root, dir)) continue;
                ctx.workspaceMembers.push_back({
                    .name = pkg.manifest.package.namespace_.empty()
                        ? pkg.manifest.package.name
                        : pkg.manifest.package.namespace_ + "." + pkg.manifest.package.name,
                    .memberPath = mp,
                    .root = pkg.root,
                    .productDir = pkg.memberProducts,
                    .manifest = pkg.manifest,
                    .published = published_usage(state, i),
                });
                break;
            }
        }
        // Which member each package acts for in a pack of several members.
        state.computePackReach();
        ctx.packReach = state.packReach;
    }
    return {};
}

std::vector<std::filesystem::path> stated_tool_dirs(PrepareState& state,
                                                    const std::vector<std::string>& xlingsSpecs) {
    std::vector<std::filesystem::path> dirs;
    auto add = [&](std::filesystem::path d) {
        if (std::ranges::find(dirs, d) == dirs.end()) dirs.push_back(std::move(d));
    };
    // THE PROGRAMS THE GRAPH BUILT FOR THIS MACHINE COME FIRST. A runner a
    // dependency's `tools` built (`okrun` from `openkal-tools`) is the one the
    // project asked for by depending on it, ahead of a payload's and of PATH.
    for (auto const& [name, path] : state.rootTools) add(path.parent_path());
    // An overridden payload's programs are looked up where the override
    // put them (mcpp#755), first: the project said that is where they are.
    for (auto const& key : state.xlingsOverridden)
        if (auto ov = payload_override(state, key); ov && *ov)
            for (auto& d : mcpp::build::runner_lookup::payload_search_dirs((*ov)->root)) add(std::move(d));
    if (xlingsSpecs.empty()) return dirs;
    auto cfg = state.get_cfg(true);
    if (!cfg) return dirs;
    auto xlEnv = mcpp::config::make_xlings_env(**cfg);
    for (auto const& spec : xlingsSpecs) {
        auto ref = mcpp::provider::parse_ref(spec);
        if (auto dir = mcpp::provider::payload(*mcpp::provider::open(xlEnv), ref))
            // `bin/`, then the payload root. The measurement that added the
            // second entry is recorded with the rule, in
            // runner_lookup::payload_search_dirs.
            for (auto& d : mcpp::build::runner_lookup::payload_search_dirs(*dir)) add(std::move(d));
    }
    return dirs;
}

// The variables that select a project file's environment for its programs when its state is the
// machine's xlings' (beside the declaration): its programs dispatch by them, as in a shell that
// entered the project. Empty for every other environment.
static std::vector<std::pair<std::string, std::string>> stated_environment_vars(const PrepareState& state) {
    const auto& s = state.runtimeBindingSnapshot.selection;
    if (s.mode != mcpp::provider::runtime::RuntimeSelection::Mode::ProjectFile
        || s.stateRoot != s.declaration.parent_path() / ".xlings")
        return {};
    std::vector<std::pair<std::string, std::string>> out{{"XLINGS_PROJECT_DIR", s.declaration.parent_path().string()}};
    const auto file = s.declaration.filename().string();
    if (file != "xlings.toml" && file.starts_with("xlings.") && file.ends_with(".toml"))
        out.emplace_back("XLINGS_PROJECT_SUBOS", file.substr(7, file.size() - 7 - 5));
    return out;
}

void set_build_program_path(mcpp::build::BuildProgramEnv& env, PrepareState& state) {
    env.toolsBin = state.projectSubosBin;
    env.toolsVars = stated_environment_vars(state);
    // Before the early pass (a toolchain's build program) no address is
    // provisioned, and the stated directories are the tools already built.
    env.statedToolDirs = stated_tool_dirs(state, state.statedXlingsSpecs);
}

static std::expected<void, std::string> step13_runner_and_xlings(PrepareState& state, BuildContext& ctx) {
    ctx.statedEnvironmentBin = state.projectSubosBin;
    ctx.statedEnvironmentVars = stated_environment_vars(state);
    ctx.plan.statedEnvironment = state.runtimeBindingSnapshot.selection.mode
        != mcpp::provider::runtime::RuntimeSelection::Mode::McppDefault;
    // Where a runner may find the programs this project declared (#544). The
    // same resolution `fillXpkgDirs` hands to build programs, kept as
    // directories rather than env vars because the reader is mcpp's own
    // lookup, not a child process. See BuildContext::xlingsDepBinDirs.
    //
    // AND EVERY PACKAGE IN THE GRAPH, NOT ONLY THE ROOT — WHICH IS THE
    // CASE THIS FEATURE EXISTS FOR.
    //
    // A board-support package is precisely the thing that knows which emulator
    // or probe reaches its machine, and it declares that emulator under its own
    // `[xlings] deps`. Collecting only the ROOT's declarations meant a runner
    // could name a program by bare name only when the CONSUMER had also
    // declared it — which is the duplication the board package exists to
    // remove. Measured on `mcpplibs/aarch64-virt-rt`: with the board naming
    // `qemu-system-aarch64` bare, `mcpp run` searched PATH, found the shim or
    // nothing, and reported a missing runner while the emulator sat installed
    // in the payload the board had declared.
    //
    // Ordering is root-first: a consumer that declares its own payload gets to
    // decide, and a dependency supplies the answer when the consumer said
    // nothing. A payload that is declared but not installed contributes
    // nothing, and the lookup continues to PATH.
    //
    // AND THE SET COLLECTED HERE IS ALSO THE SET PROVISIONED. Looking in a
    // directory that nothing installed is a lookup that can only fail, and the
    // engine had exactly that shape: a dependency's declaration was searched
    // and never acted on. The two definitions are one expression below, so
    // they cannot drift — the third of the three hazards §12.6 named.
    {
        // THE SAME SPLIT THE EARLY PASS USED. Written once, above, next to the
        // provisioning that has to happen before build.mcpp; this site reads it
        // for the records below. Two copies of "what did the graph declare"
        // would be two definitions of the same word.
        auto split = state.graph_xlings_split();
        if (!split) {
            refusal::record(refusal::Code::ToolVersionConflict);
            return std::unexpected(split.error());
        }
        auto& xlingsSpecs = split->first;
        auto& fromGraph   = split->second;
        // THE ROOT'S OWN PASS RAN LONG AGO, AND THIS ONE MUST NOT REPEAT IT.
        // The stamp is keyed by the LIST, so provisioning root+graph together
        // would key a different list than the early pass wrote and re-run an
        // xlings round trip on every build. Only what the graph added is
        // provisioned here, under its own key.
        //
        // Since the graph's pass moved above build.mcpp this call is normally a
        // stamp hit. It is kept rather than deleted because the stamp is keyed
        // by content: if the early pass did not run, or ran on a different
        // list, this is still the site that makes the record true.
        if (!fromGraph.empty()) {
            if (auto cfg = state.get_cfg(true)) {
                if (auto pv = provision_xlings_addresses(
                        **cfg, fromGraph, *state.root,
                        "[xlings.dependencies] entries declared by dependencies");
                    !pv) return std::unexpected(pv.error());
            }
        }
        xlingsSpecs.insert(xlingsSpecs.end(), fromGraph.begin(), fromGraph.end());
        // What a RUN would additionally have asked for. Recorded rather than
        // installed: this verb is not running anything, and installing it
        // anyway is the behaviour the tier exists to remove.
        if (state.toolPurpose == ToolPurpose::Build) {
            for (std::size_t i = 0; i < state.packages.size() && !ctx.runTierPending; ++i) {
                const auto& man = state.packages[i].manifest;
                const auto feats = i < state.activeFeaturesByPackage.size()
                    ? state.activeFeaturesByPackage[i] : std::vector<std::string>{};
                for (auto const& spec : applicable_xlings_addresses(
                         man, feats, ToolPurpose::Run, /*isRoot=*/i == 0
                         || state.packages[i].selectedMember))
                    if (std::ranges::find(xlingsSpecs, spec) == xlingsSpecs.end()
                        && !state.xlingsSkipped.contains(spec))
                        { ctx.runTierPending = true; break; }
            }
        }
        for (auto& d : stated_tool_dirs(state, xlingsSpecs))
            if (std::ranges::find(ctx.xlingsDepBinDirs, d) == ctx.xlingsDepBinDirs.end())
                ctx.xlingsDepBinDirs.push_back(std::move(d));
        if (!xlingsSpecs.empty()) {
            if (auto cfg = state.get_cfg(true)) {
                auto xlEnv = mcpp::config::make_xlings_env(**cfg);
                for (auto const& spec : xlingsSpecs)
                    if (auto dir = mcpp::provider::payload(*mcpp::provider::open(xlEnv),
                                                           mcpp::provider::parse_ref(spec)))
                        ctx.xlingsPayloads.push_back(*dir);
            }
        }
    }
    return {};
}

static std::expected<void, std::string> step13_prebuilt_check(PrepareState& state, BuildContext& ctx) {
    if (auto r = step13_image_compilers(state); !r) return r;
    // ─── Prebuilt dependencies: check before planning to link them ─────
    //
    // Here rather than at each place a dependency manifest is loaded, because
    // there are three of those and the check needs the RESOLVED toolchain,
    // which only exists by now. One pass over the assembled package list is
    // also the only spelling under which a package cannot be checked twice
    // with two different answers.
    //
    // The current tag's SHAPE follows the package's: a package that publishes
    // a triple-only tag is saying its interface is `extern "C"`, and comparing
    // it against a full tag would refuse a combination it explicitly allows.
    // `tag_check` already treats an unnamed dimension as don't-care, so one
    // full tag on this side is correct for both.
    {
        const auto canonicalTriple = state.tc->targetTriple.empty()
            ? mcpp::toolchain::triple::host_triple().str()
            : [&] {
                  auto t = mcpp::toolchain::triple::parse(state.tc->targetTriple);
                  return t ? t->str() : state.tc->targetTriple;
              }();
        auto currentTag = mcpp::pack::cxx_surface_tag(
            *state.tc, canonicalTriple, state.m->cppStandard.level);
        // What THIS build targets on the device axis. Absent means it asks for
        // no accelerator, and every artifact then satisfies it vacuously —
        // which is correct, and is why a descriptor lists its CPU-only variant
        // first: the first accepted artifact wins.
        currentTag.accel = mcpp::pack::parse_accel(state.resolvedAccel());
        const auto values = present_values(state);
        for (std::size_t i = 1; i < state.packages.size(); ++i) {
            auto const& pkg = state.packages[i];
            if (!mcpp::pack::is_distribution_package(pkg.manifest)) continue;
            mcpp::pack::PrebuiltCheck chk{
                .packageRoot  = pkg.root,
                .packageLabel = mcpp::manifest::package_id(pkg.manifest.package).canonical(),
                .current      = currentTag,
                .linked       = mcpp::build::linked_files(pkg.manifest, pkg.root),
                .values       = &values,
            };
            if (auto ok = mcpp::pack::check_prebuilt(pkg.manifest, chk); !ok) {
                const auto why = state.interfaceRefusals.find(i);
                return std::unexpected(why == state.interfaceRefusals.end() ? ok.error()
                    : std::format("{}\n  Its images do not serve this build: {}.", ok.error(), why->second));
            }
        }
    }
    return {};
}

// A PACKAGE OF BOTH FORMS keeps each leg's shared library in the `shared/` of the
// leg's directory, where its static one is not (SPEC-014 §4.8), and its link
// statements name the static one. Its shared form is the same statements with
// that directory and the shared library's name: what a distribution package
// states is relative to its root.
static void step13_link_shared_form(PrepareState& state, std::size_t i) {
    auto& pkg = state.packages[i];
    auto const& artifacts = pkg.manifest.runtimeConfig.artifacts;
    std::map<std::string, std::filesystem::path> legs;   // "lib/<dir>" -> its shared library
    for (auto const& a : artifacts)
        if (a.role == "shared-library" && a.path.parent_path().filename() == "shared")
            legs.emplace(a.path.parent_path().parent_path().generic_string(), a.path);
    // The shared library of the leg this build links whose static one `-l<name>` finds.
    const auto stated = pkg.manifest.runtimeConfig.linkIntent.linkLibraryDirs;
    auto shared_of = [&](const std::string& name) -> std::filesystem::path {
        for (auto const& a : artifacts) {
            if (a.role != "static-library"
                || (mcpp::build::library_stem(a.path) != name && a.path.stem().string() != name)) continue;
            const auto leg = legs.find(a.path.parent_path().generic_string());
            if (leg != legs.end() && std::ranges::any_of(stated, [&](auto const& dir) {
                    return dir.generic_string().ends_with(leg->first); }))
                return leg->second;
        }
        return {};
    };
    // `lib/<dir>`, alone or after a root, becomes `lib/<dir>/shared`; a file in
    // it, the same file in `shared/`; the static library's name, the shared one's.
    auto moved = [&](std::string s) {
        if (s.starts_with("-l"))
            if (const auto file = shared_of(s.substr(2)); !file.empty())
                return "-l" + mcpp::build::link_word(pkg.root / file);
        for (auto const& [leg, _] : legs) {
            const auto at = s.rfind(leg);
            if (at == std::string::npos) continue;
            const auto before = std::string_view(s).substr(0, at);
            if (!(before.empty() || before == "-L" || before.ends_with('/') || before.ends_with(':'))) continue;
            const auto end = at + leg.size();
            if (end == s.size()) return s + "/shared";
            if (s[end] == '/' && s.find('/', end + 1) == std::string::npos)
                return s.insert(end, "/shared");
        }
        return s;
    };
    for (auto& flag : pkg.manifest.buildConfig.ldflags) flag = moved(flag);
    for (auto& library : pkg.manifest.runtimeConfig.linkIntent.libraries) {
        const auto file = shared_of(library);
        const auto word = file.empty() ? moved(library) : mcpp::build::link_word(pkg.root / file);
        library = word.starts_with(':') ? (pkg.root / file).lexically_normal().generic_string() : word;
    }
    for (auto& dir : pkg.manifest.runtimeConfig.linkIntent.linkLibraryDirs) dir = moved(dir.generic_string());
    // The root's link line holds this package's flags already.
    for (auto& [key, rec] : state.resolved) {
        if (rec.depIndex + 1 != i) continue;
        auto pooled = rec.linkFlagsAdded;
        withdraw_link_flags(state, i);
        rec.linkFlagsAdded.clear();
        for (auto& flag : pooled) state.m->buildConfig.ldflags.push_back(rec.linkFlagsAdded.emplace_back(moved(flag)));
        break;
    }
}

static std::expected<void, std::string> step13_link_forms(PrepareState& state, BuildContext& ctx) {
    // ── #519: the form each dependency takes, APPLIED ──────────────────────
    //
    // The answers were computed before the root build program (see there).
    //
    // MATERIALISED AS A TARGET KIND, on purpose. A dependency resolved to
    // the shared form becomes an ordinary `SharedLibrary` target, so every
    // emitter mcpp already has applies to it unchanged — the ELF soname and
    // `$ORIGIN`, the PE import library and generated `.def`, the Mach-O
    // install name. That is the whole reason this axis needs no new backend
    // code on any of the three formats. It also means `make_plan` READS the
    // answer instead of deriving it a second time.
    {
        namespace lf = mcpp::build::linkage_form;

        // An edge of a package outside the project that writes the key gets its
        // request IGNORED, and says so — a silently dropped knob is how a knob
        // becomes decoration. The members of the root's workspace are the
        // project, selected or reached (`statesLinkForms`), and honoured.
        for (std::size_t i = 1; i < state.packages.size(); ++i) {
            if (state.statesLinkForms(i)) continue;
            for (auto const& [depName, spec] : state.packages[i].manifest.dependencies)
                if (!spec.linkage.empty())
                    mcpp::diag::warning("build/dependency-linkage", std::format(
                        "'{}' asks for dependency '{}' to be linked as '{}'; link forms "
                        "are the project's (the root and the members of its workspace), "
                        "so this is ignored",
                        state.packages[i].manifest.package.name, depName, spec.linkage));
        }

        for (auto const& [i, form] : state.dependencyLinkForms) {
            auto const& answer = form.answer;
            auto const& facts  = form.facts;

            if (!answer.diagnostic.empty())
                mcpp::diag::degraded("build/dependency-linkage", answer.diagnostic,
                    "this dependency is linked in the other form, which changes "
                    "whether its code travels inside the images that use it");
            // An explicit request honoured against the package's own default
            // (#642 E1): the build did what was asked, so this is information,
            // and it names both statements.
            if (!answer.note.empty())
                mcpp::ui::info("Linkage", answer.note);

            // Used by the interface of its images, the images are the library: files
            // beside the program in the shared form, a part of it otherwise.
            if (auto used = state.usedImages.find(i); used != state.usedImages.end()) {
                used->second.beside = answer.linkage == lf::DepLinkage::Shared;
                mcpp::ui::info("Prebuilt", std::format("{} {}  {} image, {}", state.packages[i].manifest.package.name,
                    state.packages[i].manifest.package.version, used->second.target.os,
                    used->second.beside ? "beside the program" : "carried in the program"));
                continue;
            }
            if (answer.linkage != lf::DepLinkage::Shared) continue;
            if (facts.isDistribution) {   // nothing here to build
                if (facts.shipsStatic && facts.shipsShared) step13_link_shared_form(state, i);
                continue;
            }
            // A package that ALREADY declares a shared target has decided
            // for itself, and its remaining library targets are not part of
            // that decision. Flipping them would change what such a package
            // builds under the DEFAULT request, which is the one property this
            // axis promises never to touch. (No package in mcpp-index has both
            // shapes at once — compat.vulkan's `lib` is overridden to `shared`
            // on Linux rather than joined by it — but "unreachable today" is
            // how the last few of these got in.)
            if (facts.declaredShared) continue;
            for (auto& t : state.packages[i].manifest.targets)
                if (t.kind == mcpp::manifest::Target::Library)
                    t.kind = mcpp::manifest::Target::SharedLibrary;
        }
    }
    return {};
}

// THE DEPENDENCIES' DEBUG INFORMATION (design 2026-11-20 §5.15, SPEC-004 §9
// item 18): the packages from the store and git compile with the level the
// profile's `dependency_debug` resolves to, its flag after the graph's. It is
// one of each package's own flags, so it is part of the package's
// configuration: its instance digest and its cache key change with it.
static void step13_dependency_debug(PrepareState& state) {
    const auto& level = state.m->buildConfig.dependencyDebug;
    if (level.empty() || !state.tc) return;
    const auto& d = mcpp::toolchain::dialect_for(*state.tc);
    const std::string_view flag = level == "lines" ? d.lineDebugFlags : level == "true" ? d.debugFlags : d.noDebugFlags;
    if (flag.empty()) {
        if (level == "false")
            mcpp::diag::degraded("profile/dependency-debug",
                                 "dependency_debug = false: this compiler has no flag that takes back the debug "
                                 "information the profile asks for, so the dependencies keep it",
                                 "the dependencies' objects carry their debug information");
        return;
    }
    const auto element = mcpp::manifest::flag_element(std::string(flag));
    std::set<std::string> named;
    // The resolution's record of each package, as the report names its source.
    auto kind_of = [&](std::size_t i) -> std::string {
        for (auto const& [key, r] : state.resolved)
            if (r.depIndex + 1 == i) return r.source;
        return i - 1 < state.dep_cache_identities.size() ? state.dep_cache_identities[i - 1].sourceKind : std::string{};
    };
    for (std::size_t i = 1; i < state.packages.size(); ++i) {
        const auto kind = kind_of(i);
        if ((kind != "version" && kind != "git") || state.packages[i].selectedMember) continue;
        auto& pkg = state.packages[i];
        for (auto* flags : {&pkg.privateBuild.cflags, &pkg.privateBuild.cxxflags, &pkg.manifest.buildConfig.cflags,
                            &pkg.manifest.buildConfig.cxxflags})
            flags->push_back(element);
        named.insert(mcpp::build::qualified_package_name(pkg.manifest));
    }
    // The scan copied each unit's flags from its package before this step.
    for (auto& u : state.scan.graph.units)
        if (named.contains(u.packageName)) {
            u.packageCflags.push_back(element);
            u.packageCxxflags.push_back(element);
        }
    mcpp::log::verbose("profile", std::format("dependency_debug = {}: {} on {} package(s)", level, flag, named.size()));
}

// The request a graph is planned for (§3, §15): the members its plan builds
// (`group`), and the members the command named (`request`), each joined by a
// record separator. Empty outside a workspace. `.build_cache` keys a
// selection's entry by them, and a plan of its own is named after them.
static std::pair<std::string, std::string> selection_strings(const PrepareState& state) {
    if (!state.workspacePlan()) return {};
    auto join = [](const std::vector<std::string>& v) {
        std::string out;
        for (auto const& x : v) { if (!out.empty()) out += '\x1e'; out += x; }
        return out;
    };
    const auto group = join(state.selectedMemberPaths);
    return {state.overrides.workspace_request.empty() ? group : join(state.overrides.workspace_request), group};
}

static std::expected<void, std::string> step13_make_plan(PrepareState& state, BuildContext& ctx) {
    step13_dependency_debug(state);
    // An image that is not the root's links with its owner's closure's own
    // flags (workspace design 2026-09-29 §15; for a dependency's shared
    // library in every plan since 2026.10.5.2): each package's link flags,
    // its build program's included, with search paths made absolute against
    // the package, as the root's pooled list holds them.
    for (std::size_t i = 1; i < state.packages.size(); ++i)
        state.packages[i].linkUsage.ldflags = normalized_dependency_ldflags(
            state.packages[i].root, state.packages[i].manifest.buildConfig.ldflags);
    // The platform's statement, final: every build program has run.
    step13_platform_statement(state);
    auto planResult = mcpp::build::make_plan(*state.m, *state.tc, state.fp, state.scan.graph, state.report.topoOrder,
                                             state.packages, *state.root, ctx.outputDir,
                                             state.stdBmiPath, state.stdObjectPath, state.storeRoots,
                                             &state.platform);
    if (!planResult) return std::unexpected(planResult.error());
    ctx.plan        = std::move(*planResult);
    // `trim_paths` per package (mcpp#844, design 2026-10-26 part 2 §10.4): a
    // unit's map is the fixed roots and the roots of its package's dependency
    // closure, which is every prefix its outputs can hold and does not depend
    // on the members this plan builds.
    if (!ctx.plan.trimMap.empty()) {
        const auto n = state.packages.size();
        std::vector<std::vector<std::size_t>> deps(n);
        // Not along a dev edge: a dev-dependency reaches the test units, which
        // keep their paths, so the package's own map is the one `mcpp build`
        // gives it and its commands are the same under `mcpp test`.
        for (auto const& e : state.dependencyEdges)
            if (e.consumerPackageIndex < n && e.dependencyPackageIndex < n && !e.devTable
                && e.matches_mutex_instance(MutexGroupInstance::Target))
                deps[e.consumerPackageIndex].push_back(e.dependencyPackageIndex);
        for (std::size_t i = 0; i < n; ++i) {
            std::vector<char> closure(n, 0);
            std::vector<std::size_t> todo{i};
            while (!todo.empty()) {
                const auto at = todo.back();
                todo.pop_back();
                if (closure[at]) continue;
                closure[at] = 1;
                for (auto d : deps[at]) todo.push_back(d);
            }
            ctx.plan.packageTrimMaps.try_emplace(
                mcpp::build::qualified_package_name(state.packages[i].manifest),
                mcpp::build::trim_map(state.packages, *state.tc, ctx.outputDir,
                                      state.storeRoots, closure));
        }
    }
    note_root_link_words_withheld(state, ctx);
    if (auto r = scope_lto(state, ctx); !r) return std::unexpected(r.error());
    // The request the graph is planned for (§3, §15): the plan's members and
    // the requested features, which name no directory.
    if (state.workspacePlan())
        std::tie(ctx.workspaceRequest, ctx.workspaceGroup) = selection_strings(state);
    // The plan's own directory, when it has one (§3.7.1).
    ctx.plan.stateDir = ctx.planStateDir;
    if (!ctx.planStateDir.empty()) ctx.plan.graphFile = (ctx.planStateDir / "build.ninja").generic_string();
    ctx.plan.requestTag = mcpp::build::request_tag(
        ctx.workspaceGroup,
        state.workspacePlan() ? state.requestedFeatures : state.overrides.features);
    // SPEC-007 R4.3: a declared deploy outranks a search directory's file of
    // the same name, and a difference between the two is stated ONCE, by the
    // post-link placement edge, through the edge-advice channel
    // (mcpp.build.advice) that mcpp reports after a successful build. The
    // planning-time statement that stood here (#727) was a second statement
    // of the same fact, and could not see a directory a `prepare` action
    // fills (WS3 of the 2026-09-28 design).
    // Resolved far above, where the dependency graph first exists. It is
    // attached here rather than threaded through `make_plan` because nothing
    // that function does depends on it: the flag assembly that does reads the
    // plan, and every reader of `compute_flags` runs after this line.
    ctx.plan.targetSide = state.resolvedTargetSide;
    ctx.plan.contractTargetSide = state.contractTargetSide;

    // C5 / D5a-b (design 2026-09-26 §3.5): the standard-library units this
    // configuration's build compiles, when it imports `std`. Recovered here,
    // once, from the SAME command derivation `ensure_built` and
    // `describe_std_module` both read (mcpp.toolchain.stdmod), and carried on
    // the plan (BuildPlan::stdModuleUnits) so compile_commands.json,
    // `emit --spec compile-commands` and the S1 document render the exact
    // same record and cannot disagree (P1, mcpp.build.compile_commands).
    if (state.describedStdModule) {
        const auto& sm = *state.describedStdModule;
        auto add_std_unit = [&](const std::filesystem::path& source,
                                const std::vector<std::string>& commands,
                                const std::filesystem::path& object,
                                const std::filesystem::path& bmi,
                                std::string_view module,
                                std::vector<std::string> requiresModules) {
            if (source.empty() || commands.empty()) return;
            auto inv = mcpp::build::recover_invocation(
                commands, source, state.tc->binaryPath, sm.cacheDir,
                (mcpplibs::os::host() == mcpplibs::os::platform::windows));
            if (!inv) {
                state.planNotes.push_back({"MCPP_BUILD_DATABASE_STD_UNIT_UNDESCRIBED",
                    std::format("no command that builds the {} module names its "
                                "source '{}'; the unit is not listed",
                                module, source.string())});
                return;
            }
            ctx.plan.stdModuleUnits.push_back(mcpp::build::StdModuleUnit{
                .source = source,
                .workDirectory = std::move(inv->workDirectory),
                .arguments = std::move(inv->arguments),
                .object = object,
                .bmi = bmi,
                .module = std::string(module),
                .requiresModules = std::move(requiresModules),
            });
        };
        add_std_unit(state.tc->stdModuleSource, sm.stdCommands, sm.objectPath,
                    sm.bmiPath, "std", {});
        add_std_unit(state.tc->stdCompatSource, sm.compatCommands, sm.compatObjectPath,
                    sm.compatBmiPath, "std.compat", {"std"});
    }
    return {};
}

// THE C++ ISLAND (design 2026-10-26 §6.3, D13): whether a C++ runtime other
// than this build's own reaches its link, and from where. Three sources, one
// answer: a package's private `mcpp:c++-abi` requirement the graph does not
// meet (declared), a link word naming the other runtime (`-l:libstdc++.so.6`,
// typed by name rather than found by substring), and a library the line names
// whose DT_NEEDED is the other runtime. The last two are islands no package
// declared -- verified the same way, and reported to the author.
//
// Condition 1 is decided here, where the link units exist: an island is one
// C++ image of ours with the other runtime behind it, so a build that also
// links a C++ shared library has several images on two runtimes, which no
// link order makes reliable -- refused, naming the library.
static std::expected<void, std::string> step13_cxx_islands(PrepareState& state, BuildContext& ctx) {
    namespace rt = mcpp::build::cxx_runtime;
    auto& plan = ctx.plan;
    if (!state.tc) return {};
    const auto ownName = plan.targetSide.cxx.fromGraph() && plan.targetSide.cxx.interfaceName == "libstdc++"
        ? std::string("libstdc++")
        : mcpp::toolchain::capabilities_for(*state.tc).stdlib_id;
    const auto own = rt::runtime_of_stdlib(ownName);
    if (own == rt::Runtime::None) return {};
    const auto other = own == rt::Runtime::Libcxx ? rt::Runtime::Libstdcxx : rt::Runtime::Libcxx;

    mcpp::build::BuildPlan::CxxIsland island;
    island.own = ownName;
    island.foreign = std::string(rt::name_of(other));
    // By qualified name, which is how an action names the package it belongs
    // to: the island's objects are the outputs of its `role = "object"`
    // actions -- a second compiler's, built against the other runtime.
    for (auto const& i : state.cxxIslands) {
        if (rt::runtime_of_stdlib(i.interfaceName) != other) continue;
        for (auto const& pkg : state.packages) {
            const auto id = pkg.manifest.package.version.empty()
                ? pkg.manifest.package.name
                : std::format("{}@{}", pkg.manifest.package.name, pkg.manifest.package.version);
            if (id == i.requiredBy) {
                island.packages.push_back(mcpp::build::qualified_package_name(pkg.manifest));
                break;
            }
        }
    }
    // The link words, and the libraries they name.
    std::vector<std::filesystem::path> searchDirs;
    std::vector<std::string> libs;
    const auto words = mcpp::manifest::flag_words(plan.manifest.buildConfig.ldflags);
    for (std::size_t i = 0; i < words.size(); ++i) {
        const auto& w = words[i];
        if (rt::runtime_named_by(w) == other) { island.namedWords.push_back(w); continue; }
        if (w == "-L" && i + 1 < words.size()) searchDirs.emplace_back(words[++i]);
        else if (w.starts_with("-L") && w.size() > 2) searchDirs.emplace_back(w.substr(2));
        else if (w.starts_with("-l:")) libs.push_back(w.substr(3));
        else if (w.starts_with("-l") && w.size() > 2) libs.push_back("lib" + w.substr(2) + ".so");
        else if (!w.starts_with("-") && w.find(".so") != std::string::npos) libs.push_back(w);
    }
    for (auto const& lib : libs) {
        std::filesystem::path path(lib);
        std::error_code ec;
        if (!path.is_absolute()) {
            path.clear();
            for (auto const& d : searchDirs)
                if (std::filesystem::exists(d / lib, ec)) { path = d / lib; break; }
        }
        if (path.empty() || !std::filesystem::exists(path, ec)) continue;
        auto facts = mcpp::runtime::elf::inspect_elf_runtime(path);
        if (!facts) continue;
        for (auto const& n : facts->needed)
            if (rt::runtime_of_soname(n) == other) {
                island.neededBy.push_back(path.filename().string());
                break;
            }
    }
    if (island.packages.empty() && island.namedWords.empty() && island.neededBy.empty()) return {};

    for (auto const& lu : plan.linkUnits) {
        if (lu.kind != mcpp::build::LinkUnit::SharedLibrary || !mcpp::build::link_unit_holds_cxx(plan, lu))
            continue;
        mcpp::build::refusal::record(mcpp::build::refusal::Code::LayerRequirement);
        std::string from = !island.packages.empty() ? island.packages.front()
                         : !island.namedWords.empty() ? "`" + island.namedWords.front() + "`"
                         : island.neededBy.front();
        return std::unexpected(std::format(
            "{} brings {} into a build whose C++ runtime is {}, and `{}` is a C++ shared library of "
            "this build [cxx-runtime-island].\n"
            "       Two runtimes are reliable only behind one C++ image of ours: with several "
            "images, the two runtimes' ABI names (`__cxa_throw`, the `std::exception` family) are "
            "shared across the process and each image may bind the other's (SPEC-002 §6).\n"
            "       Build with one runtime: depend on a package that provides `mcpp:c++-abi={}`, "
            "or build with a toolchain whose runtime is {}; or make `{}` static.",
            from, island.foreign, island.own, lu.targetName, island.foreign, island.foreign,
            lu.targetName));
    }
    // COMPAT(undeclared-cxx-runtime): accepted as the island it is, verified
    // alike, and reported so the package that wrote the word declares it.
    if (island.packages.empty()) {
        std::string what = !island.namedWords.empty()
            ? std::format("the link word `{}` names", island.namedWords.front())
            : std::format("{}, named on the link line, needs", island.neededBy.front());
        state.reportCompatUse("undeclared-cxx-runtime", 0, std::format(
            "{} {}, a C++ runtime other than this build's ({}), and no package declares it; "
            "it is accepted as an island and verified after the link, which", what,
            island.foreign, island.own));
    }
    plan.cxxIsland = std::move(island);
    return {};
}

static std::expected<void, std::string> step13_cxx_private_runtime(PrepareState& state, BuildContext& ctx) {
    // A DEPENDENCY'S C++ SHARED LIBRARY OVER A C++ RUNTIME THAT IS A PACKAGE
    // (#641, item 5).
    //
    // The runtime package is linked like every other static package: its
    // objects go into the program. A dependency's shared library is linked from
    // its own package's objects, and `-nostdlib++` withholds the driver's
    // runtime, so the library has no C++ runtime at all. A private copy does
    // not come for free either: `llvm.libcxx` compiles its classes with hidden
    // visibility, so no image resolves against another's copy, and each image
    // then holds its own type information for the library's classes. Measured
    // on x86_64 Linux, an exception of `std::runtime_error` thrown in such a
    // library is not caught by that type in the program; libc++ documents the
    // same identity split for hidden types on arm64 Apple.
    //
    // So the private copy is linked only when the manifest states it for
    // shared libraries (`cxx_runtime = { shared = "self-contained" }`, the key
    // that already means a private runtime in each shared library for the
    // payload's runtime), and every other case is refused here, before
    // anything compiles. Each build this refuses failed at link before.
    //
    // A package that supplies the shared form of its run-time leaves nothing
    // to refuse: the program and the library use one image of it
    // (`step13_built_runtime`). Where a target has no other C library than the
    // graph's, that library is the run-time in question, and one with no C++ in
    // it is as short of it.
    const auto target = mcpp::toolchain::triple::parse(state.tc->targetTriple);
    const bool cLibraryToo = target && target->loader_supplies_os() && state.resolvedTargetSide.cAbi.fromGraph();
    const auto providerIndex = cLibraryToo ? state.cLayerProviderIndex
        : state.resolvedTargetSide.cxx.fromGraph() ? state.cxxLayerProviderIndex : std::optional<std::size_t>{};
    if (providerIndex && *providerIndex < state.packages.size() && ctx.plan.builtRuntime.shared.empty()) {
        namespace dist = mcpp::build::dist;
        auto const& provider = state.packages[*providerIndex].manifest;
        const auto providerName = mcpp::build::qualified_package_name(provider);
        auto const& bc = ctx.plan.manifest.buildConfig;
        const auto format = dist::format_for(
            state.tc->targetTriple,
            (mcpplibs::os::host() == mcpplibs::os::platform::windows) ? dist::Format::Pe
            : (mcpplibs::os::host() == mcpplibs::os::platform::macos) ? dist::Format::MachO
                                       : dist::Format::Elf);
        const bool privateCopy =
            dist::stated_shared_library_contract(bc.cxxRuntime, bc.cxxRuntimeShared,
                                                 bc.staticStdlib, format)
            == dist::Contract::SelfContained;
        // A refused library, and the statement that makes it shared when its
        // own package makes it so: an edge's `linkage = "static"` cannot change
        // a form the package constrains (`declaredShared`), so that remedy is
        // offered only where a request or the package's default decided.
        struct Refused { std::string name; std::string statedBy; };
        std::vector<Refused> withoutRuntime;
        auto runtimeObjects = mcpp::build::package_link_objects(ctx.plan, providerName);
        if (cLibraryToo)
            for (auto i : state.layerProviderIndices)
                if (i != *providerIndex)
                    std::ranges::copy(mcpp::build::package_link_objects(ctx.plan,
                                          mcpp::build::qualified_package_name(state.packages[i].manifest)),
                                      std::back_inserter(runtimeObjects));
        for (auto& lu : ctx.plan.linkUnits) {
            if (lu.kind != mcpp::build::LinkUnit::SharedLibrary || !lu.dependencyOwned)
                continue;
            if (!cLibraryToo && !mcpp::build::link_unit_holds_cxx(ctx.plan, lu)) continue;
            if (privateCopy) {
                for (auto const& o : runtimeObjects)
                    if (std::ranges::find(lu.objects, o) == lu.objects.end())
                        lu.objects.push_back(o);
                continue;
            }
            Refused r{ lu.targetName, {} };
            for (auto const& [i, form] : state.dependencyLinkForms) {
                if (!form.facts.declaredShared || i >= state.packages.size()) continue;
                for (auto const& t : state.packages[i].manifest.targets)
                    if (t.name == lu.targetName)
                        r.statedBy = form.facts.declaredSharedBy.empty()
                            ? std::string("its manifest declares a shared library target")
                            : form.facts.declaredSharedBy;
            }
            withoutRuntime.push_back(std::move(r));
        }
        if (!withoutRuntime.empty()) {
            std::string names, constrained;
            bool anyRequested = false;
            for (auto const& r : withoutRuntime) {
                names += (names.empty() ? "'" : ", '") + r.name + "'";
                if (r.statedBy.empty()) anyRequested = true;
                else constrained += std::format(
                    "       '{}' states its form itself ({}), so its edge cannot "
                    "link it static.\n", r.name, r.statedBy);
            }
            const std::string staticRemedy = anyRequested
                ? "       Link the dependency static, on its edge in [dependencies]:\n"
                  "\n"
                  "           <name> = { ..., linkage = \"static\" }\n"
                  "\n"
                  "       or give each shared library a private copy of the runtime:\n"
                : "       Give each shared library a private copy of the runtime:\n";
            refusal::record(refusal::Code::SharedLibraryCxxRuntime);
            if (auto const& built = ctx.plan.builtRuntime; built.present())
                return std::unexpected(std::format(
                    "{} {} linked as a shared library, and '{}' has the run-time of {} in the static "
                    "form only.\n"
                    "       The program and the shared library would each hold a C library and a C++ "
                    "library of their own:\n"
                    "       memory allocated by one cannot be freed by the other, and an exception does "
                    "not pass between them.\n"
                    "{}{}"
                    "\n"
                    "           [target.{}.build]\n"
                    "           cxx_runtime = {{ shared = \"self-contained\" }}",
                    names, withoutRuntime.size() == 1 ? "is" : "are", built.package,
                    state.tc->targetTriple, constrained, staticRemedy, state.tc->targetTriple));
            // The platform names a standard library with a shared form, and this graph builds its own instead.
            const std::string_view shareRemedy = cLibraryToo && state.platformData.sysroot.set
                ? "       The platform's own standard library is shared by the program and its libraries: leave out\n"
                  "       `sysroot = \"source\"`, and any package that supplies the C or the C++ library.\n"
                : "";
            return std::unexpected(std::format(
                "{} {} linked as a shared library, and this graph's {} is "
                "the package '{}@{}', whose objects are linked into the program.\n"
                "       A shared library built here would have no {}: the "
                "package compiles its runtime\n"
                "       with hidden visibility, so one image cannot use another "
                "image's copy.\n"
                "{}{}{}"
                "\n"
                "           [build]\n"
                "           cxx_runtime = {{ shared = \"self-contained\" }}\n"
                "\n"
                "       With a private copy, an exception of a standard library class "
                "thrown in the shared\n"
                "       library is not caught by that class in the program, because "
                "each copy has its own\n"
                "       type information.",
                names, withoutRuntime.size() == 1 ? "is" : "are", cLibraryToo ? "C library" : "C++ runtime",
                providerName, provider.package.version, cLibraryToo ? "C library" : "C++ runtime", constrained,
                shareRemedy, staticRemedy));
        }
    }
    return {};
}

static std::expected<void, std::string> step13_cxx_process_runtime(PrepareState& state, BuildContext& ctx) {
    // ONE PROCESS, ONE C++ RUNTIME; ONE STATIC PACKAGE, ONE IMAGE (#646).
    //
    // Both are decided by `make_plan` and the contract table; this is where a
    // decision that cannot be delivered stops the build before it compiles.
    {
        namespace dist = mcpp::build::dist;
        // The one derivation the link flags read too (`compute_flags`).
        const auto format    = mcpp::build::target_object_format(ctx.plan.toolchain);
        const auto load      = mcpp::build::cxx_shared_load_of(ctx.plan);
        const auto contracts = mcpp::build::role_contracts_of(ctx.plan);
        // A ROW WITHOUT A REDISTRIBUTABLE DIRECTORY CANNOT DELIVER AN
        // EXPLICIT `toolchain-coupled`, AND SAYS SO BEFORE COMPILING.
        //
        // The undeclared case is silent (`msvc_abi_default_contract` already
        // resolved it to host-coupled above); an explicit statement that
        // cannot be met is an error, never a downgrade with a warning — the
        // same rule `mcpp pack`'s mode contradiction follows.
        if (mcpp::toolchain::is_msvc_target(*state.tc)
            && state.tc->base.msvc.redistDir.empty()) {
            struct { dist::Contract c; bool stated; std::string_view role; } rows[] = {
                {contracts.program, contracts.programStated, "distributable"},
                {contracts.tests,   contracts.testsStated,   "test"},
                {contracts.shared,  contracts.sharedStated,  "shared-library"},
            };
            for (auto const& r : rows) {
                if (r.c != dist::Contract::ToolchainCoupled || !r.stated) continue;
                refusal::record(refusal::Code::MsvcRedistUnavailable);
                return std::unexpected(std::format(
                    "cxx_runtime = \"toolchain-coupled\" cannot be delivered "
                    "for the {} target: this MSVC toolset carries no "
                    "VC\\Redist\\MSVC directory to stage vcruntime140.dll / "
                    "msvcp140.dll from.\n"
                    "       Use cxx_runtime = \"host-coupled\", or a toolset "
                    "that ships its redistributable.",
                    r.role));
            }
        }
        // A FILE OF THE C++ RUNTIME DECLARED WHERE THE CONTRACT SAYS THERE IS
        // NONE. Under host-coupled the system's runtime serves the program, and
        // the runtime placement resolver places no copy from any source; a
        // declared copy is the one statement it cannot honour, so the build
        // stops here, before compiling, with both statements named.
        if (mcpp::toolchain::is_msvc_target(*state.tc)) {
            const auto flags = mcpp::build::compute_flags(ctx.plan);
            if (!flags.runtimeErrors.empty()) {
                refusal::record(refusal::Code::CrtDeclaredUnderHostCoupled);
                std::string lines;
                for (auto const& e : flags.runtimeErrors)
                    lines += (lines.empty() ? "" : "\n       ") + e;
                return std::unexpected(lines);
            }
        }
        // F3a. A stated self-contained program over a coupled C++ shared
        // library of this build: the program would carry a static C++ runtime
        // and the library would load a shared one. The unstated case needs no
        // refusal, because `role_contracts` then gives the program the
        // library's contract.
        const dist::CxxSharedLoad own{
            .program = mcpp::build::image_loads_cxx_shared_library(ctx.plan, mcpp::build::LinkUnit::Binary, false),
            .tests   = mcpp::build::image_loads_cxx_shared_library(ctx.plan, mcpp::build::LinkUnit::TestBinary, false)};
        if (auto role = dist::runtime_split(contracts, format, own)) {
            std::string libraries;
            for (auto const& lu : ctx.plan.linkUnits) {
                if (lu.kind != mcpp::build::LinkUnit::SharedLibrary) continue;
                if (!ctx.plan.builtRuntime.present() && !mcpp::build::link_unit_holds_cxx(ctx.plan, lu)) continue;
                libraries += (libraries.empty() ? "'" : ", '") + lu.targetName + "'";
            }
            if (ctx.plan.builtRuntime.carriedUse)
                for (auto const& image : ctx.plan.carriedImages)
                    libraries += (libraries.empty() ? "'" : ", '") + image.filename().string() + "'";
            const bool tests = *role == dist::Role::Test;
            refusal::record(refusal::Code::ProgramCxxRuntimeSplit);
            return std::unexpected(std::format(
                "this build's {} state a self-contained C++ runtime and load the C++ "
                "shared library {}, which is linked against the {} C++ runtime.\n"
                "       The process would hold two C++ runtimes: the program exports the "
                "runtime symbols the\n"
                "       library references, the library binds some of them there and keeps "
                "the rest, and the two\n"
                "       halves disagree about shared state (measured: a string formatted in "
                "the library aborts\n"
                "       with std::bad_cast).\n"
                "       Remove the self-contained statement for {} (the `{}` value of "
                "[build] cxx_runtime), and\n"
                "       they take the shared library's contract, or give the shared library "
                "a private copy of the\n"
                "       runtime:\n"
                "\n"
                "           [build]\n"
                "           cxx_runtime = {{ shared = \"self-contained\" }}",
                tests ? "tests" : "programs",
                libraries.empty() ? std::string("'(unnamed)'") : libraries,
                dist::to_string(contracts.shared),
                tests ? "tests" : "programs", tests ? "tests" : "default"));
        }

        // MACH-O: EVERY IMAGE CARRIES ITS OWN HIDDEN libc++ (#646 F2).
        //
        // The Mach-O default is self-contained for every role, and each image
        // embeds the payload's `libc++.a` through `-load_hidden`, so the type
        // information of a standard library class exists once per image and libc++
        // compares it by address. Measured on macos-15 for this release: with the
        // default, a `std::runtime_error` thrown in a dylib is NOT caught by its
        // class in the program and two `std::error_code` categories compare
        // unequal; with `cxx_runtime = "host-coupled"` for every role, both hold.
        // The default is not changed here, because it is what every macOS build
        // ships today and changing it is its own record; a build that would meet
        // the split is told, once, what it is and how to avoid it.
        if (format == dist::Format::MachO && (load.program || load.tests)
            && contracts.shared == dist::Contract::SelfContained) {
            std::string libraries;
            for (auto const& lu : ctx.plan.linkUnits) {
                if (lu.kind != mcpp::build::LinkUnit::SharedLibrary) continue;
                if (!mcpp::build::link_unit_holds_cxx(ctx.plan, lu)) continue;
                libraries += (libraries.empty() ? "'" : ", '") + lu.targetName + "'";
            }
            mcpp::diag::degraded("build/cxx-runtime-identity",
                std::format("this build's program and the C++ shared library {} each "
                            "carry a private copy of the C++ runtime",
                            libraries.empty() ? std::string("'(unnamed)'") : libraries),
                "on Mach-O every image embeds the payload's libc++ with hidden "
                "visibility, so the type information of a standard library class exists "
                "once per image: measured on macOS, an exception of such a class thrown "
                "in the library is not caught by that class in the program, and two "
                "error categories compare unequal",
                "keep exceptions and error categories of the standard library within one "
                "image; [build] cxx_runtime = \"host-coupled\" makes one runtime for the "
                "process, but compiles against the toolchain's libc++ headers and links "
                "the system's libc++, which lacks what is newer (docs/20)");
        }

        // F1. A static package that several images reach. Refused where the
        // build cannot work (Mach-O and PE resolve every reference at link
        // time; Android's Java host loads an application's shared library
        // before anything that could supply the package), reported on other
        // ELF rows, where the library binds to the program's copy at run time
        // as it always has.
        if (!ctx.plan.staticPlacementConflicts.empty()) {
            const bool applicationRow = std::ranges::any_of(ctx.plan.linkUnits,
                [](auto const& lu) {
                    return lu.kind == mcpp::build::LinkUnit::SharedLibrary
                        && !lu.dependencyOwned && lu.entryMain.has_value();
                });
            const bool refuse = format == dist::Format::MachO
                             || format == dist::Format::Pe || applicationRow;
            std::string listing;
            for (auto const& c : ctx.plan.staticPlacementConflicts) {
                std::string reachers;
                if (c.program) reachers = "the program";
                for (auto const& image : c.images)
                    reachers += (reachers.empty() ? "'" : ", '") + image + "'";
                listing += std::format("       '{}' is reached by {}\n", c.package, reachers);
            }
            const std::string first = ctx.plan.staticPlacementConflicts.front().package;
            const std::string remedy = std::format(
                "       Link the package shared, so that every image loads one copy: on its "
                "edge in [dependencies],\n"
                "\n"
                "           {} = {{ ..., linkage = \"shared\" }}\n"
                "\n"
                "       or as the package's own default, in its manifest:\n"
                "\n"
                "           [targets.<name>]\n"
                "           linkage = \"shared\"", first);
            if (refuse) {
                refusal::record(refusal::Code::StaticPackageInTwoImages);
                return std::unexpected(std::format(
                    "a static package is linked into more than one image of this build, "
                    "and on this target\n"
                    "       an image cannot use another image's copy:\n{}{}",
                    listing, remedy));
            }
            mcpp::diag::degraded("build/static-placement",
                std::format("a static package is reachable from more than one image of "
                            "this build and is linked into the program only:\n{}",
                            listing),
                "the shared libraries bind to the program's copy at run time, which only "
                "an ELF process whose program links the package can do; the same graph "
                "is refused on Mach-O, PE and the Android application row",
                std::format("give the package the shared form, e.g. {} = {{ ..., linkage "
                            "= \"shared\" }}", first));
        }
    }
    return {};
}

static void step13_graph_and_schedule(PrepareState& state, BuildContext& ctx) {
    // The module graph outlives the plan for one consumer: `mcpp pack`, which
    // has to know which units are INTERFACE (published as source) and which
    // are implementation (published only as an object). The plan flattens that
    // away — a CompileUnit records what to compile, not what it provides — so
    // the packer would otherwise have to scan the tree a second time and could
    // then disagree with the build about what the package even contains.
    ctx.graph       = std::move(state.scan.graph);
    // mcpp#407. Both callers that produce a non-plain graph arrive here the
    // same way: dev-dependencies enabled, synthetic test targets appended. The
    // resulting `default` line names the test binaries and omits the package's
    // own target, and the output directory is shared with plain builds because
    // the fingerprint covers neither input. Stamping it on the plan is what
    // lets the graph say so about itself.
    ctx.sharedExactPins = state.sharedExactPins;
    if (auto it = state.buildProgramBinaries.find(0); it != state.buildProgramBinaries.end())
        ctx.rootProgramReads = it->second.reads;
    // A library package may build the root in another form than a plain build
    // does, and under another name, in the same directory, so its graph is not
    // replayed either.
    ctx.plan.graphShape = (state.includeDevDeps || !state.extraTargets.empty()
                           || !state.memberTargets.empty() || state.overrides.library_package)
        ? mcpp::build::GraphShape::WithTests
        : mcpp::build::GraphShape::Normal;
    // The device variant an override chose is stamped for the same reason: the
    // fast path runs without overrides, so a graph written under one must not
    // be the graph it replays.
    ctx.plan.accelOverridden = !state.overrides.accel.empty();

    // THE MACHINE'S JOB DEFAULT, resolved unconditionally and never fatally.
    //
    // `get_cfg` is lazy, so by this point the config may or may not have been
    // loaded -- a project with no dependencies can reach here without touching
    // it. Asking for it here rather than reading whatever `cfg_opt` happens to
    // hold is the point: otherwise the same project would honour
    // `[build] default_jobs` or ignore it depending on whether it has
    // dependencies, which is an answer that depends on an unrelated axis.
    //
    // A failure is discarded. This value is a concurrency hint, and a build
    // must not fail because the machine's preferred job count could not be
    // read; every other consumer of the config already reports its own
    // failures with a diagnostic that fits what it needed the config FOR.
    // `requireBootstrap=false` because nothing here needs the bootstrap
    // toolchain.
    int globalDefaultJobs = 0;
    std::string machineMemoryThreshold;
    if (auto c = state.get_cfg(/*requireBootstrap=*/false)) {
        globalDefaultJobs = static_cast<int>((*c)->defaultJobs);
        machineMemoryThreshold = (*c)->memoryThreshold;
    }
    ctx.globalDefaultJobs = globalDefaultJobs;
    if (ctx.cacheMode == CacheMode::Global) {
        ctx.plan.unitCacheDir = mcpp::home::cache_root() / "unit";
        ctx.plan.immutableRoots = state.storeRoots;
        for (auto const& p : state.storePayloads)
            if (p.revision > 0)
                ctx.plan.payloadRevisions.emplace_back(p.ofToolchain ? std::filesystem::path{} : p.dir,
                                                       p.name() + revision_suffix(p.revision));
    }
    ctx.plan.memoryThreshold = mcpp::build::schedule::resolve_memory_threshold(
        ctx.manifest, machineMemoryThreshold, [](std::string_view bad) {
            mcpp::diag::warning("build", std::format(
                "ignoring invalid memory threshold '{}' (expected a size such as \"2GiB\" or bytes); "
                "the next of the environment, the manifest, the machine and the engine's 1 GiB holds", bad));
        });
    ctx.intent = state.overrides.intent;

    // Resolve the module-edge schedule ONCE, here, where both the toolchain and
    // the manifest are in hand. The backend writes the graph in this shape, the
    // graph records the tag, and `mcpp build --verbose` prints the reason — all
    // three read this, none of them re-derives it.
    {
        const auto capacity = mcpp::build::capacity::host_capacity();
        const int statedJobs = mcpp::build::schedule::resolve_jobs(*state.m, [](std::string_view bad) {
            mcpp::diag::warning("build", std::format(
                "ignoring invalid job count '{}' (expected a positive number or 'auto')", bad));
        }, globalDefaultJobs);
        const auto machineBudget = mcpp::build::capacity::budget(capacity);
        const int machineJobs = machineBudget.jobs;
        // THE MEMORY NOT KNOWN bounds nothing (capacity.cppm): compilers start without
        // waiting for it, and the default count is the processors'. Said, since the two
        // bounds a machine short of memory relies on are gone; a stated count and a
        // threshold of 0 state that neither is wanted.
        if (mcpp::build::capacity::memory_unknown_matters(capacity, statedJobs, ctx.plan.memoryThreshold))
            mcpp::diag::degraded("build/memory",
                std::format("the memory available is not known here: compilers start without waiting "
                            "for it, and the default job count is the processors' ({})", machineJobs),
                "a machine short of memory for that many compilers pages instead of running fewer",
                "state the job count (--jobs, [build] jobs) and [build] memory_threshold = \"0\"");
        const auto decision = mcpp::build::schedule::decide(
            ctx.plan.toolchain,
            // Warned HERE and not at the fingerprint call above, which reads the
            // same switch a few hundred lines earlier: both get the normalised
            // value, only one of them says anything, so a typo produces exactly
            // one warning rather than two identical ones.
            mcpp::build::schedule::requested_switch(*state.m, [](std::string_view bad) {
                mcpp::diag::warning("build", std::format(
                    "ignoring invalid bmi_schedule '{}' (expected \"auto\", \"on\" or \"off\")", bad));
            }),
            statedJobs,
            // What this machine would pick if asked. Impure, so it is resolved
            // here and handed to the pure `decide`. When the user gave no job
            // count it is the compiler executor's cap under every strategy
            // (2026.11.7.1), so a budget of one runs one compiler at a time.
            machineJobs);
        ctx.plan.scheduleTag         = std::string(mcpp::build::schedule::to_string(decision.strategy));
        ctx.plan.scheduleNinjaJobs   = decision.ninjaJobs;
        ctx.plan.scheduleCompilerCap = decision.compilerCap;
        mcpp::log::verbose("build", std::format("schedule: {} — {}",
                                                ctx.plan.scheduleTag, decision.reason));
        // WHERE THE COUNT COMES FROM (design 2026-12-21 §5.1): the facts the budget read,
        // the bound among them, and the compilers that run at once. The facts are what this
        // program is allowed (its processors, its control groups' limits), the same in the
        // native engine and its ok image.
        {
            namespace cap = mcpp::build::capacity;
            constexpr double GiB = 1024.0 * 1024.0 * 1024.0;
            const std::string memory = cap::memory_known(capacity)
                ? std::format("{:.1f} GiB available of {:.1f} GiB", capacity.availableBytes / GiB,
                              capacity.totalBytes / GiB)
                : std::string("the memory not known");
            const std::string_view bound = machineBudget.bound == cap::Bound::memory ? "the memory"
                                         : machineBudget.bound == cap::Bound::ceiling ? "the ceiling"
                                         : "the processors";
            mcpp::log::verbose("build", std::format(
                "machine: {} processors{}, {}; budget {} (bound by {}); compilers at once {}{}",
                capacity.heterogeneous ? capacity.physicalCores : capacity.logicalCores,
                capacity.heterogeneous ? " (physical cores)" : "", memory, machineJobs, bound,
                ctx.plan.scheduleCompilerCap, statedJobs > 0 ? " (the stated job count)" : ""));
        }

    }
    // THE ARTIFACT'S RUNTIME: the stated base's, when one re-derived it
    // (design 2026-10-23 §4.6), else the binding the compiler runs on.
    auto artifactRuntime = state.targetRuntimeBinding
        ? *state.targetRuntimeBinding : state.runtimeBindingSnapshot;
    // THE ENVIRONMENT A PAYLOAD WAS INSTALLED INTO IS WHERE ITS RUN-TIME
    // DEPENDENCIES ARE (mcpp#1081). A package of the project's own index is
    // installed through the project's environment, and so is what it needs at
    // run time (`deps.runtime`); the machine's view does not have them. That
    // environment's library view follows the machine's on the search the link
    // writes and the validation reads, which are one list. Measured: a
    // redirected `compat` index's `libGL.so.1` was installed under the project
    // and reported unreachable 72 times, while the same descriptors from the
    // published index built clean.
    if (state.projectEnvironmentInstalled && !artifactRuntime.searchDirs.empty()) {
        const auto& layout = mcpp::provider::layout();
        std::error_code ec;
        for (auto const& held : state.projectIndexReadRoots())
            for (auto const& environment : layout.environments(layout.project_home(held)))
                for (auto const* lib : {"lib64", "lib"})
                    if (const auto dir = (environment / lib).lexically_normal();
                        std::filesystem::is_directory(dir, ec)
                        && std::ranges::find(artifactRuntime.searchDirs, dir) == artifactRuntime.searchDirs.end())
                        artifactRuntime.searchDirs.push_back(dir);
    }
    ctx.plan.runtimeBinding = artifactRuntime;
    mcpp::build::merge_runtime_binding_contract(ctx.plan, artifactRuntime);
    // The project's copy of the compile database, where its manifest (or the
    // machine's default) says; none otherwise, and then `${mcpp.compile_db}`
    // names the configuration's own (design 2026-10-26 D14).
    {
        std::string machineDefault;
        if (auto c = state.get_cfg(/*requireBootstrap=*/false)) machineDefault = (*c)->compileCommands;
        const auto rel = resolve_compile_commands(*state.m, machineDefault);
        ctx.plan.rootCompileDb = rel;
        if (rel.empty()) {
            ctx.plan.compileDbPath = ctx.outputDir / "compile_commands.json";
            ctx.plan.publishRootCompileDb = false;
        } else {
            ctx.plan.compileDbPath = (state.workRoot / rel).lexically_normal();
        }
    }
    // GCC: a clean `*link:` for this build, so the payload's specs cannot
    // inject other homes' rpath entries into the artifact. AFTER the plan is
    // moved in — an earlier assignment was silently overwritten by that move,
    // which produced a generated file that nothing ever passed to the driver.
    // Generated here rather than in compute_flags, which runs twice per build.
    // A link input only: a plan that builds nothing (`PrepareIntent::Describe`) neither reads
    // it nor runs the driver to produce it, and its compile arguments are the
    // same without it.
    if (state.tc->compiler == mcpp::toolchain::CompilerId::GCC && !state.overrides.describes())
        ctx.plan.gccCleanSpecs = mcpp::toolchain::write_clean_link_specs(
            state.tc->binaryPath, ctx.outputDir);
    // THE WAY BACK FROM A TRIMMED PATH (design 2026-10-23 §15.3): a debugger
    // loads these and finds the sources the debug information names by
    // `<name>@<version>/…`. Written with the build that produced them, and
    // only when there is debug information for them to serve.
    if (!ctx.plan.trimMap.empty() && state.m->buildConfig.debug && !state.overrides.describes()) {
        std::error_code ec;
        std::filesystem::create_directories(ctx.outputDir, ec);
        std::ofstream gdb(ctx.outputDir / "source-map.gdbinit", std::ios::binary | std::ios::trunc);
        std::ofstream lldb(ctx.outputDir / "source-map.lldbinit", std::ios::binary | std::ios::trunc);
        gdb << "# mcpp trim_paths: the trimmed source paths, mapped back. `source <this file>`\n";
        lldb << "# mcpp trim_paths: the trimmed source paths, mapped back. `command source <this file>`\n";
        for (auto it = ctx.plan.trimMap.rbegin(); it != ctx.plan.trimMap.rend(); ++it) {
            gdb  << std::format("set substitute-path {} {}\n", it->second, it->first.generic_string());
            lldb << std::format("settings append target.source-map {} \"{}\"\n", it->second,
                                it->first.generic_string());
        }
    }
}

static std::expected<void, std::string> step13_build_graph_actions(PrepareState& state, BuildContext& ctx) {
    // ── Declared build-graph nodes → the plan ───────────────────────────────
    //
    // Collected here rather than inside make_plan because the engine-variable
    // vocabulary an action may reference includes values that only exist once
    // the plan does (outputDir is fingerprint-derived; a target's file name is
    // a link unit's output).
    //
    // The vocabulary is CLOSED on purpose. An action's command is an argv, not
    // a shell string, and the only interpolations are these four — which is
    // what makes an action portable (Windows has no shell to assume) and
    // cacheable (nothing can smuggle in ambient state).
    {
        // An engine variable that resolves to nothing must be an ERROR, not an
        // empty string: `${mcpp.target_file:tpyo}` would otherwise silently
        // become an edge with a blank path, and ninja reports that far away
        // from the typo that caused it.
        std::set<std::string> unresolvedTargets;
        // Names several members define, used by a package acting for none of
        // them (`resolve_target_file`): refused, never resolved by member order.
        std::map<std::string, std::vector<std::string>> ambiguousTargets;
        std::set<std::string> unresolvedArtifacts;
        // `${mcpp.stage_dir}` used where there is no staged tree, and used by an
        // action whose role runs before the link. Both are refusals rather than
        // empty expansions: an empty path is a token the command still accepts,
        // and the tool then reads the build directory root -- which exists, so
        // the mistake produces a plausible artifact instead of a diagnostic.
        // Section 2 of the design record measured that shape: a valid, empty,
        // 52 KB installer with nothing said about it.
        std::set<std::string> stageDirNoPass, stageDirWrongRole;
        // Carried from the stage of the package that declared the action, so the
        // refusal below can say WHY there is no tree, which is a different
        // sentence from "you are not packaging".
        std::string stageDirWhy;
        // A package several packed members reach has no stage of its own; its
        // refusal names the package and those members.
        std::string stageDirShared;
        // WHETHER *THIS* ACTION REFERENCED THE STAGED TREE, and deliberately a
        // flag rather than a set keyed on the action's id: an id is unique
        // within the package that declared it and nothing more, so two packages
        // may each submit a `dist` action called `package`. A set would then
        // hand one package's implicit dependency to the other's edge -- the
        // shape where a predicate is right and the object is wrong, which does
        // not fail, it answers about something else.
        //
        // The diagnostic sets below stay keyed by id because a diagnostic
        // NAMES ids and a collision there costs a duplicate line, not a wrong
        // edge.
        bool thisActionUsesStageDir = false;
        // `${mcpp.objects:<name>}` / `${mcpp.objects_rsp:<name>}` (design
        // 2026-11-19 §8.2): the link units whose object lists THIS action
        // reads, by their build-dir-relative output; the backend writes the
        // lists and makes them and their objects inputs of the action.
        std::vector<std::string> thisActionObjects;
        // The token used by an action whose role runs before or inside the
        // compile and link the list is drawn from.
        std::set<std::string> objectsWrongRole;
        // Where the declaring package's binaries land: `bin/`, or in a
        // workspace plan the product directory of the member that declared
        // the action (§15 of the 2026-09-29 workspace design). Set per
        // package by `collect`.
        std::filesystem::path binDir = ctx.plan.outputDir / "bin";
        // The stage of the package being collected, as `collect` sets it: that of
        // the member it acts for (`PrepareState::packStageOf`), or why it has none.
        const BuildOverrides::PackStage* stage = nullptr;
        std::string actingMember;   // the member the package acts for (actingMemberOf)
        std::string stageShared;
        bool stagePass = false;
        auto substitute = [&](std::string s, const char* actionId,
                              mcpp::manifest::BuildAction::Role role) {
            auto rep = [&](std::string_view what, const std::string& with) {
                for (std::size_t p; (p = s.find(what)) != std::string::npos; )
                    s.replace(p, what.size(), with);
            };
            // EVERY `${mcpp.*}` PATH TOKEN IS SPELLED GENERICALLY -- `\`-free on
            // Windows too (mcpp#393). A token is spliced into text the build
            // program wrote, and that text writes its own separators as `/`
            // (`${mcpp.out_dir}/gen/x.cppm`); a native `C:\…` prefix beside
            // that `/` is a mixed spelling, and the command line carries it to
            // the tool as one string. Generic is also the spelling the engines
            // around us already use: `escape_ninja_path` spells every ninja node
            // name and every tool path this way (the compiler, `ar`, `mcpp`
            // itself), and `${mcpp.target_file:}` below always has. POSIX output
            // is byte-identical.
            rep("${mcpp.out_dir}",    ctx.plan.outputDir.generic_string());
            rep("${mcpp.bin_dir}",    binDir.generic_string());
            rep("${mcpp.compile_db}", ctx.plan.compileDbPath.generic_string());
            // The build's contract (design 2026-10-29 §8.1), beside the
            // configuration's compile database; see `write_build_contract`.
            rep("${mcpp.contract}",   (ctx.plan.outputDir / "mcpp-contract.json").generic_string());
            // The engine, absolute (2026.9.13.1+): the build directory's link to
            // it (mcpp.build.graph_engine); as a whole argument of an ok image's
            // engine, its runner and image (design 2026-12-21 D10, below). An action
            // whose command is an argv with no shell has no portable way to
            // copy, touch or compare a file, and the engine is the one
            // program present wherever a build runs -- the reason a `check`
            // is wrapped with `mcpp __action-stamp` (ninja_backend.cppm). This
            // token lets a build program say the same thing: `${mcpp.self}
            // stage --verify content --output <dst> <src>` is the copy every
            // `stage_file` edge already performs. The same caveat as the
            // wrapper's: a version change regenerates build.ninja, and a
            // binary moved under an unchanged version leaves a stale path,
            // exactly as it would for the compiler.
            rep("${mcpp.self}",       mcpp::build::graph_engine::link(ctx.plan.outputDir,
                                          mcpp::build::cache_key::kCacheEpoch).generic_string());
            // ABSOLUTE, unlike `${mcpp.target_file:}` and for the same reason
            // stated the other way round: the staged tree lives outside the
            // build directory and no ninja edge produces it, so there is no
            // edge-declared spelling to agree with. `${mcpp.out_dir}` above is
            // absolute on the same grounds.
            if (s.find("${mcpp.stage_dir}") != std::string::npos) {
                if (!stagePass) {
                    stageDirNoPass.insert(actionId);
                    stageDirWhy = stage ? stage->reason : std::string{};
                    if (!stageShared.empty()) stageDirShared = stageShared;
                } else if (role != mcpp::manifest::BuildAction::Role::Artifact) {
                    stageDirWrongRole.insert(actionId);
                } else {
                    thisActionUsesStageDir = true;
                }
                rep("${mcpp.stage_dir}", stage ? stage->dir.generic_string() : std::string{});
            }
            constexpr std::string_view kTf = "${mcpp.target_file:";
            for (std::size_t p; (p = s.find(kTf)) != std::string::npos; ) {
                auto close = s.find('}', p);
                if (close == std::string::npos) break;
                auto name = s.substr(p + kTf.size(), close - p - kTf.size());
                // The link unit's BUILD-DIR-RELATIVE output, not an absolute
                // path. ninja identifies a file by the string an edge declares,
                // and the link edge declares `bin/app`; an absolute reference
                // to the same bytes is a DIFFERENT node, which ninja reports as
                // "missing and no known rule to make it". Commands run with
                // cwd = the build dir, so the relative form is also what the
                // tool being invoked should receive.
                auto answer = mcpp::build::resolve_target_file(ctx.plan, name, actingMember);
                if (answer.output.empty()) unresolvedTargets.insert(name);
                else if (!answer.members.empty()) ambiguousTargets[name] = answer.members;
                s.replace(p, close - p + 1, answer.output);
            }
            // A link unit's objects (design 2026-11-19 §8.2), read only by a
            // role that runs after the link it is drawn from.
            if (mcpp::build::substitute_objects_tokens(ctx.plan, s, actingMember, thisActionObjects,
                                                      unresolvedTargets, ambiguousTargets)
                && role != mcpp::manifest::BuildAction::Role::Artifact
                && role != mcpp::manifest::BuildAction::Role::Check)
                objectsWrongRole.insert(actionId);
            // `${mcpp.artifact:<package>/<target>}` (mcpp#711): a dependency's
            // program that an edge requested with `artifacts = [...]`, spelled
            // like `${mcpp.target_file:}` -- the link unit's build-dir-relative
            // output -- for the same reason. `<package>` is the dependency's
            // name with or without its namespace.
            constexpr std::string_view kArt = "${mcpp.artifact:";
            for (std::size_t p; (p = s.find(kArt)) != std::string::npos; ) {
                auto close = s.find('}', p);
                if (close == std::string::npos) break;
                const auto ref = s.substr(p + kArt.size(), close - p - kArt.size());
                const auto slash = ref.rfind('/');
                std::string resolved;
                if (slash != std::string::npos) {
                    const auto pkgName = ref.substr(0, slash);
                    const auto target  = ref.substr(slash + 1);
                    for (auto const& lu : ctx.plan.linkUnits) {
                        if (lu.artifactOf.empty() || lu.targetName != target) continue;
                        const auto dot = lu.artifactOf.rfind('.');
                        const auto shortName = dot == std::string::npos
                            ? lu.artifactOf : lu.artifactOf.substr(dot + 1);
                        if (lu.artifactOf == pkgName || shortName == pkgName)
                            resolved = lu.output.generic_string();
                    }
                }
                if (resolved.empty()) unresolvedArtifacts.insert(ref);
                s.replace(p, close - p + 1, resolved);
            }
            return s;
        };
        auto collect = [&](const mcpp::manifest::Manifest& mm, std::size_t packageIndex) {
            // The declaring package, recorded here because this is the only
            // place that knows it: the build program emitted the action, and a
            // program has no idea which package the engine loaded it for.
            // mcpp#534's ordering edge is scoped to this name.
            auto owner = mcpp::build::qualified_package_name(mm);
            stage = state.packStageOf(packageIndex);
            actingMember = state.actingMemberOf(packageIndex);
            stagePass = stage && !stage->dir.empty();
            stageShared = stage || state.overrides.pack_stages.empty()
                ? std::string{} : state.packSharedWhy(packageIndex);
            binDir = ctx.plan.outputDir / "bin";
            for (auto const& g : ctx.plan.linkGroups)
                if (!g.linkOnly && g.member == owner) binDir = ctx.plan.outputDir / g.productDir;
            for (auto a : mm.buildConfig.actions) {
                thisActionUsesStageDir = false;
                thisActionObjects.clear();
                const auto sub = [&](std::string v) {
                    return substitute(std::move(v), a.id.c_str(), a.role);
                };
                for (auto& x : a.inputs)  x = sub(x);
                for (auto& x : a.outputs) x = sub(x);
                // `${mcpp.self}` as a whole argument is the words that start the engine:
                // where it is an ok image, its runner and the image (design 2026-12-21 D10).
                {
                    const auto engine = mcpp::build::graph_engine::words(mcpp::build::graph_engine::link(
                        ctx.plan.outputDir, mcpp::build::cache_key::kCacheEpoch));
                    std::vector<std::string> command;
                    for (auto& x : a.command) {
                        if (x != "${mcpp.self}" || engine.size() < 2) { command.push_back(sub(std::move(x))); continue; }
                        for (auto const& w : engine) command.push_back(w.generic_string());
                    }
                    a.command = std::move(command);
                }
                // Same closed vocabulary as outputs — a depfile commonly
                // wants to live at `${mcpp.out_dir}/<name>.d`, beside the
                // output it describes, and `prepare_actions` above
                // deliberately left a `${mcpp.` depfile untouched for
                // exactly this phase to resolve.
                if (!a.depfile.empty()) a.depfile = sub(a.depfile);
                // The same vocabulary for the command's environment and
                // directory (mcpp#708): `OUT=${mcpp.out_dir}/gen` is the value
                // an environment-configured generator most often wants.
                for (auto& x : a.env) x = sub(x);
                if (!a.cwd.empty()) a.cwd = sub(a.cwd);
                if (!a.origin.empty()) a.origin = sub(a.origin);
                // THE DEPENDENCY IS IMPLIED BY THE USE, so a member author
                // cannot forget it. Without this the edge is dirty only when a
                // link output changes, and a staged set that grew a dependency's
                // shared library while the program's own bytes did not would
                // leave the previous distributable in place, reported as
                // up to date.
                if (thisActionUsesStageDir) {
                    a.consumesStageDir = true;
                    a.inputs.push_back(
                        mcpp::pack::stage_manifest_path(stage->dir).string());
                }
                a.objectsOf = thisActionObjects;
                a.packageName = owner;
                ctx.plan.actions.push_back(std::move(a));
            }
            // Every package's declaration, on every pass. Sorted and de-duplicated
            // below so the refusal's list reads the same whatever order resolution
            // walked the graph in.
            // ...and who declared each, which a pack over several members reads
            // to tell which member a format is provided for.
            for (auto const& f : mm.buildConfig.packFormats) {
                ctx.plan.providedPackFormats.push_back(f);
                auto& who = ctx.packFormatProviders[f];
                if (std::ranges::find(who, owner) == who.end()) who.push_back(owner);
            }
            // The program each provider assembles from, and what it said
            // (N30): read by `mcpp pack` for the format's providers only.
            if (!mm.buildConfig.packFormats.empty()) {
                if (!mm.buildConfig.packPrograms.empty())
                    ctx.packPrograms[owner] = mm.buildConfig.packPrograms;
                if (!mm.buildConfig.statedReasons.empty())
                    ctx.packReasons[owner] = mm.buildConfig.statedReasons;
            }
        };
        collect(*state.m, 0);
        for (std::size_t i = 1; i < state.packages.size(); ++i)
            collect(state.packages[i].manifest, i);
        std::ranges::sort(ctx.plan.providedPackFormats);
        ctx.plan.providedPackFormats.erase(
            std::ranges::unique(ctx.plan.providedPackFormats).begin(),
            ctx.plan.providedPackFormats.end());
        ctx.plan.packFormat = state.overrides.pack_format;
        if (auto refused = mcpp::build::refuse_action_roles(
                {stageDirNoPass, stageDirWrongRole, objectsWrongRole, stageDirWhy, stageDirShared});
            !refused)
            return std::unexpected(refused.error());
        if (auto refused = mcpp::build::refuse_unresolved_references(
                ctx.plan, unresolvedTargets, ambiguousTargets, unresolvedArtifacts);
            !refused)
            return std::unexpected(refused.error());

        // role = "object": the outputs are LINK inputs, so attach them to the
        // link units that should receive them.
        //
        // The strings are pushed VERBATIM. ninja identifies a file by the string
        // an edge declares, and the action edge declares whatever
        // prepare_actions produced (an absolute path); handing the link edge a
        // prettier relative spelling of the same bytes creates a second node and
        // "missing and no known rule to make it" — the same trap
        // ${mcpp.target_file:} documents just above.
        std::set<std::string> unknownObjectTargets;
        for (auto const& a : ctx.plan.actions) {
            if (a.role != mcpp::manifest::BuildAction::Role::Object) continue;

            // Validate EVERY named target, not just the case where none of them
            // matched. Gating the check on "nothing attached" meant
            // `.target("app").target("aap")` attached to `app` and dropped the
            // typo without a word — while both the type comment and the docs
            // promise an unknown name is an error. A per-name check is also the
            // only one that scales: the failure it catches is a target that
            // exists in one configuration and not another.
            for (auto const& t : a.targets) {
                bool known = false;
                for (auto const& lu : ctx.plan.linkUnits)
                    if (lu.targetName == t) { known = true; break; }
                if (!known) unknownObjectTargets.insert(t);
            }

            bool attached = false;
            for (auto& lu : ctx.plan.linkUnits) {
                // Empty targets = every LINKED IMAGE, and a test binary is one.
                // Excluding it made `mcpp build` succeed while `mcpp test` died
                // with `undefined symbol` on the very symbol the action exists
                // to provide — the library code under test links the same
                // objects, so a blob/`.def`/pre-built `.o` has to reach it too.
                // Naming the test target instead is not a workaround: test link
                // units are DISCOVERED from tests/*.cpp, so their names are not
                // in mcpp.toml and a build.mcpp that spells one stops building
                // under plain `mcpp build`, where that unit does not exist.
                // (`[resources]` makes the opposite call on purpose: an icon
                // belongs to what ships, not to a test runner.)
                //
                // A STATIC LIBRARY IS ONE OF THEM, and leaving it out was
                // the whole of what C-6 needed. A package whose device code is
                // its point -- ggml's CUDA backend is 305 `.cu` files behind a
                // `kind = "lib"` target -- emitted its actions, watched every
                // one of them be dropped with a warning, and produced an
                // archive with no device code in it. The archive rule already
                // consumes `lu.objects`, so the objects an action produced
                // belong there for exactly the reason a compiled `.cpp`'s do:
                // the target's content is what it was told to contain.
                //
                // AND NOT A DEPENDENCY'S IMAGE. "Every linked image" means
                // every image THIS PACKAGE produces; a `kind = "shared"`
                // dependency contributes a link unit to this plan and is not
                // one of them. Without the qualifier the SYCL example's device
                // island was linked into `compat:opencl`'s ICD loader as well
                // -- a C library carrying `saxpy_device` -- and the process
                // held two copies of it. An action that means to reach a
                // dependency's target cannot: it is not this package's to
                // fill, and naming it explicitly already fails as unknown.
                const bool image = !lu.dependencyOwned
                               && (lu.kind == mcpp::build::LinkUnit::Binary
                                || lu.kind == mcpp::build::LinkUnit::SharedLibrary
                                || lu.kind == mcpp::build::LinkUnit::StaticLibrary
                                || lu.kind == mcpp::build::LinkUnit::TestBinary);
                const bool wanted = a.targets.empty()
                    ? image
                    : std::find(a.targets.begin(), a.targets.end(),
                                lu.targetName) != a.targets.end();
                if (!wanted) continue;
                for (auto const& o : a.outputs) lu.objects.emplace_back(o);
                attached = true;
            }

            // No consumer at all. The edge is excluded from `actionDefaults`
            // (its outputs are supposed to be reachable through a link edge), so
            // this is not "builds but unused" — the command never runs and the
            // build says nothing. Same shape, and same diagnostic, as
            // `resources/no-image`.
            if (!attached && a.targets.empty()) {
                mcpp::diag::degraded("action/no-target", std::format(
                    "build.mcpp action '{}' has role = \"object\" but this build "
                    "produces no target to put its outputs into",
                    a.id.empty() ? "<unnamed>" : a.id),
                    "the action never runs and its outputs are never produced",
                    "add a [targets.<name>] — a bin, a lib, a shared lib or a "
                    "test all take one — or name the targets explicitly with "
                    ".target(\"…\")");
            }
        }
        if (!unknownObjectTargets.empty()) {
            std::string bad, known;
            for (auto const& n : unknownObjectTargets) bad += (bad.empty() ? "" : ", ") + n;
            for (auto const& lu : ctx.plan.linkUnits)
                known += (known.empty() ? "" : ", ") + lu.targetName;
            return std::unexpected(std::format(
                "build.mcpp action with role = \"object\" names unknown "
                "target(s): {}\n"
                "  targets in this build: [{}]\n"
                "  (a target gated by required_features is absent unless those "
                "features are active; test binaries exist only under `mcpp "
                "test`, so name none and the outputs reach every target "
                "including them)",
                bad, known.empty() ? std::string("none") : known));
        }
    }
    ctx.plan.stdCompatBmiPath = state.stdCompatBmiPath;
    ctx.plan.stdCompatObjectPath = state.stdCompatObjectPath;
    return {};
}

static std::expected<void, std::string> step13_assembly_units(PrepareState& state, BuildContext& ctx) {
    // THE PLATFORM, FINISHED (SPEC-013): the statement every reader uses,
    // with the build programs' directives in it, its flags evaluated for the
    // target, and the programs its link and seal run located. After `make
    // plan`, which builds the plan this belongs to.
    if (auto r = step13_finish_platform(state, ctx); !r) return std::unexpected(r.error());
    // The dependency scan's program, where one answers the toolchain's `scan-deps` role
    // (stated, else clang-scan-deps beside clang): the program driver of the P1689 backend
    // (design 2026-12-21 D5). A stated program that is not there leaves the static path.
    if (auto sd = mcpp::toolchain::clang::scan_program(*state.tc).program) ctx.plan.scanDepsPath = *sd;

    // ─── Assembly units: validate + resolve the assembler ─────────────
    // .S/.s ride the C driver (GAS) — the MSVC dialect has no such path.
    // .asm is NASM: x86-family only, and the binary is resolved LAZILY —
    // only when the plan actually contains .asm units — as a hard failure,
    // never a silent skip (a dropped .o surfaces as undefined references
    // much later; fail here with the real cause instead).
    {
        bool hasGas = false, hasNasm = false;
        for (auto& cu : ctx.plan.compileUnits) {
            if (cu.kind == mcpp::SourceKind::GasAsm)       hasGas = true;
            else if (cu.kind == mcpp::SourceKind::NasmAsm) hasNasm = true;
        }
        if (hasGas && mcpp::toolchain::dialect_for(*state.tc).id == "msvc") {
            return std::unexpected(std::string(
                "GAS assembly sources (.S/.s) are not supported by the MSVC "
                "toolchain; use NASM syntax (.asm) or a MinGW/LLVM toolchain, "
                "or `!`-exclude them in [build].sources"));
        }
        if (hasNasm) {
            auto trip = mcpp::toolchain::triple::parse(state.tc->targetTriple)
                            .value_or(mcpp::toolchain::triple::host_triple());
            auto fmt = trip.nasm_format();
            if (!fmt) {
                return std::unexpected(std::format(
                    "NASM sources (.asm) are x86-only, but the target is {}; "
                    "gate them off non-x86 targets (a feature, or a "
                    "`!`-exclude glob in [build].sources)", trip.str()));
            }
            ctx.plan.nasmFormat = *fmt;

            // #232: nasm used to go through a bespoke `ensure_nasm` path
            // whose `if (cfgNasm)` guard silently swallowed a `get_cfg()`
            // bootstrap failure (misreporting it as "no nasm"), and whose
            // install fallback never refreshed the package index and
            // downgraded a failed install to a warning. Surface the real
            // config error, then provision through the SAME synchronous
            // gate the compiler toolchain uses (index refresh before
            // install, blocking install, hard error on failure) — see the
            // toolchain resolution block above (~line 872-899).
            auto cfgNasm = state.get_cfg(true);
            if (!cfgNasm) return std::unexpected(cfgNasm.error());

            std::optional<std::filesystem::path> nasmBin =
                mcpp::provider::usable_nasm(*mcpp::provider::open(mcpp::config::make_xlings_env(**cfgNasm)));
            if (!nasmBin) {
                mcpp::fetcher::Fetcher nasmFetcher(**cfgNasm);
                mcpp::fetcher::InstallProgressHandler nasmProgress;
                auto nasmTarget = std::format("xim:nasm@{}",
                    mcpp::provider::kNasmVersion);
                auto payload = nasmFetcher.resolve_xpkg_path(
                    nasmTarget, mcpp::fetcher::PayloadIntent::Use, &nasmProgress);
                if (!payload) {
                    return std::unexpected(std::format(
                        "NASM sources (.asm) present but nasm provisioning "
                        "failed: {}", payload.error().message));
                }
                nasmBin = mcpp::provider::placed_nasm(*mcpp::provider::open(mcpp::config::make_xlings_env(**cfgNasm)));
            }
            if (!nasmBin) {
                return std::unexpected(std::string(
                    "NASM sources (.asm) present but no usable nasm (>= 2.16) "
                    "was found or installable; install one via `xlings install "
                    "nasm` or your system package manager"));
            }
            // A HOST TOOL THAT REACHES A BUILD IS NAMED THERE. The sandbox
            // copy is tried first (mcpp.xlings::find_usable_nasm), so this
            // fires only where that route could not serve: an offline machine
            // that already has an assembler. Saying nothing would leave two
            // machines assembling the same source with different tools and
            // no line in either build recording which.
            if (mcpp::provider::open(mcpp::config::make_xlings_env(**cfgNasm))->nasm_is_from_host(*nasmBin)) {
                mcpp::diag::degraded("build/nasm-from-host", std::format(
                    "the assembler for this build is the host's ('{}'), not "
                    "the one this engine pins", nasmBin->string()),
                    "two machines can assemble the same source with different "
                    "assemblers, and the build records only this line",
                    "run `xlings install nasm` so the pinned copy is used");
            }
            ctx.plan.nasmPath = *nasmBin;
        }
    }
    return {};
}


// `split_debuginfo = "unpacked"` (design 2026-10-31 §4.1 (b)): a unit
// compiled in this build directory keeps its debug information beside its
// object (`-gsplit-dwarf`), and the artifacts carry a skeleton that names it,
// so a closure's DWARF is no longer copied into every program and test. An
// index package's units are excluded: their objects enter the global cache and
// are staged by other projects, whose skeletons would name this build
// directory -- compilers apply no prefix map to the name of a `.dwo`. On ELF
// targets with a loader, ok images included; a freestanding image keeps it in
// band for the debuggers of its boards.
static void step13_split_debuginfo(PrepareState& state, BuildContext& ctx) {
    if (!state.m->buildConfig.splitDebuginfo || !state.tc) return;
    const auto t = mcpp::toolchain::triple::parse(state.tc->targetTriple);
    const auto target = t ? *t : mcpp::toolchain::triple::host_triple();
    if (target.object_format() != mcpp::toolchain::triple::ObjectFormat::Elf
        || target.is_freestanding())
        return;
    std::set<std::string> fromIndex;
    for (std::size_t i = 1; i < state.packages.size(); ++i)
        if (sources_named(state, i))
            fromIndex.insert(mcpp::build::qualified_package_name(state.packages[i].manifest));
    const auto split = mcpp::manifest::flag_element("-gsplit-dwarf");
    for (auto& cu : ctx.plan.compileUnits) {
        if (cu.servedFromCache || fromIndex.contains(cu.packageName)) continue;
        cu.packageCflags.push_back(split);
        cu.packageCxxflags.push_back(split);
    }
}

static std::expected<void, std::string> step13_runtime_provider_overrides(PrepareState& state, BuildContext& ctx) {
    // Apply [runtime.<capability>] provider = "<pkg>" overrides. Canonical
    // identity wins; the old short spelling is accepted only when it denotes
    // exactly one provider.  A same-short-name collision is never guessed.
    for (auto& [capKey, prov] : ctx.manifest.runtimeConfig.providerOverrides) {
        std::vector<mcpp::manifest::PackageId> candidates;
        for (auto const& entry : ctx.plan.runtimeProviders) {
            if (!entry.capability.starts_with(capKey)) continue;
            const auto withoutVersion = entry.provider.namespace_.empty()
                ? entry.provider.name
                : entry.provider.namespace_ + "." + entry.provider.name;
            if (entry.provider.canonical() == prov || withoutVersion == prov)
                candidates = {entry.provider};
        }
        if (candidates.empty()) {
            for (auto const& entry : ctx.plan.runtimeProviders) {
                if (entry.capability.starts_with(capKey)
                    && entry.provider.name == prov)
                    candidates.push_back(entry.provider);
            }
        }
        std::ranges::sort(candidates);
        candidates.erase(std::ranges::unique(candidates).begin(), candidates.end());
        if (candidates.empty()) {
            return std::unexpected(std::format(
                "[runtime.{}] provider = \"{}\" does not name a provider in "
                "the resolved dependency graph", capKey, prov));
        }
        if (candidates.size() != 1) {
            std::string choices;
            for (auto const& candidate : candidates)
                choices += (choices.empty() ? "" : ", ") + candidate.canonical();
            return std::unexpected(std::format(
                "[runtime.{}] provider = \"{}\" is ambiguous; use one exact "
                "canonical identity: [{}]", capKey, prov, choices));
        }
        const auto selected = candidates.front();
        std::stable_partition(ctx.plan.runtimeProviders.begin(),
                              ctx.plan.runtimeProviders.end(),
                              [&](const auto& pr) {
            return pr.capability.starts_with(capKey) && pr.provider == selected;
        });
    }
    return {};
}

static std::expected<void, std::string> step13_abi_enforcement(PrepareState& state, BuildContext& ctx) {
    // Capability-driven ABI enforcement, dimensional (see src/toolchain/abi.cppm
    // and .agents/docs/2026-06-27-abi-compat-model-single-pr-design.md). Each
    // dependency may constrain specific toolchain dimensions via `abi:`
    // capabilities (libc / cxxstdlib / arch / os / cxxabi); UNSPECIFIED
    // DIMENSIONS ARE DON'T-CARE. The legacy bare form `abi:glibc` maps to the
    // libc dimension only — so a glibc *C library* (glfw) builds fine under a
    // clang+libc++ toolchain on `*-linux-gnu` (libc is still glibc), which the
    // previous single-axis check wrongly rejected. The toolchain is resolved
    // before the dep graph, so this enforces/diagnoses rather than reselects —
    // abi-driven reselection is a resolution-ordering follow-up.
    {
        auto prof = mcpp::toolchain::abi_profile(ctx.tc);
        // COMPAT(abi-capability): the C library and the C++ runtime are
        // target-side layers (design 2026-10-26 §6.7, D12), so the two
        // dimensions are read from the RESOLVED target side -- which a graph
        // package can supply -- and not from the payload's profile. An llvm
        // build whose C++ layer is a graph libstdc++ satisfies
        // `abi:cxxstdlib=libstdc++`; read off the payload it was refused.
        if (!ctx.plan.targetSide.cAbi.absent() && !ctx.plan.targetSide.cAbi.interfaceName.empty())
            prof.libc = ctx.plan.targetSide.cAbi.interfaceName;
        if (!ctx.plan.targetSide.cxx.absent() && !ctx.plan.targetSide.cxx.interfaceName.empty())
            prof.cxxStdlib = ctx.plan.targetSide.cxx.interfaceName;
        std::vector<mcpp::toolchain::AbiConstraint> constraints;
        for (auto& cap : ctx.plan.runtimeCapabilities) {
            std::string provider;
            for (auto& [c, p] : ctx.plan.runtimeProviders)
                if (c == cap) { provider = p.canonical(); break; }
            if (auto con = mcpp::toolchain::parse_abi_capability(
                    cap, provider.empty() ? std::string_view{"?"} : std::string_view{provider})) {
                // Reported where the package that states it can be edited.
                if (con->dim == mcpp::toolchain::AbiDim::Libc
                    || con->dim == mcpp::toolchain::AbiDim::CxxStdlib) {
                    for (std::size_t i = 0; i < state.packages.size(); ++i)
                        if (std::ranges::find(state.packages[i].manifest.runtimeConfig.capabilities, cap)
                            != state.packages[i].manifest.runtimeConfig.capabilities.end()) {
                            state.reportCompatUse("abi-capability", i, std::format(
                                "the runtime capability `{}`, read as `requires = [\"mcpp:{}={}\"]`,",
                                cap, con->dim == mcpp::toolchain::AbiDim::Libc ? "c-abi" : "c++-abi",
                                con->value));
                            break;
                        }
                }
                constraints.push_back(std::move(*con));
            }
        }
        if (auto mismatches = mcpp::toolchain::abi_check(prof, constraints);
            !mismatches.empty()) {
            const auto& mm = mismatches.front();
            return std::unexpected(std::format(
                "ABI incompatibility: dependency '{}' requires {}={}, but the "
                "resolved toolchain '{}' provides {}={}.\n"
                "       fix: select a {}-compatible toolchain "
                "(e.g. gcc@16.1.0 for glibc) or set [toolchain] in mcpp.toml.",
                mm.source, mcpp::toolchain::dim_name(mm.dim), mm.need,
                ctx.tc.label(), mcpp::toolchain::dim_name(mm.dim), mm.got,
                mm.need));
        }
    }
    return {};
}

static std::expected<void, std::string> step13_empty_link_check(PrepareState& state, BuildContext& ctx) {
    // ── A link unit with no inputs is not a build (mcpp#533) ────────────────
    //
    // Checked HERE, last, because objects arrive from three places and each
    // one is legitimate: the compile set, a `role = "object"` action
    // (`lu.objects.emplace_back` above), and a Windows resource unit. A check
    // placed before any of them would refuse a unit that was about to be
    // filled. If a fourth source is ever added, it must land before this line.
    //
    // WHY THIS IS AN ERROR AND NOT A WARNING. The two library kinds fail
    // differently and BOTH failures are worse than this message:
    //
    //   shared — `$cc -shared` over an empty response file. Measured on
    //            gcc 16.1.0: `gcc: fatal error: no input files`, which names
    //            the driver and not the target. Before `cc` was emitted
    //            unconditionally it was `/bin/sh: 1: -shared: not found`,
    //            which names neither.
    //   static — `ar rcs libfoo.a` with no members. Measured: exit 0, an
    //            8-byte archive, and a build that REPORTS SUCCESS. Every
    //            consumer then fails with undefined symbols, one repository
    //            further from the cause.
    //
    // The silent one is why this is not merely a nicer diagnostic. mcpp#533
    // reached here because a dependency's `install()` was skipped over a
    // package-identity collision, leaving a version directory with no source
    // tree; the shape is the same for any package whose sources fail to
    // materialise, which is why the check is on the link unit rather than on
    // the install path.
    for (auto const& lu : ctx.plan.linkUnits) {
        if (!lu.objects.empty()) continue;
        const char* kindName =
              lu.kind == mcpp::build::LinkUnit::SharedLibrary ? "shared library"
            : lu.kind == mcpp::build::LinkUnit::StaticLibrary ? "static library"
            : lu.kind == mcpp::build::LinkUnit::TestBinary    ? "test binary"
                                                              : "binary";
        return std::unexpected(std::format(
            "target '{}' ({}) has no inputs to link\n"
            "       no translation unit and no `role = \"object\"` action "
            "output reached it, and an empty link is not a build: `ar` writes "
            "an empty archive and reports success, so this would otherwise "
            "surface as undefined symbols in whatever consumes '{}'\n"
            "       if '{}' is an installed dependency, its package directory "
            "has no sources — reinstall it and check that its descriptor's "
            "install step ran",
            lu.targetName, kindName, lu.output.generic_string(),
            lu.targetName));
    }
    return {};
}

std::expected<BuildContext, std::string> phase13_finish(PrepareState& state) {
    BuildContext ctx;
    ctx.buildPluginRoot = !state.buildPluginRoots.empty();
    ctx.buildProgramGraphs = state.buildProgramGraphs;
    ctx.strict      = state.overrides.strict;
    ctx.manifest    = *state.m;
    ctx.defineResolutions = state.defineResolutions;
    if (!state.packages.empty()) ctx.published = published_usage(state, 0);
    ctx.subject = subject_dependency(state);
    ctx.mutexGroupResolutions = state.mutexGroupResolutions;
    ctx.tc          = *state.tc;
    ctx.fp          = state.fp;
    ctx.runtimeSelection = state.runtimeSelection;
    ctx.runtimeBinding = state.targetRuntimeBinding ? *state.targetRuntimeBinding
                                                    : state.runtimeBindingSnapshot;
    ctx.runUnder = state.runUnder;
    {
        auto const& c = state.targetChoice;
        auto& s = ctx.targetSelection;
        s.request = c.request;
        s.identity = c.identity.empty() ? state.tc->targetTriple : c.identity;
        s.provider = c.provider;
        s.priority = c.priority;
        s.fallback = c.fallback;
        s.why = c.why;
        for (auto const& k : c.candidates)
            s.candidates.push_back({ k.row ? std::string(k.row->triple) : std::string{},
                                     k.provider ? std::string(k.provider->name) : std::string{},
                                     k.why, k.priority, k.available, std::string(k.tier()) });
    }
    if (!state.runUnder.empty()) {
        auto const& o = state.runUnderOrigin;
        ctx.runUnderOrigin = o.originKind == "env" ? o.originKey
            : o.originLine > 0 ? std::format("{}:{}", o.originFile, o.originLine) : o.originFile;
    }
    ctx.profile     = state.effectiveProfile;
    ctx.activeFeatureRequest = state.workspacePlan() ? state.requestedFeatures
                                                     : state.overrides.features;
    ctx.compilerChoice = { state.platformToolchainPin && state.tcOrigin == TcOrigin::TargetPin
                               ? std::string("platform")
                               : std::string(tc_origin_name(state.tcOrigin)),
                           state.graphCompilerRequiredBy,
                           state.graphCompilerReplaced.empty() ? state.pinReplacedDefault
                                                         : state.graphCompilerReplaced };
    ctx.cacheMode   = state.cacheMode;
    ctx.projectRoot= *state.root;
    ctx.outputDir  = target_dir(*state.tc, state.fp, state.workRoot);
    // THE CONFIGURATION'S DIRECTORY IS WRITTEN FROM HERE ON (mcpp#839): build
    // actions, the dependency BMI cache, resolution.json, build.ninja. The
    // fingerprint that names it is the scan's last result, so everything
    // before this line -- the manifest, resolution, the network, the
    // toolchain, the scan -- ran holding nothing, and a second build of the
    // same configuration waits here, then finds ninja with little to do. A
    // pass that only describes (PrepareIntent::Describe) plans into its own directory.
    // `--deny write-project` stops here, before the first write (design
    // 2026-10-26 §5.5).
    if (!state.overrides.describes() && mcpp::effects::effect_denied("write-project")) {
        mcpp::effects::note_effect_refused("write-project", ctx.outputDir.generic_string());
        return std::unexpected(std::format(
            "effect denied: write-project -- the build writes {}, and the caller denied writing "
            "the project (--deny write-project)", ctx.outputDir.generic_string()));
    }
    // THE LOCKS A BUILD HOLDS (design 2026-11-27 §3.7.1, SPEC-019 `plan-locks`).
    // A unit protects itself where the compiler's outputs are relocatable (it
    // writes a private path and publishes it by a rename) and the unit cache
    // is on (a unit two plans reach is compiled by one and placed for the
    // other): the configuration's directory is then held shared and the plan,
    // its selection's, exclusively, so commands that select different members
    // build at once. Otherwise, or when the entry is off, the configuration is
    // held alone, as it was. What the directory as a whole needs -- created,
    // taken over, renewed, relinked to this engine -- is done holding it alone.
    std::filesystem::path graphEngine;
    {
        namespace reg = mcpp::buildopt::registry;
        if (!reg::on(reg::kPlanLocks, state.m->buildConfig.planLocks, [](std::string_view bad) {
                mcpp::diag::warning("build", std::format(
                    "ignoring invalid plan_locks '{}' (expected \"selection\" or \"configuration\")", bad));
            }))
            ctx.planLocksWhy = "plan-locks is off (MCPP_BUILDOPT, MCPP_PLAN_LOCKS or [build] plan_locks)";
        else if (!state.workspacePlan())
            ctx.planLocksWhy = "a package outside a workspace has one selection, whose plan is the configuration's";
        else if (state.overrides.build_program_graph)
            ctx.planLocksWhy = "the build programs' workspace is planned by one build at a time";
        else if (!mcpp::toolchain::output_relocation(*state.tc).relocatable)
            ctx.planLocksWhy = std::format("{} writes its outputs in place, so a unit cannot be published",
                                           state.tc->label());
        else if (state.cacheMode == CacheMode::Off)
            ctx.planLocksWhy = "the unit cache is off (--cache off), so two plans would compile one unit twice";
        else if (mcpp::build::schedule::requested_switch(*state.m) == "on")
            ctx.planLocksWhy = "the split schedule is on (bmi_schedule), whose supervisors outlive their steps";
        else if (!state.m->buildConfig.actions.empty()
                 || std::ranges::any_of(state.packages, [](auto const& p) { return !p.manifest.buildConfig.actions.empty(); }))
            ctx.planLocksWhy = "the graph runs actions, which write their outputs in place";
        else {
            ctx.planLocks = "selection";
            ctx.planLocksWhy = "the compiler's outputs are relocatable and the unit cache is on";
        }
    }
    // A pass that only describes takes no lock and states the holding a build
    // of the request would take (`mcpp why toolchain`).
    if (!state.overrides.describes()) {
        if (ctx.planLocks == "selection") {
            const auto group = selection_strings(state).second;
            ctx.planStateDir = mcpp::build::dirlock::plan_state_dir(group);
            // Renewed alone, then held shared; a build of another compiler that
            // renewed it in between is seen again, and this build renews it back.
            for (int turn = 0; turn < 3 && !ctx.buildLock; ++turn) {
                if (build_dir_needs_whole(state, ctx.outputDir)) {
                    adopt_predecessor_dir(state, ctx.outputDir);
                    auto alone = mcpp::build::dirlock::acquire(ctx.outputDir, /*shared=*/false);
                    if (!alone) return std::unexpected(mcpp::build::dirlock::refused(alone.error()));
                    graphEngine = renew_build_dir(state, ctx.outputDir);
                }
                auto shared = mcpp::build::dirlock::acquire(ctx.outputDir, /*shared=*/true);
                if (!shared) return std::unexpected(mcpp::build::dirlock::refused(shared.error()));
                if (!build_dir_needs_whole(state, ctx.outputDir)) ctx.buildLock = std::move(*shared);
            }
            // Renewed back each time: this build holds the directory alone.
            if (!ctx.buildLock) {
                auto alone = mcpp::build::dirlock::acquire(ctx.outputDir, /*shared=*/false);
                if (!alone) return std::unexpected(mcpp::build::dirlock::refused(alone.error()));
                graphEngine = renew_build_dir(state, ctx.outputDir);
                ctx.buildLock = std::move(*alone);
            }
            auto plan = mcpp::build::dirlock::acquire_plan(ctx.outputDir, ctx.planStateDir,
                                                           mcpp::build::dirlock::plan_named(group));
            if (!plan) return std::unexpected(mcpp::build::dirlock::refused(plan.error()));
            ctx.planLock = std::move(*plan);
            if (graphEngine.empty()) graphEngine = renew_build_dir(state, ctx.outputDir);
        } else {
            adopt_predecessor_dir(state, ctx.outputDir);
            auto lock = mcpp::build::dirlock::acquire(ctx.outputDir);
            if (!lock) return std::unexpected(mcpp::build::dirlock::refused(lock.error()));
            ctx.buildLock = std::move(*lock);
            graphEngine = renew_build_dir(state, ctx.outputDir);
        }
    }

    // Each step states its duration under `build/stage` in the log file, as
    // the phases do (build wall-time plan, W9; see prepare_build).
    const bool timing = mcpp::log::is_enabled(mcpp::log::Level::info);
    auto timed = [&](std::string_view step, auto&& run) {
        if (!timing) return run();
        const auto t0 = std::chrono::steady_clock::now();
        auto r = run();
        mcpp::log::info("build/stage", std::format("plan finish {}: {}ms", step,
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count()));
        return r;
    };

    if (auto r = timed("sources", [&] { return step13_sources(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("source packages", [&] { return step13_source_packages(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("runner and xlings", [&] { return step13_runner_and_xlings(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("prebuilt check", [&] { return step13_prebuilt_check(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("link forms", [&] { return step13_link_forms(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("make plan", [&] { return step13_make_plan(state, ctx); }); !r)
        return std::unexpected(r.error());
    ctx.plan.engine = graphEngine;
    if (auto r = timed("carried images", [&] { return step13_carried_images(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("run-time form", [&] { return step13_built_runtime(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("cxx islands", [&] { return step13_cxx_islands(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("cxx private runtime", [&] { return step13_cxx_private_runtime(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("cxx process runtime", [&] { return step13_cxx_process_runtime(state, ctx); }); !r)
        return std::unexpected(r.error());
    timed("graph and schedule", [&] { step13_graph_and_schedule(state, ctx); return 0; });
    if (auto r = timed("build graph actions", [&] { return step13_build_graph_actions(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("assembly units", [&] { return step13_assembly_units(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("windows resources", [&] { return step13_windows_resources(state, ctx); }); !r)
        return std::unexpected(r.error());
    timed("split debuginfo", [&] { step13_split_debuginfo(state, ctx); return 0; });
    if (auto r = timed("dependency cache", [&] { return step13_dependency_cache(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("lockfile", [&] { return step13_lockfile(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("runtime provider overrides", [&] { return step13_runtime_provider_overrides(state, ctx); }); !r)
        return std::unexpected(r.error());
    if (auto r = timed("abi enforcement", [&] { return step13_abi_enforcement(state, ctx); }); !r)
        return std::unexpected(r.error());
    timed("resolution json", [&] { step13_resolution_json(state, ctx); return 0; });
    if (auto r = timed("empty link check", [&] { return step13_empty_link_check(state, ctx); }); !r)
        return std::unexpected(r.error());
    timed("report packages", [&] { step13_report_packages(state, ctx); return 0; });
    // Last: what the plan used is known only now (the dependency cache's hits).
    if (!state.overrides.describes()) record_build_dir(state, ctx.outputDir, ctx.planStateDir);

    ctx.suppliedLibraries = supplied_libraries(state, ctx.plan);
    ctx.planNotes = std::move(state.planNotes);
    return ctx;
}

// How the report names each package of the plan (build progress design
// 2026-09-29, §4.2): as the requester wrote its key, with where it comes from.
// A package is named after the edge from the root (or the virtual root) when
// there is one, and after its first requester otherwise.
// HOW A PACKAGE LINE NAMES ITS PACKAGE (build output design revision 3,
// §5.8 and §5.10). A package inside the project -- the root, a member, a path
// dependency whose directory lies under the project root -- is named by its
// short name and located by its directory, which is always shown. Any other
// package keeps its full identity, since nothing else on its line says where
// it comes from: an index package (official when the default index serves its
// namespace, otherwise the index is named), a git dependency with its
// reference, a path outside the project with its relative directory. Before
// this, a path dependency was named by the consumer's key and `(path)`, and a
// workspace member by its directory without its version.
static void step13_report_packages(PrepareState& state, BuildContext& ctx) {
    std::vector<mcpp::build::PlanPackage> out;
    out.reserve(state.packages.size());
    const auto base = ctx.projectRoot.lexically_normal();
    auto relative = [&](const std::filesystem::path& root) {
        auto rel = root.lexically_normal().lexically_relative(base).generic_string();
        return rel.empty() ? std::string(".") : rel;
    };
    auto versioned = [](const mcpp::manifest::Manifest& m, std::string_view origin) {
        std::string d = m.package.version.empty() ? std::string{}
                                                  : std::format("v{}", m.package.version);
        if (!origin.empty()) d += std::format("{}({})", d.empty() ? "" : " ", origin);
        return d;
    };
    for (std::size_t i = 0; i < state.packages.size(); ++i) {
        const auto& pkg = state.packages[i];
        const auto& m = pkg.manifest;
        mcpp::build::PlanPackage p;
        p.name = mcpp::build::qualified_package_name(m);
        if (i == 0) {
            if (m.package.virtualRoot) continue;
            p.requested = true;
            p.subject = m.package.name;
            p.detail  = versioned(m, ".");
            p.source  = "project";
            out.push_back(std::move(p));
            continue;
        }
        p.requested = pkg.selectedMember;
        const GraphRequest* edge = nullptr;
        for (auto const& r : state.graphRequests) {
            if (r.dependencyPackageIndex != i || r.consumerPackageIndex == i) continue;
            if (!edge || r.consumerPackageIndex == 0) edge = &r;
            if (r.consumerPackageIndex == 0) break;
        }
        const std::string key = edge ? edge->key : p.name;
        const mcpp::manifest::DependencySpec* spec = nullptr;
        if (edge) {
            const auto& deps = state.packages[edge->consumerPackageIndex].manifest.dependencies;
            if (auto it = deps.find(key); it != deps.end()) spec = &it->second;
        }
        const auto dir = relative(pkg.root);
        const bool insideProject = dir == "." || !dir.starts_with("..");
        // The source is the resolution's record of the package, not the
        // consumer's key: a package reached through `[feature-deps]` or
        // another table has no entry in the consumer's `[dependencies]`.
        const ResolvedRecord* rec = nullptr;
        // The record of this slot, whichever resolution holds it (§21 A1).
        for (auto const& [k, r] : state.resolved)
            if (r.depIndex + 1 == i) { rec = &r; break; }
        const std::string kind = rec ? rec->source
                               : spec && spec->isPath() ? "path"
                               : spec && spec->isGit()  ? "git" : "version";
        // A path or git package is named without the default namespace: a
        // manifest that declares none takes it during resolution, and a bare
        // name means that namespace (package-identity §4.2), so the prefix
        // would state something its author never wrote.
        const auto declared =
            m.package.namespace_.empty() || m.package.namespace_ == mcpp::pm::kDefaultNamespace
                ? m.package.name : std::format("{}.{}", m.package.namespace_, m.package.name);
        if (pkg.selectedMember || (spec && spec->workspaceMember)
            || (kind == "path" && insideProject)) {
            p.subject = m.package.name;
            p.detail  = versioned(m, dir);
            p.source  = "project";
        } else if (kind == "path") {
            p.subject = declared;
            p.detail  = versioned(m, dir);
            p.source  = "path";
        } else if (kind == "git") {
            // The declared reference: `<url>#<kind>=<ref>` in the record, or
            // the consumer's spec.
            std::string refKind = spec ? spec->gitRefKind : std::string{};
            std::string ref     = spec ? spec->gitRev : std::string{};
            if (rec) {
                const auto hash = rec->sourceRef.rfind('#');
                const auto eq   = rec->sourceRef.find('=', hash == std::string::npos ? 0 : hash);
                if (hash != std::string::npos && eq != std::string::npos) {
                    refKind = rec->sourceRef.substr(hash + 1, eq - hash - 1);
                    ref     = rec->sourceRef.substr(eq + 1);
                }
            }
            if ((refKind.empty() || refKind == "rev") && ref.size() > 12) ref.resize(12);
            p.subject = declared;
            p.detail  = versioned(m, std::format("git {} {}", refKind.empty() ? "rev" : refKind, ref));
            p.source  = "git";
        } else {
            // An index package: official when the default index serves its
            // namespace, otherwise the index that does is named.
            const auto ns = m.package.namespace_.empty()
                ? std::string(mcpp::pm::kDefaultNamespace) : m.package.namespace_;
            const auto shortName = m.package.name.starts_with(ns + ".")
                ? m.package.name.substr(ns.size() + 1) : m.package.name;
            const auto* index = state.index_route(nullptr).find_for({ .namespace_ = ns, .shortName = shortName });
            const bool official = index == nullptr || index->is_builtin();
            p.subject = p.name.empty() ? key : p.name;
            p.detail  = versioned(m, official ? std::string{} : std::format("index {}", index->name));
            p.source  = official ? "official" : "index";
        }
        for (auto const& c : ctx.cachedDeps)
            if (c.name == p.name) p.cachedUnits = c.units;
        out.push_back(std::move(p));
    }
    ctx.plan.packages = std::move(out);
}

void focus_on_member(BuildContext& ctx) {
    if (ctx.workspaceMembers.size() != 1) return;
    auto& m = ctx.workspaceMembers.front();
    for (auto& g : ctx.plan.linkGroups)
        if (g.member == m.name) { swap_link_group(ctx.plan, g); break; }
    ctx.manifest = m.manifest;
    ctx.projectRoot = m.root;
    ctx.published = m.published;
}

} // namespace mcpp::build
