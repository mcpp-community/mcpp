// records.cpp -- P13, the records half: mcpp.lock and resolution.json.

module mcpp.build.prepare;
import :state;

import mcpp.build.prepare_inputs;

import std;
import mcpp.diag;
import mcpp.build.stage;
import mcpp.build.refusal;
import mcpp.build.version_floor;
import mcpp.home;
import mcpp.home.files;
import mcpp.invocation;
import mcpp.runtime.search;
import nlohmann.json;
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
import mcpp.pack.abi_tag;      // the tag a prebuilt dependency is checked against
import mcpp.pack.prebuilt;     // …and the check itself
import mcpp.pack.stage_tree;   // where `${mcpp.stage_dir}` points, and its manifest
import mcpp.build.build_program;
import mcpp.build.resources;    // #365 Windows resources: synthesise / scan / find rc
import mcpp.build.backend;      // BuildOptions for the tool sub-build
import mcpp.build.ninja;        // make_ninja_backend — driving that sub-build
import mcpp.build.reproducibility;
import mcpp.lockfile;
import mcpp.config;
import mcpp.provider;
import mcpp.provider.select;
import mcpp.runtime.binding;
import mcpp.toolchain.post_install;
import mcpp.build.runner_lookup;
import mcpp.fetcher;
import mcpp.fetcher.progress;
import mcpp.pm.patch;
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
import mcpp.bmi_cache;

namespace mcpp::build {

// The two files a build writes about itself, cut out of plan.cpp at a step
// boundary (check_file_lengths.sh). The statements are the ones phase13_finish
// runs, called from it in the same order, and are declared in the `:state`
// partition (state.cppm) as the phases are.

// The identity two entries of one lock are compared by.
static std::string lock_identity(const mcpp::lockfile::LockedPackage& p) {
    return p.namespace_ + "\x1f" + mcpp::pm::short_name(p);
}

// THE IDENTITY THIS CONFIGURATION'S REQUEST WAS GIVEN (SPEC-016 §4.5), into
// `lock`, and the other requests' as the lock had them. Returns what the lock
// had for this request.
static std::optional<mcpp::lockfile::LockedTarget> lock_targets(const PrepareState& state,
                                                                mcpp::lockfile::Lockfile& lock) {
    std::optional<mcpp::lockfile::LockedTarget> priorTarget;
    auto const& c = state.targetChoice;
    if (auto prior = mcpp::lockfile::load(state.workRoot / "mcpp.lock"))
        for (auto const& t : prior->targets) {
            if (!c.request.empty() && t.request == c.request) priorTarget = t;
            else lock.targets.push_back(t);
        }
    if (!c.request.empty()) lock.targets.push_back({ c.request, c.identity, c.provider });
    std::ranges::sort(lock.targets, {}, &mcpp::lockfile::LockedTarget::request);
    return priorTarget;
}

// THE VERSION THE STATED TOOLCHAIN RESOLVED TO (SPEC-006 §2.7), into `lock`,
// and the other requests' as the lock had them: another configuration's
// toolchain, and one a build under `--locked` resolved without recording.
static void lock_toolchains(const PrepareState& state, mcpp::lockfile::Lockfile& lock) {
    auto const& now = state.toolchainLocked;
    if (auto prior = mcpp::lockfile::load(state.workRoot / "mcpp.lock"))
        for (auto const& t : prior->toolchains)
            if (!now || t.request != now->request) lock.toolchains.push_back(t);
    if (now) lock.toolchains.push_back(*now);
    std::ranges::sort(lock.toolchains, {}, &mcpp::lockfile::LockedToolchain::request);
}

// The drift line of a request the lock gave another identity, if it did.
static std::optional<std::string> target_drift(const PrepareState& state,
                                               const std::optional<mcpp::lockfile::LockedTarget>& prior) {
    auto const& c = state.targetChoice;
    if (!prior || prior->identity == c.identity) return std::nullopt;
    return std::format("target {}: {} ({}) -> {} ({}){}", c.request, prior->identity,
                       prior->provider.empty() ? "the platform's" : prior->provider,
                       c.identity, c.provider.empty() ? "the platform's" : c.provider,
                       c.why.empty() ? std::string{} : "; " + c.why);
}

// The name of a package as the lock and the platform's reach compare it.
static std::string qualified_of(const mcpp::manifest::Manifest& m) {
    auto n = mcpp::pm::compat::resolve_package_name(m.package.name, m.package.namespace_);
    return mcpp::pm::compat::qualified_name(
        n.namespace_.empty() ? std::string(mcpp::pm::kDefaultNamespace) : n.namespace_, n.shortName);
}

// WHAT THE PROJECT'S OWN GRAPH REACHES (SPEC-013 §15.1): from the root and the
// selected members along the edges, never entering a package the platform
// added. A package the platform added, and one only those reach (its layers'
// implementations, its tools' and its plugin's libraries), is the platform's.
static std::set<std::string> project_reaches(const PrepareState& state) {
    std::set<std::string> projectReaches;
    const auto n = state.packages.size();
    std::vector<bool> own(n, false);
    std::vector<std::size_t> stack;
    for (std::size_t i = 0; i < n; ++i)
        if (i == 0 || state.packages[i].selectedMember) { own[i] = true; stack.push_back(i); }
    while (!stack.empty()) {
        const auto p = stack.back();
        stack.pop_back();
        for (auto const& e : state.dependencyEdges) {
            const auto d = e.dependencyPackageIndex;
            if (e.consumerPackageIndex != p || d >= n || own[d]) continue;
            if (state.platformInjected.contains(qualified_of(state.packages[d].manifest))) continue;
            own[d] = true;
            stack.push_back(d);
        }
    }
    for (std::size_t i = 0; i < n; ++i)
        if (own[i]) projectReaches.insert(qualified_of(state.packages[i].manifest));
    return projectReaches;
}

// A patch of a variant as the lock writes it, `<path>#sha256:<digest>`: the name is the one
// `pm::patch::lock_name` gives (SPEC-020 §10), the user's own manifests being the ones outside
// every store and the home. A manifest that names a path of this machine is told once.
static std::string lock_patch(const PrepareState& state, const std::string& patchPath,
                              const std::string& declared, const std::string& origin) {
    const std::filesystem::path patch(patchPath);
    const bool own = !origin.empty()
        && !mcpp::build::path_is_under_any(origin, state.storeRoots)
        && !mcpp::build::path_is_under_any(origin, {mcpp::home::root()});
    const auto name = mcpp::pm::patch::lock_name(patch, declared, own, state.workRoot);
    if (name.machinePath) {
        const auto manifest = (std::filesystem::path(origin) / "mcpp.toml").generic_u8string();
        mcpp::diag::notice(mcpp::diag::Severity::Note, "machine-path-in-manifest",
            std::format("patches\x1f{}", declared),
            std::format("the patches of a dependency in {} name {}, a path of this machine",
                        std::string(reinterpret_cast<const char*>(manifest.data()), manifest.size()), declared),
            "another machine lacks it; name a patch relative to the manifest that declares it");
    }
    return std::format("{}#sha256:{}", name.text, mcpp::pm::patch::file_sha256(patch).value_or("unreadable"));
}

// The lock's version entries: the whole resolved graph, one entry per package
// and version.
static void lock_version_entries(PrepareState& state, mcpp::lockfile::Lockfile& lock,
                                 const std::set<std::string>& projectReaches,
                                 const std::function<std::string(const ResolvedKey&)>& lock_name_for) {
    // Version deps: the whole resolved graph, at the versions actually
    // chosen. `resolved` is an ordered map, so the file is deterministic.
    //
    // ONE ENTRY PER PACKAGE AND VERSION (design 2026-11-19 §21 A3). The
    // target's records sort before the build programs' (an empty scope
    // first), so a package's first version is the target's, or the first
    // program's; a version only other programs hold is an entry of its
    // own, `<name>+b<digest of those programs>`, listing them.
    struct Held { std::string first; std::map<std::string, std::vector<std::string>> programs; };
    std::map<std::tuple<std::string, std::string, std::string>, Held> heldBy;
    for (auto const& [key, rec] : state.resolved) {
        if (rec.source != "version" || rec.version.empty() || rec.devOnly) continue;
        auto& h = heldBy[{key.ns, key.shortName, key.variant}];
        if (h.first.empty()) h.first = rec.version;
        if (rec.version != h.first) h.programs[rec.version].push_back(key.scope);
    }
    std::set<std::string> versionLocked;
    for (auto const& [key, rec] : state.resolved) {
        if (rec.source != "version") continue;   // path / git handled elsewhere
        if (rec.version.empty()) continue;
        // See ResolvedRecord::devOnly: `mcpp test` resolves dev-deps and
        // `mcpp build` does not, so writing them would make the file depend
        // on which command ran last.
        if (rec.devOnly) continue;
        mcpp::lockfile::LockedPackage lp;
        lp.name       = lock_name_for(key);
        lp.namespace_ = key.ns;
        lp.version    = rec.version;
        lp.overridden = rec.overridden;
        // A variant is its own entry, and says which patches made it
        // (design 2026-11-02 §14.1): each by its path, as a document writes it
        // (`lock_patch`), and its SHA-256.
        if (!key.variant.empty()) {
            lp.name += "+p" + key.variant.substr(0, 12);
            lp.variant = key.variant;
            for (std::size_t i = 0; i < rec.patches.size(); ++i)
                lp.patches.push_back(lock_patch(state, rec.patches[i],
                    i < rec.patchesDeclared.size() ? rec.patchesDeclared[i] : std::string{},
                    rec.patchesOrigin));
        }
        // Use the namespace and resolved version as the source identifier.
        // For custom indices, include the index name for traceability.
        auto sourceIndex = lp.namespace_.empty()
            ? std::string(mcpp::pm::kDefaultNamespace)
            : lp.namespace_;
        lp.source     = std::format("index+{}@{}", sourceIndex, lp.version);
        // Use a deterministic hash based on namespace + name + version.
        // A future PR can replace this with a real content hash from the
        // xpkg.lua's declared sha256 or from the install plan.
        //
        // NOT `std::hash<std::string>`: its output is implementation-defined
        // (MSVC FNV-1a, libstdc++/libc++ MurmurHash), so the same dependency
        // used to hash differently on Windows and Linux while the `fnv1a:`
        // prefix claimed otherwise. `index_package_digest` is FNV-1a on
        // every host.
        lp.hash = mcpp::pm::index_package_digest(sourceIndex, lp.name, lp.version);
        // After the digest, which names the package's bytes and not the
        // programs that hold them.
        if (auto const& h = heldBy[{key.ns, key.shortName, key.variant}]; rec.version != h.first) {
            auto programs = h.programs.at(rec.version);
            std::ranges::sort(programs);
            std::string joined;
            for (auto const& p : programs) joined += p + "\n";
            lp.name += "+b" + mcpp::toolchain::hash_string(joined).substr(0, 12);
            lp.programs = std::move(programs);
        }
        // The platform's packages say so (SPEC-013 §15.1).
        const auto qualified = mcpp::pm::compat::qualified_name(
            key.ns.empty() ? std::string(mcpp::pm::kDefaultNamespace) : key.ns, key.shortName);
        if ((state.platform.active || !state.usedImages.empty())
            && (state.platformInjected.contains(qualified) || !projectReaches.contains(qualified)))
            lp.origin = "platform";
        // One entry per identity: a dependency declared by the root and by
        // a member under different spellings is one package.
        if (!versionLocked.insert(lock_identity(lp)).second) continue;
        lock.packages.push_back(std::move(lp));
    }
}

std::expected<void, std::string> step13_lockfile(PrepareState& state, BuildContext& ctx) {
    // Write/update mcpp.lock for any version-based deps that succeeded.
    // Path deps are intentionally NOT locked — their source is local filesystem.
    //
    // mcpp#363: the version entries come from `resolved` — what the walk
    // actually picked — not from `m->dependencies`, which still holds the
    // constraint the user wrote and only covers DIRECT deps. Reading the input
    // instead of the output made the lock record `^1.92.8` (a range locks
    // nothing) and omit the transitive graph entirely. Git entries deliberately
    // stay on `m->dependencies`: their lock line is read back as a resolution
    // anchor (#329), keyed by the root manifest's map key, and that contract is
    // unchanged here.
    {
        mcpp::lockfile::Lockfile lock;
        lock.schemaVersion = 2;

        // The lock key for a dep the ROOT declares is the map key it declared
        // it under (`compat.imgui`, `gtest`) — that is the key #329's git anchor
        // lookup uses, and changing it would silently unpin every branch dep.
        // A dep reached only transitively has no such key, so it is written
        // under its fully-qualified identity.
        //
        // In a workspace plan `state.m` is the virtual root, which declares
        // nothing; the manifests that declare are the workspace root's own
        // package and the selected members. Reading only `state.m` there made
        // every root-declared dependency fall through to the qualified name, so
        // 2026.9.29.1 wrote `cmdline` (and a different hash, which is taken
        // over the spelled name) where 2026.9.28.3 had written the root's map
        // key `mcpplibs.cmdline`, and the merge below kept both. The map key is
        // the spelling that existing committed locks hold, and it is the one
        // #329 already fixes for git entries, so it stays; the merge and the
        // `--locked` comparison work on the identity, not on the spelling.
        //
        // THE SPELLING DOES NOT DEPEND ON WHICH MEMBERS A COMMAND PLANS (#868).
        // Reading the selected members made `mcpp build -p pack` write
        // `tinyhttps` and `mcpp build -p model-gateway` `mcpplibs.tinyhttps`
        // (and a different hash) from one tree: two members spelled it two
        // ways. Where the project is a workspace (its lock is the workspace's)
        // the manifests read are therefore the workspace's own, `[dependencies]`
        // then `[workspace.dependencies]`, and then every member in the order
        // `[workspace] members` lists them, selected or not; the first that
        // declares the dependency gives its spelling.
        std::vector<const mcpp::manifest::Manifest*> declaring;
        std::vector<mcpp::manifest::Manifest> memberManifests;
        if (state.wsManifest && !state.runtimeWorkspaceRoot.empty()) {
            memberManifests.reserve(state.wsManifest->workspace.members.size());
            // Each member's manifest as written, the way `workspace_members`
            // reads it: the spelling is the member's own key, and the
            // inheritance a planned member receives (with its notes) is not
            // this question's.
            for (auto const& mp : state.wsManifest->workspace.members)
                if (auto mm = mcpp::manifest::load(state.runtimeWorkspaceRoot / mp / "mcpp.toml",
                                                   {.insideWorkspace = true}))
                    memberManifests.push_back(std::move(*mm));
            declaring.push_back(&*state.wsManifest);
            for (auto const& mm : memberManifests) declaring.push_back(&mm);
        } else {
            declaring.push_back(&*state.m);
        }
        auto lock_name_for = [&](const ResolvedKey& k) -> std::string {
            auto declared_in = [&](const std::map<std::string, mcpp::manifest::DependencySpec>& deps)
                -> std::optional<std::string> {
                for (auto const& [n, s] : deps) {
                    const std::string sn = s.shortName.empty() ? n : s.shortName;
                    if (s.namespace_ == k.ns && sn == k.shortName) return n;
                }
                return std::nullopt;
            };
            for (const auto* mf : declaring) {
                if (auto n = declared_in(mf->dependencies)) return *n;
                if (auto n = declared_in(mf->workspace.dependencies)) return *n;
            }
            return mcpp::pm::compat::qualified_name(k.ns, k.shortName);
        };

        // Lock custom index shas from manifest [indices] section.
        for (auto const& [idxName, spec] : state.m->indices) {
            if (spec.is_local() || spec.is_builtin()) continue;
            mcpp::lockfile::LockedIndex li;
            li.name = idxName;
            li.url  = spec.url;
            li.rev  = spec.rev;   // may be empty if not yet resolved
            lock.indices.push_back(std::move(li));
        }

        // Git deps: root-declared only, unchanged (see the note above).
        // The root's git dependencies, and in a workspace plan each selected
        // member's (§15).
        std::vector<std::pair<std::string, mcpp::manifest::DependencySpec>> gitDeps;
        for (auto const& [name, spec] : state.m->dependencies) gitDeps.emplace_back(name, spec);
        if (state.workspacePlan())
            for (std::size_t i = 1; i < state.packages.size(); ++i)
                if (state.packages[i].selectedMember)
                    for (auto const& [name, spec] : state.packages[i].manifest.dependencies)
                        gitDeps.emplace_back(name, spec);
        std::set<std::string> gitLocked;
        for (auto const& [name, spec] : gitDeps) {
            if (!spec.isGit()) continue;
            if (!gitLocked.insert(name).second) continue;
            mcpp::lockfile::LockedPackage lp;
            lp.name    = name;
            lp.version = spec.gitRev;
            auto gitIt = state.root_git_lock_identities.find(name);
            if (gitIt == state.root_git_lock_identities.end()) {
                lp.source = std::format("git+{}#{}={}",
                    spec.git, spec.gitRefKind, spec.gitRev);
                lp.hash = "fnv1a:" + mcpp::toolchain::hash_string(lp.source);
            } else {
                lp.source = gitIt->second.source;
                lp.hash = gitIt->second.hash;
            }
            lock.packages.push_back(std::move(lp));
        }
        // And every git dependency reached through another package, at the
        // commit this build used: its anchor, read back under the same key.
        for (auto const& [key, identity] : state.transitive_git_lock_identities) {
            // A package the root (or a member) declares under its own map key
            // is that line already, whatever this graph's path to it.
            if (std::ranges::any_of(lock.packages, [&](auto const& lp) { return lp.source == identity.source; }))
                continue;
            if (!gitLocked.insert(key).second) continue;
            auto parsed = mcpp::pm::parse_git_source(identity.source);
            mcpp::lockfile::LockedPackage lp;
            lp.name    = key;
            lp.version = parsed ? parsed->ref : std::string{};
            lp.source  = identity.source;
            lp.hash    = identity.hash;
            lock.packages.push_back(std::move(lp));
        }

        lock_version_entries(state, lock, project_reaches(state), lock_name_for);
        // A workspace's lock is at its root and records every member's
        // resolution (§15). A plan of some of its members updates the entries
        // it resolved and keeps the others; a plan of all of them writes the
        // whole record. "This plan" is the members it resolves, not the members
        // the command asked for: a command over several configurations plans
        // one group at a time, and a group that took the request for its own
        // took every entry of another group's members from this configuration
        // (mcpp#903).
        bool partialWorkspace = false;
        if (state.workspacePlan() && state.wsManifest) {
            std::set<std::string> all(state.wsManifest->workspace.members.begin(),
                                      state.wsManifest->workspace.members.end());
            if (!state.wsManifest->package.name.empty()) all.insert(".");
            std::set<std::string> planned(state.selectedMemberPaths.begin(),
                                          state.selectedMemberPaths.end());
            partialWorkspace = !std::ranges::includes(planned, all);
        }
        // EACH ENTRY NAMES THE CONFIGURATIONS THAT RESOLVE IT (SPEC-013
        // §15.1): this one's target is added to what it resolved, and taken
        // from what it did not; an entry no configuration resolves any more is
        // dropped. A build for this machine and a pack for an ok image then
        // leave each other's entries as they were. An entry of this machine's
        // own configuration alone says nothing (`targets` absent), so the lock
        // of a project built only natively reads as it always has. (A partial
        // workspace plan keeps the entries it did not resolve whole, below.)
        {
            // The native configuration is the one a build without --target
            // resolves to: the project's `[build] target`, this machine's
            // default target, or this machine's triple.
            const auto canonical = [](const std::string& text) -> std::optional<std::string> {
                auto t = mcpp::toolchain::triple::parse(text);
                if (text.empty() || !t) return std::nullopt;
                return t->str();
            };
            const auto native = [&] {
                if (auto t = canonical(state.m->buildConfig.target)) return *t;
                if (auto cfg = state.get_cfg(false); cfg)
                    if (auto t = canonical((*cfg)->defaultTarget)) return *t;
                return mcpp::toolchain::triple::host_triple().str();
            }();
            const auto own = toolchain_target(state);
            const auto here = own ? own->str() : canonical(state.overrides.target_triple).value_or(native);
            auto targets_of = [&](const mcpp::lockfile::LockedPackage& p) {
                return p.targets.empty() ? std::vector<std::string>{ native } : p.targets;
            };
            std::map<std::string, mcpp::lockfile::LockedPackage> was;
            if (auto prior = mcpp::lockfile::load(state.workRoot / "mcpp.lock"))
                for (auto const& p : prior->packages) was.emplace(lock_identity(p), p);
            std::set<std::string> listed;
            for (auto& p : lock.packages) {
                const auto id = lock_identity(p);
                listed.insert(id);
                auto it = was.find(id);
                if (it == was.end() || it->second.version != p.version) { p.targets = { here }; continue; }
                p.targets = targets_of(it->second);
                // The platform's only where every configuration that resolves
                // it says so: one whose project reaches it (`os` on Linux
                // reaches openkal) keeps it the project's.
                const bool others = std::ranges::any_of(p.targets, [&](auto const& t) { return t != here; });
                if (others && it->second.origin != "platform") p.origin.clear();
                if (std::ranges::find(p.targets, here) == p.targets.end()) p.targets.push_back(here);
            }
            for (auto& [id, p] : was) {
                if (partialWorkspace || listed.contains(id)) continue;
                auto kept = p;
                kept.targets = targets_of(p);
                std::erase(kept.targets, here);
                if (!kept.targets.empty()) lock.packages.push_back(std::move(kept));
            }
            for (auto& p : lock.packages) {
                std::ranges::sort(p.targets);
                if (p.targets == std::vector<std::string>{ native }) p.targets.clear();
            }

        }
        if (partialWorkspace) {
            if (auto prior = mcpp::lockfile::load(state.workRoot / "mcpp.lock")) {
                // By identity, not by spelling: a prior entry that names a
                // package resolved here under another spelling is that
                // package's older record and is dropped, and a prior lock that
                // holds one identity twice (written by 2026.9.29.1 to .5) keeps
                // its first entry only.
                std::set<std::string> resolvedHere;
                for (auto const& p : lock.packages) resolvedHere.insert(lock_identity(p));
                for (auto const& p : prior->packages)
                    if (resolvedHere.insert(lock_identity(p)).second)
                        lock.packages.push_back(p);
                std::set<std::string> indicesHere;
                for (auto const& i : lock.indices) indicesHere.insert(i.name);
                for (auto const& i : prior->indices)
                    if (!indicesHere.contains(i.name)) lock.indices.push_back(i);
            }
        }
        // One order whichever configuration wrote the file last: by identity.
        std::ranges::stable_sort(lock.packages, {}, [](auto const& p) { return lock_identity(p); });
        const auto priorTarget = lock_targets(state, lock);
        lock_toolchains(state, lock);
        if (!lock.packages.empty() || !lock.indices.empty() || !lock.toolchains.empty()) {
            auto lockPath = state.workRoot / "mcpp.lock";
            // `--locked` ASSERTS THAT THIS RESOLUTION IS THE RECORDED ONE.
            //
            // The file has always been written after the walk and never read
            // back as a constraint; its own header says so ("does not yet pin
            // future builds"). Making it an input to resolution is a change to
            // the resolver. Making it an ASSERTION is not, and it is the half
            // that reproducibility actually needs: a release build, a CI job or
            // an audit can demand that what resolved today is what was recorded,
            // and find out when it is not.
            //
            // THE FAILURE NAMES THE DIFFERENCE. "The lock is out of date" is
            // true and useless; which package moved, from which version to
            // which, is what the reader does something about.
            if (mcpp::invocation::get("MCPP_LOCKED").value_or("") == "1") {
                // A lock that is not there is not one that differs: read as an
                // empty lock it named every package as drift (mcpp#891).
                // What asked for it, and what lifts it for one run.
                struct { std::string_view stated = "--locked", lifted = "without --locked"; } locked;
                if (state.reproducibility == mcpp::build::reproducibility::Level::Strict)
                    locked = {"reproducibility = \"strict\"", "with --reproducibility default"};
                auto read = mcpp::pm::load_existing(lockPath);
                if (!read)
                    return std::unexpected(std::format(
                        "{} was given and mcpp.lock cannot be read: {}", locked.stated, read.error().message));
                if (!*read)
                    return std::unexpected(std::format(
                        "{} was given and there is no mcpp.lock at {}\n"
                        "       help: run the same command {} once to record "
                        "this resolution, then commit mcpp.lock",
                        locked.stated, lockPath.string(), locked.lifted));
                const auto& prior = *read;
                auto key = [](const mcpp::lockfile::LockedPackage& p) {
                    const std::string sn = mcpp::pm::short_name(p);
                    return p.namespace_.empty() ? sn
                                                : p.namespace_ + "." + sn;
                };
                std::map<std::string, std::string> was, now;
                // An override is part of the recorded resolution (T2): the
                // same version chosen by a merge or by the root is drift.
                auto recorded = [](const mcpp::lockfile::LockedPackage& p) {
                    return p.overridden ? p.version + " (override)" : p.version;
                };
                for (auto const& p : prior->packages) was[key(p)] = recorded(p);
                for (auto const& p : lock.packages)    now[key(p)] = recorded(p);
                std::vector<std::string> drift;
                if (auto d = target_drift(state, priorTarget)) drift.push_back(std::move(*d));
                for (auto const& [k, v] : now) {
                    auto it = was.find(k);
                    if (it == was.end())      drift.push_back(k + " " + v + " (not in the lock)");
                    else if (it->second != v) drift.push_back(k + " " + it->second + " -> " + v);
                }
                // A plan of some of a workspace's members resolves some of
                // the lock; what it did not resolve is not drift.
                if (!partialWorkspace)
                    for (auto const& [k, v] : was)
                        if (!now.contains(k)) drift.push_back(k + " " + v + " (no longer resolved)");
                if (!drift.empty()) {
                    std::string msg = std::format("{} was given and this resolution differs from mcpp.lock:",
                                                  locked.stated);
                    for (auto const& d : drift) msg += "\n         " + d;
                    msg += std::format("\n       Re-run {} to update the lock, "
                                       "or pin the dependency that moved.", locked.lifted);
                    return std::unexpected(msg);
                }
            }
            // OPTIMISTIC: no lock is held while the graph resolves (it may
            // reach the network). What this run read is compared with what is
            // there now; a lock another run wrote meanwhile is not
            // overwritten unless it already says what this one would
            // (design 2026-10-26 §4.1).
            if (!state.lockReadPath.empty() && state.lockReadPath == lockPath) {
                auto now = mcpp::pm::read_text(lockPath);
                if (now && *now != state.lockReadText && *now != mcpp::lockfile::serialize(lock))
                    return std::unexpected(std::format(
                        "[lockfile-concurrent] {} changed while this run resolved its "
                        "dependencies (another mcpp run wrote it)\n"
                        "       help: run the command again; it resolves against the lock "
                        "as it is now", lockPath.string()));
            }
            if (auto written = mcpp::lockfile::write(lock, lockPath); !written)
                return std::unexpected(written.error().message);
        }

        // Same data, second consumer: the "Compiling <dep> v<version>" banner.
        // It reads this rather than re-deriving from the manifest, so the banner
        // and the lock cannot disagree about what was built.
        // The target's version where a build program holds another (§21 A1):
        // the target's records come first, and a later one does not replace it.
        for (auto const& [key, rec] : state.resolved) {
            if (rec.source != "version" || rec.version.empty()) continue;
            ctx.resolvedVersions.try_emplace(lock_name_for(key), rec.version);
        }
    }
    return {};
}

void step13_resolution_json(PrepareState& state, BuildContext& ctx) {
    // Per-build resolution manifest: the durable, provider-neutral facts that
    // `mcpp why runtime` interprets without resolving again or probing the
    // current host.  The post-link validator replaces `validation.pending`
    // with the exact artifact verdict produced at the link seam.
    {
        const std::string tcAbi =
            ctx.tc.targetTriple.find("musl") != std::string::npos ? "musl"
            : ctx.tc.stdlibId == "libc++"                          ? "libc++"
            : ctx.tc.compiler == mcpp::toolchain::CompilerId::MSVC ? "msvc"
            :                                                         "glibc";
        auto package_json = [](const mcpp::manifest::PackageId& id) {
            return nlohmann::json{
                {"canonical", id.canonical()},
                {"namespace", id.namespace_},
                {"name", id.name},
                {"version", id.version},
                {"source", id.sourceProvenance},
            };
        };
        auto path_array = [](auto const& paths) {
            nlohmann::json values = nlohmann::json::array();
            for (auto const& path : paths)
                values.push_back(path.lexically_normal().generic_string());
            return values;
        };
        nlohmann::json j;
        j["schema_version"] = 2;
        j["toolchain"] = {
            {"spec", ctx.tc.label()}, {"abi", tcAbi},
            {"triple", ctx.tc.targetTriple}, {"stdlib", ctx.tc.stdlibId},
        };
        nlohmann::json dirs = nlohmann::json::array();
        for (auto& d : ctx.plan.runtimeLibraryDirs) dirs.push_back(d.string());
        nlohmann::json legacyCaps = nlohmann::json::array();
        nlohmann::json providers = nlohmann::json::array();
        for (auto& [cap, prov] : ctx.plan.runtimeProviders)
        {
            legacyCaps.push_back({{"capability", cap},
                                  {"provider", prov.canonical()}});
            providers.push_back({{"capability", cap},
                                 {"provider", package_json(prov)}});
        }
        nlohmann::json requirements = nlohmann::json::array();
        for (auto const& requirement : ctx.plan.runtimeRequirements) {
            requirements.push_back({
                {"kind", requirement.kind},
                {"value", requirement.value},
                {"phase", requirement.phase},
                {"requester", package_json(requirement.requester)},
                {"required", requirement.required},
            });
        }
        nlohmann::json artifacts = nlohmann::json::array();
        for (auto const& artifact : ctx.plan.runtimeArtifacts) {
            artifacts.push_back({
                {"role", artifact.role},
                {"provider", package_json(artifact.provider)},
                {"path", artifact.path.lexically_normal().generic_string()},
                {"provenance", artifact.provenance},
                {"abi", artifact.abi},
                {"digest", artifact.digest},
                {"host_fingerprint", artifact.hostFingerprint},
                // A requirement must land on a THING, and the thing must be
                // the one that was declared. mcpp already enforces this for
                // the private libc; recording it per artifact makes a stale
                // binding visible instead of leaving `providers:` naming
                // something nobody checked.
                {"identity", std::string(
                    mcpp::build::runtime_validation::to_string(
                        mcpp::build::runtime_validation
                            ::artifact_identity_verdict(artifact)))},
            });
        }
        nlohmann::json binding = nlohmann::json::parse(
            mcpp::runtime::serialize_runtime_binding(
                ctx.plan.runtimeBinding), nullptr, false);
        if (binding.is_discarded()) binding = nlohmann::json::object();

        // ASKED OF THE PARSED TRIPLE, with the substring test kept only for a
        // spelling `parse` rejects. This field is the SECOND copy of a
        // derivation `mcpp.build.dist::format_for` already owns, and it had
        // the same defect: mcpp's canonical `aarch64-macos` contains neither
        // "apple" nor "darwin", so an explicit `--target aarch64-macos`
        // recorded `"elf"` while the native build on the same machine recorded
        // `"macho"` -- one report contradicting the other about one machine.
        std::string format = "elf";
        if (auto t = mcpp::toolchain::triple::parse(ctx.tc.targetTriple)) {
            format = std::string(mcpp::toolchain::triple::to_string(t->object_format()));
            std::ranges::transform(format, format.begin(),
                [](unsigned char c) { return std::tolower(c); });
            if (format == "mach-o") format = "macho";
        } else {
            auto triple = ctx.tc.targetTriple;
            std::ranges::transform(triple, triple.begin(),
                [](unsigned char c) { return std::tolower(c); });
            const bool pe = triple.find("windows") != std::string::npos
                         || triple.find("mingw") != std::string::npos;
            const bool macho = triple.find("darwin") != std::string::npos
                            || triple.find("apple") != std::string::npos;
            format = pe ? "pe" : macho ? "macho" : "elf";
        }
        // The ORDERED run-time search closure with provenance. Order is
        // semantics here, not presentation: it is what the loader will walk,
        // and the mutable SubOS farm sitting last is the invariant that keeps
        // libc resolving from the pinned payload. Recorded so "why does my GL
        // program find its driver" is answerable without readelf, and so a
        // regression in the ordering is visible to CI and to `mcpp why`.
        nlohmann::json closure = nlohmann::json::array();
        for (auto const& dir : ctx.plan.runtimeSearch) {
            closure.push_back({
                {"path", dir.path.generic_string()},
                {"origin", std::string(
                    mcpp::runtime::search::to_string(dir.origin))},
                {"machine_local",
                    mcpp::runtime::search::is_machine_local(dir.origin)},
            });
        }
        nlohmann::json search = {
            {"format", format},
            {"link_library", format == "pe" ? "libpath" : "library_path"},
            {"transitive_needed", format == "elf" ? "rpath_link" : "none"},
            {"runtime", format == "pe" ? "deploy"
                         : format == "macho" ? "loader_rpath" : "runpath"},
            {"closure", closure},
        };
        // #418 — the contract each ROLE actually got, after any downgrade.
        //
        // `CompileFlags::contractByRole` was written and never read: a valuable
        // observation with no way out of the process. Since #414 the shared
        // library role can legitimately end up on a different contract from the
        // binaries beside it, so "which one did my .so actually get?" is a
        // question a user has, and the only answer available was to run
        // `readelf` and infer.
        //
        // Recorded as the RESOLVED value, not the requested one — a request
        // that was downgraded is exactly the case worth being able to see.
        // `compute_flags` is pure in the plan; prepare does not otherwise hold
        // the result, and threading it through just for this would widen a
        // signature for one field.
        const auto roleFlags = mcpp::build::compute_flags(ctx.plan);
        nlohmann::json contracts = nlohmann::json::object();
        for (std::size_t i = 0; i < mcpp::build::dist::kRoleCount; ++i) {
            contracts[std::string(mcpp::build::dist::to_string(
                          static_cast<mcpp::build::dist::Role>(i)))] =
                std::string(mcpp::build::dist::to_string(roleFlags.contractByRole[i]));
        }

        // #634, X: the resolved dependency graph. One entry per package, the
        // root first: its identity as `runtime` records identities, every
        // request that reached it with the key as written and the table that
        // declared it, and for a library the link form with its reason. It is
        // what `mcpp why deps` prints, and what a test of a resolution rule
        // reads instead of a warning's wording.
        {
            nlohmann::json graphPackages = nlohmann::json::array();
            for (std::size_t i = 0; i < state.packages.size(); ++i)
                if (!state.withdrawnSlots.contains(i))
                    graphPackages.push_back(state.graph_package_entry(i, /*forBuildProgram=*/false, nullptr));
            j["graph"] = { {"packages", std::move(graphPackages)} };
        }

        // What sits beside the program, as the runtime placement resolver
        // decided it (mcpp.build.runtime_placement), with the kind of each
        // source and the C++ runtime set chosen. `mcpp pack` and `mcpp why
        // runtime` read the same decision; this is its record.
        nlohmann::json placement = nlohmann::json::array();
        for (auto const& d : roleFlags.runtimeDeploy) {
            using Origin = mcpp::build::BuildPlan::DeployFile::Origin;
            placement.push_back({
                {"dest", d.dest.generic_string()},
                {"sources", path_array(d.sources)},
                {"kind", d.origin == Origin::Derived   ? "derived"
                       : d.origin == Origin::Toolchain ? "toolchain" : "declared"},
            });
        }
        nlohmann::json crtSet = {
            {"rule", roleFlags.runtimeCrtPolicy},
            {"kind", roleFlags.runtimeCrtKind},
            {"version", roleFlags.runtimeCrtVersion},
        };
        j["runtime"] = {
            {"cxx_runtime_by_role", contracts},
            {"placement", std::move(placement)},
            {"crt_set", std::move(crtSet)},
            {"placement_notes", roleFlags.runtimeNotes},
            {"library_dirs", dirs},
            {"dlopen_libs", [&] {
                std::vector<std::string> sonames;
                for (auto const& d : ctx.plan.runtimeDlopenLibs)
                    if (std::ranges::find(sonames, d.soname) == sonames.end()) sonames.push_back(d.soname);
                return sonames;
            }()},
            {"capabilities", legacyCaps},
            {"binding", binding},
            {"requirements", requirements},
            {"artifacts", artifacts},
            {"providers", providers},
            {"link_intent", {
                {"libraries", ctx.plan.linkIntent.libraries},
                {"link_library_dirs",
                    path_array(ctx.plan.linkIntent.linkLibraryDirs)},
                {"transitive_needed_dirs",
                    path_array(ctx.plan.linkIntent.transitiveNeededDirs)},
                {"runtime_search_dirs",
                    path_array(ctx.plan.linkIntent.runtimeSearchDirs)},
                {"frameworks", ctx.plan.linkIntent.frameworks},
                {"deploy_files", path_array(ctx.plan.linkIntent.deployFiles)},
                {"deploy", [&] {
                    auto a = nlohmann::json::array();
                    for (auto const& d : ctx.plan.linkIntent.deploy) {
                        nlohmann::json e{{"from", d.from.generic_string()}, {"to", d.to}};
                        if (!d.name.empty()) e["name"] = d.name;
                        a.push_back(std::move(e));
                    }
                    return a;
                }()},
            }},
            {"search", search},
            {"validation", {
                {"status", format == "elf" ? "pending" : "not_exercised"},
                {"source", "post_link"},
                {"artifacts", nlohmann::json::array()},
            }},
        };
        // THE MSVC SYSROOT OF THE CLANG ROW: which toolset and SDK the build
        // compiled against, and where each came from. Absent on every other
        // row, so a reader can tell "not this row" from "not recorded".
        if (!ctx.plan.toolchain.base.msvc.toolsDir.empty()) {
            const auto& tcr = ctx.plan.toolchain;
            j["msvc_toolset"] = {
                {"version", tcr.base.msvc.toolsVersion},
                {"origin",  tcr.base.msvc.origin},
                {"product", tcr.base.msvc.product},
                {"root",    tcr.base.msvc.toolsDir.generic_string()},
            };
            j["windows_sdk"] = {
                {"version", tcr.base.msvc.sdkVersion},
                {"root",    tcr.base.msvc.sdkRoot.generic_string()},
            };
        }
        // THE TARGET BASE AND THE EXECUTION HOST (design 2026-10-23 §4.10).
        // Present on every build, so "the ecosystem's base" is a value a
        // reader sees rather than an absence it has to interpret.
        {
            namespace tb = mcpp::toolchain::base;
            const auto& b = ctx.plan.toolchain.base;
            nlohmann::json dirs = nlohmann::json::array();
            for (auto const& d : b.runtimeDirs) dirs.push_back(d.generic_string());
            j["base"] = {
                {"form", std::string(tb::form_name(b.form))},
                {"statement", b.text},
                {"address", std::string(tb::address_name(b.address))},
                {"runtime", std::string(tb::runtime_name(b.runtime))},
                {"root", b.root.generic_string()},
                {"c_abi", {{"impl", b.libc}, {"version", b.libcVersion}}},
                {"multiarch", b.multiarch ? b.multiarchTuple : std::string{}},
                {"loader", b.loader.generic_string()},
                {"runtime_dirs", std::move(dirs)},
                {"identity", b.identity},
            };
            j["execution"] = {
                {"run_under", ctx.runUnder},
                {"origin", ctx.runUnderOrigin},
            };
        }
        // WHERE EACH SOURCE CAME FROM (mcpp#755): the decision record, one
        // entry per subject, as `mcpp why` reads it. Added beside the other
        // keys; no reader keys on `schema_version`.
        {
            nlohmann::json sources = nlohmann::json::array();
            for (auto const& d : ctx.sources) {
                nlohmann::json e = {
                    {"subject", d.subject}, {"value", d.value},
                    {"class", std::string(source_class_name(d.cls))},
                    {"origin", {{"kind", d.originKind}, {"file", d.originFile},
                                {"line", d.originLine}, {"key", d.originKey}}},
                    {"decidedFor", d.decidedFor},
                    {"considered", d.considered},
                };
                sources.push_back(std::move(e));
            }
            j["sources"] = std::move(sources);
        }
        std::error_code ec;
        std::filesystem::create_directories(ctx.plan.outputDir, ec);
        // The `Finished` line of a build that skips prepare reads the summary
        // from here, beside the steps record the fast path already reads.
        {
            auto summary = sources_summary(ctx.sources);
            std::filesystem::create_directories(ctx.plan.state_dir(), ec);
            auto sp = ctx.plan.state_dir() / "sources.summary";
            if (summary.empty()) std::filesystem::remove(sp, ec);
            else if (std::ofstream so(sp); so) so << summary << "\n";
            ec.clear();
        }
        // A toolchain named by path can change in place; the fast paths
        // compare what is recorded here (mcpp#755).
        {
            auto stampPath = ctx.plan.outputDir / "local-toolchain.stamp";
            if (ctx.tc.localRoot.empty()) {
                std::filesystem::remove(stampPath, ec);
            } else {
                // Replaced whole: plans that share the directory each write it
                // (design 2026-11-27 §3.7.1), and a fast path reads it.
                std::string st;
                auto put = [&](const std::filesystem::path& p) {
                    std::error_code fe;
                    const auto size = std::filesystem::file_size(p, fe);
                    const auto time = std::filesystem::last_write_time(p, fe);
                    // The same two spellings the fast path compares against.
                    st += std::format("{}\t{}\t{}\n", static_cast<std::uint64_t>(size),
                                      static_cast<std::int64_t>(time.time_since_epoch().count()), p.string());
                };
                put(ctx.tc.binaryPath);
                for (auto const& [role, p] : ctx.tc.toolOverrides) put(p);
                // The launcher prefixes every compile, the build programs' too
                // (design 2026-11-27 §3.1.1): it is one of the programs.
                if (!ctx.tc.launcher.empty()) put(ctx.tc.launcher);
                mcpp::home::write_replacing(stampPath, st);
            }
            ec.clear();
        }
        write_resolution(ctx.plan, j.dump(2) + "\n");
    }
}

} // namespace mcpp::build
