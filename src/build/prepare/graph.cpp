// graph.cpp -- P4b: the dependency worklist, the resolved graph and the
// package-cycle check.

module mcpp.build.prepare;
import :state;
import mcpp.libs.path_identity;

import mcpp.build.prepare_inputs;

import std;
import mcpp.diag;
import mcpp.log;
import mcpp.build.engine_package;
import mcpp.build.refusal;
import mcpp.provider;
import mcpp.provider.select;
import mcpp.provider.address_set;
import mcpp.build.version_floor;
import mcpp.home;
import mcpp.effects;
import mcpp.manifest;
import mcpp.pm.package_manifest;   // a workspace member's inheritance
import mcpp.source_kind;
import mcpp.modgraph.glob;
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
import mcpp.build.plan;
import mcpp.build.flags;          // compute_flags — the per-role contracts (#418)
import mcpp.build.graph_shape;  // #407: the graph says which mode wrote it
import mcpp.build.build_program;
import mcpp.build.directives;   // directive table: mark / fold_private_tail
import mcpp.build.backend;      // BuildOptions for the tool sub-build
import mcpp.build.ninja;        // make_ninja_backend — driving that sub-build
import mcpp.config;
import mcpp.toolchain.post_install;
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
import mcpp.project;

namespace mcpp::build {

// STEP FUNCTIONS (mcpp#722 / T6). The preamble closures below that
// captured only `state`, or nothing, are ordinary file-scope functions:
// statements moved verbatim, only their header changed (a name and a
// return type in place of `auto x = [&](...) {`, and an explicit
// `PrepareState& state` parameter where the body used to capture it).
// Internal linkage: these names belong to this file, not to
// mcpp.build.prepare's surface.

static std::vector<std::string> propagateLinkFlags(
        PrepareState& state,
        const std::filesystem::path& depRoot,
        const mcpp::manifest::Manifest& depManifest)
{
        // Word by word (SPEC-004 §8, #703): see normalized_dependency_ldflags.
        // In a workspace plan the pooled list serves the units no member owns
        // (a dependency's shared library); a member's units link with its own
        // closure's flags, which the plan reads from each package (§15).
        auto added = normalized_dependency_ldflags(depRoot, depManifest.buildConfig.ldflags);
        for (auto const& f : added) state.m->buildConfig.ldflags.push_back(f);
        return added;
}

static void removeLinkFlags(PrepareState& state, const std::vector<std::string>& flags) {
        auto& ldflags = state.m->buildConfig.ldflags;
        for (auto const& flag : flags) {
            auto pos = std::find(ldflags.begin(), ldflags.end(), flag);
            if (pos != ldflags.end()) ldflags.erase(pos);
        }
}

void withdraw_link_flags(PrepareState& state, std::size_t p) {
        for (auto const& [key, rec] : state.resolved)
            if (rec.depIndex + 1 == p) removeLinkFlags(state, rec.linkFlagsAdded);
}


    // Stage 2a — feature-activated optional dependencies. Static file-scope
    // functions (mcpp#722 / T6 split), not local lambdas as originally
    // written: the GCC 16 modules bug this comment used to warn about
    // ("failed to load pendings for __normal_iterator") is triggered by an
    // EXPORTED declaration's reachable set including a std::map
    // instantiation; a `static` function has no external linkage and is
    // never reachable from mcpp.build.prepare's exported interface, so it
    // cannot pollute the BMI the bug reads from. Verified by a full build
    // (mcpp itself, GCC 16.1): every consumer of this module still
    // compiles clean.
static std::vector<std::string> activateFeatures(
        const mcpp::manifest::Manifest& pm,
        const std::vector<std::string>& requested,
        bool seedDefault = true) {
        return feature_closure(pm, requested, seedDefault); // single shared implementation
}

static std::string dependencySourceOf(const mcpp::manifest::DependencySpec& s) {
        if (s.inheritWorkspace) return std::string("workspace = true");
        if (s.isPath()) {
            auto norm = std::filesystem::path(s.path).lexically_normal().generic_string();
            while (norm.size() > 1 && norm.back() == '/') norm.pop_back();
            return std::format("path = \"{}\"", norm);
        }
        if (s.isGit())
            return std::format("git = \"{}\", {} = \"{}\"", s.git,
                               s.gitRefKind.empty() ? "rev" : s.gitRefKind, s.gitRev);
        return std::format("version = \"{}\"", s.version);
}

    // What the comparison is made on. The message shows the declaration as it
    // was written; the judgement drops the whitespace inside a constraint, so
    // the two declarations are compared on what they mean.
static std::string dependencySourceKey(const mcpp::manifest::DependencySpec& s) {
        auto spelled = dependencySourceOf(s);
        if (!s.inheritWorkspace && !s.isPath() && !s.isGit())
            std::erase_if(spelled, [](char c) { return c == ' ' || c == '\t'; });
        return spelled;
}

    // Merge a manifest's active feature-deps into its `dependencies` map so the
    // worklist below pulls them like any normal dep. A top-level dep of the same
    // key is never overwritten; deps declared only under a feature appear only
    // when that feature is active. `seedDefault` carries consumer-side
    // `default-features = false` (#242): when a consumer opts out of this dep's
    // default set, feature-deps behind the default pseudo-feature stay dormant.
    //
    // A RESTATEMENT NAMES THE SAME SOURCE OR IS REFUSED (#647 E4.2). The grammar
    // asks a `[feature-deps]` entry to restate its dependency's source, and the
    // merge below takes only the additive fields from it, so a restatement
    // that names another path, repository or version was dropped without a
    // word, under `--strict` too: the tool came from the declaration in effect
    // while the manifest said it came from somewhere else. The comparison runs
    // against `dependencies` after the conditional fold, so a row's replacement
    // (#634 A1) is the declaration a restatement is held to.
    //
    // TWO SPELLINGS OF ONE SOURCE ARE ONE SOURCE. The comparison below decides
    // whether a restatement names something else, so it has to be made on what
    // the two declarations MEAN, not on their bytes: a path is normalised, and
    // a version constraint is compared with its whitespace removed, because
    // `">= 1.2.0"` and `">=1.2.0"` are one constraint and the manifest that
    // spells them differently built on 2026.9.15.2. A gate added for #647 E4.2
    // must refuse a restatement that names another source, and nothing else.
std::expected<void, std::string> merge_feature_deps_into(
        const mcpp::manifest::Manifest& pm,
        std::map<std::string, mcpp::manifest::DependencySpec>& dependencies,
        const std::vector<std::string>& features,
        bool skipMutexMembers) {
        if (pm.featureDeps.empty()) return {};
        for (auto const& f : features) {
            if (skipMutexMembers && is_mutex_group_member(pm, f)) continue;
            auto it = pm.featureDeps.find(f);
            if (it == pm.featureDeps.end()) continue;
            for (auto const& [k, spec] : it->second) {
                auto [pos, fresh] = dependencies.try_emplace(k, spec);
                if (fresh) continue;
                if (!pos->second.inheritWorkspace && !spec.inheritWorkspace) {
                    const auto inEffect = dependencySourceOf(pos->second);
                    const auto restated = dependencySourceOf(spec);
                    if (dependencySourceKey(pos->second) != dependencySourceKey(spec))
                        return std::unexpected(std::format(
                            "[feature-deps.{}] of '{}' restates the dependency '{}' "
                            "with {}, while the declaration in effect on this row "
                            "names {}.\n"
                            "       One dependency has one source, so the "
                            "restatement would be ignored.\n"
                            "       fix: restate the same source ({}), or declare "
                            "'{}' only under the feature.",
                            f, pm.package.name, k, restated, inEffect, inEffect, k));
                }
                // #359: the key already exists unconditionally, and dropping
                // the feature's spec here loses REQUESTS the feature exists to
                // make. gRPC is the shape: it depends on compat.protobuf
                // always, and its `codegen` feature has to add
                // `tools = ["protoc"], reexport = true` to that same edge —
                // which is precisely what must NOT be paid for by a consumer
                // who did not ask for codegen, so moving it to the
                // unconditional entry is not an option either.
                //
                // Additive fields merge; identity fields (version/path/git) do
                // not, keeping "a conditional section never silently
                // overrides an unconditional one" intact. Same rule the
                // per-edge feature request already follows.
                auto& dst = pos->second;
                for (auto const& t : spec.tools)
                    if (std::find(dst.tools.begin(), dst.tools.end(), t)
                        == dst.tools.end())
                        dst.tools.push_back(t);
                for (auto const& f2 : spec.features)
                    if (std::find(dst.features.begin(), dst.features.end(), f2)
                        == dst.features.end())
                        dst.features.push_back(f2);
                dst.hostModule = dst.hostModule || spec.hostModule;
                dst.hostModuleDeclared = dst.hostModuleDeclared || spec.hostModuleDeclared;
                dst.reexport   = dst.reexport   || spec.reexport;
            }
        }
        return {};
}

static std::expected<void, std::string> mergeActiveFeatureDeps(
        mcpp::manifest::Manifest& pm,
        const std::vector<std::string>& requested,
        bool seedDefault = true,
        bool skipMutexMembers = true) {
        if (pm.featureDeps.empty()) return {};
        return merge_feature_deps_into(pm, pm.dependencies,
                                      activateFeatures(pm, requested, seedDefault),
                                      skipMutexMembers);
}

    // #243: dep/feat forwarding. When a resolved package's feature F is active,
    // it may forward features to its dependencies (Cargo `[features] F =
    // ["dep/feat"]`). Injecting the forwarded feature into the child's request
    // BEFORE the child is pushed onto the worklist makes BOTH consumption points
    // observe it: resolution (mergeActiveFeatureDeps reads the child's
    // spec.features) and activation (recordDependencyEdge stores spec.features on
    // the P->D edge, which aggregatedRequest unions and apply() activates).
    // Transitive forwarding rides the BFS forward edge (root -> mid -> leaf).
static void injectForwards(
        const mcpp::manifest::Manifest& parent,
        const std::vector<std::string>& parentActive,
        const std::string& childKey,
        mcpp::manifest::DependencySpec& childSpec,
        bool skipMutexMembers = false) {
        if (parent.featureForwards.empty()) return;
        for (auto const& f : parentActive) {
            if (skipMutexMembers && is_mutex_group_member(parent, f)) continue;
            auto it = parent.featureForwards.find(f);
            if (it == parent.featureForwards.end()) continue;
            for (auto const& [depKey, depFeat] : it->second) {
                if (depKey != childKey) continue;
                if (std::find(childSpec.features.begin(), childSpec.features.end(),
                              depFeat) == childSpec.features.end())
                    childSpec.features.push_back(depFeat);
            }
        }
}

static bool declaresDependencyKey(const mcpp::manifest::Manifest& pm,
                                  const std::string& key) {
        auto inFeatureDeps = [&](const auto& byFeature) {
            for (auto const& [f, deps] : byFeature)
                if (deps.contains(key)) return true;
            return false;
        };
        if (pm.dependencies.contains(key) || pm.devDependencies.contains(key)
            || pm.buildDependencies.contains(key) || inFeatureDeps(pm.featureDeps))
            return true;
        for (auto const& cc : pm.conditionalConfigs)
            if (cc.dependencies.contains(key) || cc.devDependencies.contains(key)
                || cc.buildDependencies.contains(key)
                || inFeatureDeps(cc.featureDeps))
                return true;
        return false;
}

    // #243: a forward whose active feature targets a dependency that is not
    // declared is a manifest bug — name it instead of silently dropping. Only
    // active features' forwards are checked (lazy, like the
    // unknown-requested-feature gate at ~2875).
    //
    // THE VALIDATOR ASKS WHAT THE FORWARD LANGUAGE DEFINES: IS THE KEY DECLARED
    // IN ANY DEPENDENCY TABLE OF THIS MANIFEST, ON ANY ROW, UNDER ANY FEATURE
    // (#647 E4.1). It used to look in `dependencies` and `devDependencies`
    // only, while `injectForwards` applies a forward to the build-dependency
    // edge as well, so a forward along `[build-dependencies]` was applied and
    // reported as undeclared in the same run, and `--strict` refused a build
    // whose forward had worked. A key declared only for another row, or only
    // under an inactive feature, is declared: on this row the forward reaches
    // no edge and does nothing, which is what a portable manifest means by it.
std::expected<void, std::string> validateForwards(
        PrepareState& state,
        const mcpp::manifest::Manifest& parent,
        const std::vector<std::string>& parentActive,
        std::string_view parentName) {
        for (auto const& f : parentActive) {
            auto it = parent.featureForwards.find(f);
            if (it == parent.featureForwards.end()) continue;
            for (auto const& [depKey, depFeat] : it->second) {
                if (declaresDependencyKey(parent, depKey)) continue;
                auto msg = std::format(
                    "feature '{}' of '{}' forwards to dependency '{}' (as "
                    "'{}/{}') which no dependency table declares ([dependencies], "
                    "[build-dependencies], [dev-dependencies] or [feature-deps], "
                    "on any row)", f, parentName, depKey, depKey, depFeat);
                if (state.overrides.strict) return std::unexpected(msg);
                mcpp::diag::warning("features/forwarding", msg);
            }
        }
        return {};
}

    // `ResolvedRecord::sourceRef` for a given declaration — see the field's
    // comment. Computed from what was AUTHORED, not from a network round
    // trip: a `branch` reference is compared by name here, and the two
    // clones it may eventually resolve to are a question `resolveSemver`-style
    // ANSWERING code, not this IDENTITY code, would have to ask.
// A key that names another identity than the manifest it reaches declares
// (D14): recorded once per consumer and key, and judged after the walk.
static void note_key_adoption(PrepareState& state, const WorkItem& item, const ResolvedKey& written,
                              const ResolvedKey& declared) {
    const auto consumer = packageIndexForConsumer(item.consumerDepIndex);
    for (auto const& a : state.keyAdoptions)
        if (a.consumerPackage == consumer && a.key == item.name) return;
    const auto& s = item.spec;
    const auto source = s.isGit()
        ? std::format("{{ git = \"{}\", {} = \"{}\" }}", s.git, s.gitRefKind, s.gitRev)
        : std::format("{{ path = \"{}\" }}", std::filesystem::path(s.path).generic_string());
    state.keyAdoptions.push_back({ .key = item.name, .written = written, .declared = declared,
                                   .consumerPackage = consumer,
                                   .example = std::format("{}.{} = {}", declared.ns, declared.shortName, source),
                                   .bare = s.namespaceOmitted });
}

// An archive's member as a source (D12): the archive by its sha256 and the
// member's directory relative to the copy's root, so the copies of one archive
// that several entries unpack apart name one source.
static std::string archive_member_ref(const PrepareState::SourceArchive& a, const std::filesystem::path& rel) {
    return std::format("archive:{}/{}", a.sha256, rel.lexically_normal().generic_string());
}

// The archive member the package in `slot` is, when it was read from an archive.
static std::optional<std::string> slot_archive_ref(const PrepareState& state, std::size_t slot) {
    const auto a = state.archiveOfSlot.find(slot);
    if (a == state.archiveOfSlot.end() || slot + 1 >= state.packages.size()) return std::nullopt;
    const auto rel = mcpp::libs::path_identity::beneath(state.packages[slot + 1].root, a->second.root);
    if (!rel) return std::nullopt;
    return archive_member_ref(a->second, *rel);
}

static std::string sourceRefOf(
        PrepareState& state,
        const std::string& kind,
        const mcpp::manifest::DependencySpec& s,
        const WorkItem& item) {
        if (kind == "git") {
            return std::format("{}#{}={}", s.git, s.gitRefKind, s.gitRev);
        }
        if (kind == "path") {
            std::filesystem::path p = s.path;
            auto base = item.resolveRoot.empty() ? *state.root : item.resolveRoot;
            if (p.is_relative()) p = base / p;
            // Inside the archive its consumer was read from, a path names the
            // archive's member (D12), not the copy's directory.
            if (auto a = state.archiveOfSlot.find(item.consumerDepIndex); a != state.archiveOfSlot.end())
                if (auto rel = mcpp::libs::path_identity::beneath(p, a->second.root))
                    return archive_member_ref(a->second, *rel);
            return mcpp::libs::path_identity::key(mcpp::libs::path_identity::resolved(p));
        }
        // "version": the constraint as authored; empty means unconstrained,
        // matching `addrset::unify`'s treatment of a bare-name claim.
        return item.originalConstraint.empty() ? std::string("*") : item.originalConstraint;
}

// The worklist's per-item locals that cross a step boundary within one
// iteration (mcpp#722 / T6) -- the PrepareState pattern one level deeper:
// a phase-local struct passed by reference to the steps of ONE worklist
// item, the way the phase itself is passed PrepareState. Each field is
// a local the original single-function loop body declared once and read
// again in a later part of the same iteration.
struct WorklistItemCtx {
    WorkItem item;
    std::string sourceKind;
    ResolvedKey key;
    // The commit a `git` dependency resolved to, carried out of the clone
    // branch below for the cache identity.
    std::string sourceCommit;
    // The repository member a `git` dependency selected; empty for the
    // repository's root package (#649 E7).
    std::string gitMember;
    std::filesystem::path gitMemberCloneRoot;
    std::filesystem::path dep_root;
    std::optional<mcpp::manifest::Manifest> dep_manifest;
    // The request is by version for an identity the root declared otherwise.
    bool rootHeld = false;
    // A program's request took the version the build holds (§21 A1).
    bool held = false;
};


// The identity a root declaration already holds for a dependency's request
// by version, under the request's namespace, or the default namespace and none
// for a bare name; nothing when the root declares no such package, or the
// request is the root's own.
static std::optional<ResolvedKey>
root_held_identity(PrepareState& state, const WorkItem& item) {
    if (!item.spec.isVersion() || state.declaredByRoot(item.consumerDepIndex)) return std::nullopt;
    const std::string shortName = item.spec.shortName.empty() ? item.name : item.spec.shortName;
    std::vector<std::string> namespaces;
    if (!item.spec.namespace_.empty()) namespaces.push_back(item.spec.namespace_);
    else namespaces = { std::string(mcpp::pm::kDefaultNamespace), std::string{} };
    for (auto const& ns : namespaces)
        if (auto it = state.resolved.find(ResolvedKey{ ns, shortName });
            it != state.resolved.end() && it->second.fromRoot && it->second.source != "version")
            return it->first;
    return std::nullopt;
}

static std::expected<void, std::string>
step4b_resolve_identity(PrepareState& state, WorklistItemCtx& ctx) {
    auto& item = ctx.item;

        const auto& name = item.name;
        auto& spec = item.spec;

        mcpp::pm::compat::normalize_nested_namespace(
            spec.namespace_, spec.shortName, spec.legacyDottedKey);
        if (spec.legacyDottedKey) {
            // COMPAT(quoted-dotted-dependency-key): one TOML key, read as the selector its dots spell (mcpp#904);
            // not reported where the quoted key is the only spelling of a package beside its parent or child.
            if (!spec.quotingRequired)
                state.reportCompatUseInstead("quoted-dotted-dependency-key", packageIndexForConsumer(item.consumerDepIndex),
                                             std::format("{} \"{}\"", spec.declaredIn, name),
                                             std::format("the key unquoted, `{} = ...`", name));
            spec.candidates = {{
                .namespace_ = spec.namespace_,
                .shortName = spec.shortName,
            }};
        }

        // THE ROOT'S OVERRIDE (T2): a dependency's request for a package the
        // root declares `override = true` takes the root's source.
        step4b_apply_root_override(state, item);

        // A VERSION THE ROOT HAS ALREADY ANSWERED FOR. A dependency's request
        // by version for an identity the root declared by path or git is
        // overridden by the root's declaration (row 4 below), whatever the
        // index holds; it is not the index's to select or pin. Asked of the
        // index first, a package the index does not carry yet -- the case a
        // root pins a checkout for, ahead of a release -- refused the build
        // with "no package found for exact selector" (measured: openkal-musl's
        // `openkal-ld = "0.1.0"` under `cfg(os = "openkal")` against a root's
        // git checkout of it). The root's checkout still answers the
        // requirement, at the conflict below.
        if (auto held = root_held_identity(state, item)) {
            spec.namespace_ = held->ns;
            spec.shortName = held->shortName;
            spec.candidates = {{ .namespace_ = held->ns, .shortName = held->shortName }};
            ctx.rootHeld = true;
        } else if (auto r = state.selectDependencyCandidate(spec, name); !r) {
            return std::unexpected(r.error());
        }
        // A root's declaration (a selected member's included) states the
        // identity it selected, for its readers: the lock names, the record.
        for (auto* mf : state.rootDeclarationManifests(item.consumerDepIndex)) {
            if (auto it = mf->dependencies.find(name); it != mf->dependencies.end()) {
                it->second.namespace_ = spec.namespace_;
                it->second.shortName = spec.shortName;
                it->second.candidates = spec.candidates;
            }
        }

        // A `path` edge that stays inside a git clone this graph already
        // resolved names the same git source at the same commit (#649 E7):
        // a member's `spike.fw = { path = ".." }` reaches the repository the
        // application pinned by revision, and is that package rather than a
        // second, path-sourced declaration of it. Only the clone root itself
        // and its `[workspace] members` are mapped; any other directory keeps
        // being an ordinary path.
        if (spec.isPath() && !state.gitCloneBySource.empty()) {
            std::filesystem::path p = spec.path;
            auto base = item.resolveRoot.empty() ? *state.root : item.resolveRoot;
            if (p.is_relative()) p = base / p;
            for (auto const& [src, clone] : state.gitCloneBySource) {
                const auto beneath = mcpp::libs::path_identity::beneath(p, clone.root);
                if (!beneath) continue;
                const auto rel = beneath->generic_string();
                bool mapped = rel == ".";
                if (!mapped) {
                    if (auto rm = mcpp::manifest::load(clone.root / "mcpp.toml");
                        rm && rm->workspace.present)
                        for (auto const& member : rm->workspace.members)
                            if (std::filesystem::path(member).lexically_normal()
                                    .generic_string() == rel)
                                mapped = true;
                }
                if (!mapped) continue;
                spec.path.clear();
                spec.git = clone.url;
                spec.gitRefKind = clone.refKind;
                spec.gitRev = clone.ref;
                break;
            }
        }

        // THE BUILD PROGRAMS' GRAPH TAKES EACH PACKAGE AT THE VERSION THE BUILD
        // THAT ASKED RESOLVED (mcpp#797): one package, one version, across the
        // two graphs, as the lock records it.
        if (!state.overrides.resolution_pins.empty() && !spec.isPath() && !spec.isGit()) {
            const auto shortName = spec.shortName.empty() ? name : spec.shortName;
            const auto k = spec.namespace_.empty() ? shortName : spec.namespace_ + "." + shortName;
            if (auto pin = state.overrides.resolution_pins.find(k);
                pin != state.overrides.resolution_pins.end())
                spec.version = "=" + pin->second;
        }
        if (auto r = step4b_pin_to_platform_group(state, item, name, spec); !r) return r;
        // A PROGRAM TAKES A VERSION THE BUILD ALREADY HOLDS WHERE ITS OWN
        // REQUESTS ALLOW (§21 A1): the one it holds, or the newest another
        // program or the target resolved that its requests admit, so a build
        // without a conflict keeps the versions, and the build programs'
        // identities, it had when the two shared one resolution.
        if (!ctx.rootHeld && !item.scope.empty() && spec.isVersion())
            if (auto held = held_version_for(state, item, spec, name)) {
                spec.version = *held;
                ctx.held = true;
            }
        // Pin SemVer constraint before dedup/fetch.
        if (!ctx.rootHeld)
            if (auto r = state.resolveSemver(spec, name); !r) {
                return std::unexpected(r.error());
            }

        auto& key = ctx.key;
        key = ResolvedKey{
            spec.namespace_,
            spec.shortName.empty() ? name : spec.shortName,
        };
        // A PATCHED LIBRARY IS ANOTHER LIBRARY (design 2026-11-02 §14.1): the
        // patch set is part of the identity, so its source, build and cache are
        // its own, and an edge without patches is the unpatched package.
        if (!spec.patches.empty()) {
            if (spec.isPath())
                return std::unexpected(std::format(
                    "dependency '{}' (requested by {}) is a path and carries patches: a "
                    "path dependency is a tree its consumer already owns, so a change to "
                    "it is made in the tree", name, item.requestedBy));
            auto digest = mcpp::pm::patch::set_digest(spec.patches);
            if (!digest)
                return std::unexpected(std::format("dependency '{}' (requested by {}): {}",
                                                   name, item.requestedBy, digest.error()));
            spec.patchesDigest = *digest;
            key.variant = *digest;
        }
        key.scope = item.scope;
        auto& sourceKind = ctx.sourceKind;
        sourceKind =
            spec.isPath()    ? "path"
            : spec.isGit()    ? "git"
            : "version";
        // A second key over a source that is already resolved takes the
        // identity resolved there; its manifest is not loaded again.
        if (sourceKind != "version") {
            const auto source = sourceRefOf(state, sourceKind, spec, item);
            // A key naming another package of the same repository is that
            // member, not a second key over the root's identity (#649 E7).
            bool namesMember = false;
            if (sourceKind == "git")
                if (auto clone = state.gitCloneBySource.find(source);
                    clone != state.gitCloneBySource.end())
                    namesMember = state.gitMemberDeclaring(clone->second.root, key).has_value();
            auto unscoped = key;
            unscoped.scope.clear();
            if (auto bySource = state.identityBySource.find(source);
                !namesMember && bySource != state.identityBySource.end()
                && !(bySource->second == unscoped)) {
                const auto& existing = *any_record_of(state, bySource->second);
                const auto& declaring = state.declaringManifest.at(bySource->second);
                if (!declaring.namespaceDeclared) {
                    return std::unexpected(std::format(
                        "one source is reached as two packages: '{}' names it {} "
                        "and '{}' names it {}, and its manifest '{}' declares no "
                        "namespace, so each key gives it its own identity and "
                        "its modules would be compiled twice.\n"
                        "       fix: declare `namespace` in '{}', or write the "
                        "same key in both places.",
                        existing.requestedBy, state.qualifiedKey(bySource->second),
                        item.requestedBy, state.qualifiedKey(key),
                        declaring.path, declaring.path));
                }
                note_key_adoption(state, item, key, bySource->second);
                state.reportAdoption(item, key, bySource->second);
                key = bySource->second;
                key.scope = item.scope;
                state.stateAdoptedIdentity(item, key);
            }
        }

    return {};
}

// THE PROJECT'S WAY OUT OF AN IRRECONCILABLE PAIR (T3): the line that chooses
// one version for the whole graph, ready to copy into the root's manifest.
static std::string override_hint(const ResolvedKey& key, std::string_view a, std::string_view b) {
    const auto name = key.ns.empty() ? key.shortName : key.ns + "." + key.shortName;
    return std::format("\n       Or choose one version for the whole graph in the root's mcpp.toml:\n"
                       "           {} = {{ version = \"{}\", override = true }}   # or \"{}\"",
                       name, a, b);
}

// THE REQUESTS A SLOT'S MANIFEST MAKES OF THE RESOLUTION THAT REACHED IT: its
// dependencies as that side's row reads them (SPEC-004 §4.8), a selected
// member's development dependencies, and its build dependencies as the
// requests of its own build program, which resolves in the next wave (§21 A1).
// A version a merge puts in the slot is walked here as the first was: the
// merge's own walk read `[dependencies]` alone, without the row, the forwards
// or the build program, so the new version's build dependencies were never
// asked and a program's requests lost their side.
static std::expected<void, std::string>
step4b_walk_slot(PrepareState& state, const WorkItem& item, std::size_t selfIdx, const std::string& label,
                 const std::filesystem::path& root, const std::optional<std::filesystem::path>& selectedMember) {
    auto& dm = *state.dep_manifests[selfIdx];
    // #243: this dep's active features are forwarded to ITS children before
    // they are pushed, from the same closure inputs as mergeActiveFeatureDeps
    // (the features its edges asked, forwards included), so activation agrees
    // with resolution.
    std::vector<std::string> depActive;
    if (auto requested = state.depFeatureRequests.find(selfIdx); requested != state.depFeatureRequests.end())
        depActive = feature_closure(dm, requested->second.first, requested->second.second);
    if (auto fe = validateForwards(state, dm, depActive, dm.package.name); !fe)
        return std::unexpected(fe.error());
    // `--features <dependency>/<feature>` for a selected member: a forward
    // of that member, applied to its edges as the root's are.
    auto forwarded = [&](const std::string& childKey, mcpp::manifest::DependencySpec childSpec) {
        injectForwards(dm, depActive, childKey, childSpec, /*skipMutexMembers=*/true);
        if (!selectedMember) return childSpec;
        auto fw = state.memberCliForwards.find(*selectedMember);
        if (fw == state.memberCliForwards.end()) return childSpec;
        for (auto const& [depKey, depFeat] : fw->second)
            if (depKey == childKey && std::ranges::find(childSpec.features, depFeat) == childSpec.features.end())
                childSpec.features.push_back(depFeat);
        return childSpec;
    };
    // The side that reached the package reads its tables by its own row; the
    // other side's requests are made when that side first asks for the
    // package (`step4b_walk_other_side`).
    if (state.depSidesWalked.size() <= selfIdx) state.depSidesWalked.resize(selfIdx + 1, 0);
    state.depSidesWalked[selfIdx] |= item.buildOnly ? kHostSide : kTargetSide;
    if (!item.scope.empty()) state.scopesWalked.insert({selfIdx, item.scope});
    auto side = side_requests(state, dm, item.buildOnly);
    if (!side) return std::unexpected(side.error());
    for (auto const& [childName, childSpec] : side->dependencies)
        state.worklist.push_back(side_item(*side, childName, forwarded(childName, childSpec), label, selfIdx,
                                           root, item));
    // A selected member's `[dev-dependencies]` under `mcpp test`, as a root's:
    // its own, and never walked into its dependencies' tests.
    if (selectedMember && state.includeDevDeps)
        for (auto const& [childName, childSpec] : dm.devDependencies) {
            auto childReq = forwarded(childName, childSpec);
            state.worklist.push_back({childName, childReq, label + " (dev-dep)", childReq.version, selfIdx,
                                      root, /*devOnly=*/true, item.buildOnly});
            state.worklist.back().scope = item.scope;
        }
    // A dependency's own `[build-dependencies]` --- the only channel through
    // which a package speaks about what IT needs at build time; both live
    // channels (`tools`, `host-module`) are written by the consumer on an edge.
    // Build-only however the package was reached: a library's build dependency
    // has no business in its consumer's binary either.
    const auto program = program_scope(label);
    open_program_scope(state, program, item.scope);
    for (auto const& [childName, childSpec] : side->buildDependencies) {
        auto childReq = forwarded(childName, childSpec);
        state.worklist.push_back({childName, childReq, label + " (build-dep)", childReq.version, selfIdx, root,
                                  item.devOnly, /*buildOnly=*/true, /*fromBuildTable=*/true});
        state.worklist.back().scope = program;
    }
    return {};
}

// A PROGRAM'S RECORD THAT LEAVES ITS SLOT (§21 A1): the slot's link flags stay
// with a resolution that still holds it; a slot none holds leaves the build,
// with its flags and the requests of its build program.
static void leave_slot(PrepareState& state, std::map<ResolvedKey, ResolvedRecord>::iterator it) {
    const auto depIndex = it->second.depIndex;
    const auto scope = it->first.scope;
    const auto program = program_scope(record_label(it->first, it->second));
    auto flags = std::move(it->second.linkFlagsAdded);
    state.resolved.erase(it);
    for (auto& [k, r] : state.resolved)
        if (r.depIndex == depIndex) {
            r.linkFlagsAdded.insert(r.linkFlagsAdded.end(), flags.begin(), flags.end());
            return;
        }
    if (std::ranges::any_of(state.dependencyEdges, [&](const DependencyEdge& e) {
            return e.dependencyPackageIndex == depIndex + 1 && e.scope != scope;
        }))
        return;
    removeLinkFlags(state, flags);
    state.withdrawnSlots.insert(depIndex + 1);
    withdraw_program(state, program);
}

// A RECORD THE MERGE MOVES TO ANOTHER VERSION IN ITS OWN SLOT: the dep is
// fetched again at the merged version and replaces the earlier slot in
// dep_manifests / packages, so the build plan sees only one version (old
// include_dir entries are evicted, the new manifest's appended); the build
// program of the version that leaves leaves with it, and the new manifest is
// walked as the first was.
static std::expected<void, std::string>
step4b_replace_slot_version(PrepareState& state, WorklistItemCtx& ctx,
                            std::map<ResolvedKey, ResolvedRecord>::iterator it, const std::string& merged) {
    auto& item = ctx.item;
    auto& name = item.name;
    auto& spec = item.spec;
    auto& key = ctx.key;
    mcpp::ui::info("Merged",
        std::format("{}{}{} {} ⨯ {} → v{}",
            key.ns, key.ns.empty() ? "" : ".", key.shortName,
            it->second.version, spec.version, merged));
    withdraw_program(state, program_scope(record_label(key, it->second)));
    auto reloaded = state.loadVersionDep(name, key.ns, key.shortName, merged);
    if (!reloaded) return std::unexpected(reloaded.error());
    auto& [newRoot, newManifest] = *reloaded;

    // Name match against the re-loaded manifest.
    {
        const std::string& expectedShort =
            spec.shortName.empty() ? name : spec.shortName;
        // Also accept the fully-qualified form (ns.short) since
        // synthesize_from_xpkg_lua may set package.name to the
        // composite name for backward compat.
        auto expectedComposite = spec.namespace_.empty()
            ? std::string{}
            : std::format("{}.{}", spec.namespace_, expectedShort);
        const bool nameOk =
            newManifest.package.name == expectedShort
            || newManifest.package.name == name
            || (!expectedComposite.empty()
                && newManifest.package.name == expectedComposite);
        if (!nameOk) {
            return std::unexpected(std::format(
                "dependency '{}' (merged to v{}) resolved to "
                "package '{}' (mismatch with declared name '{}')",
                name, merged, newManifest.package.name,
                expectedShort));
        }
    }
    if (newManifest.package.namespace_.empty()) {
        newManifest.package.namespace_ = key.ns.empty()
            ? std::string(mcpp::pm::kDefaultNamespace) : key.ns;
    }
    newManifest.package.sourceProvenance = std::format(
        "index+{}@{}", state.cache_index_name(key.ns), merged);
    // Its feature-deps by the features the slot's edges asked, as
    // the first version's were merged before its walk.
    const auto& [slotFeatures, slotSeeded] = state.depFeatureRequests.try_emplace(
        it->second.depIndex, spec.features, spec.defaultFeatures).first->second;
    if (auto fm = mergeActiveFeatureDeps(newManifest, slotFeatures, slotSeeded); !fm)
        return std::unexpected(fm.error());

    removeLinkFlags(state, it->second.linkFlagsAdded);
    auto linkFlagsAdded = propagateLinkFlags(state, newRoot, newManifest);

    // Replace in dep_manifests + packages. depIndex is the slot
    // in dep_manifests; packages = [main, dep_0, dep_1, …], so
    // packages[depIndex+1] is the same dep.
    *state.dep_manifests[it->second.depIndex] = std::move(newManifest);
    auto mergedPackage =
        makePackageRoot(state, newRoot, *state.dep_manifests[it->second.depIndex]);
    if (!mergedPackage) return std::unexpected(mergedPackage.error());
    state.packages[it->second.depIndex + 1] = std::move(*mergedPackage);
    // The version merged to is read from its own archive (D12).
    if (auto a = state.archiveOfRoot.find(newRoot.lexically_normal()); a != state.archiveOfRoot.end())
        state.archiveOfSlot.insert_or_assign(it->second.depIndex, a->second);
    else
        state.archiveOfSlot.erase(it->second.depIndex);
    if (auto sm = sync_mutex_group_target_manifest(state, it->second.depIndex + 1); !sm)
        return std::unexpected(sm.error());
    recordDependencyEdge(state, item.consumerDepIndex,
                         it->second.depIndex + 1,
                         spec, item.fromBuildTable, name, item.targetRowOnly, item.scope,
                         item.mutexGroupInstance);

    it->second.version            = merged;
    it->second.linkFlagsAdded     = std::move(linkFlagsAdded);
    if (it->second.depIndex < state.dep_cache_identities.size())
        state.dep_cache_identities[it->second.depIndex].version = merged;

    // Walk the *new* manifest's tables so their constraints feed
    // future merges. Already-resolved children dedup via the
    // resolved map.
    const auto selfIdx = it->second.depIndex;
    if (state.isProgramOnlyPackage(*state.dep_manifests[selfIdx]) && spec.artifacts.empty()) return {};
    return step4b_walk_slot(state, item, selfIdx, record_label(key, it->second), newRoot, std::nullopt);
}

static std::expected<void, std::string>
step4b_identity_version_merge(PrepareState& state, WorklistItemCtx& ctx,
                               std::map<ResolvedKey, ResolvedRecord>::iterator it) {
    auto& item = ctx.item;
    auto& name = item.name;
    auto& spec = item.spec;
    auto& key = ctx.key;
    auto& sourceKind = ctx.sourceKind;

                // SemVer merge attempt: AND-combine the two original
                // constraint strings and ask the index for a single version
                // satisfying both. Same-major caret/tilde/exact pairs that
                // overlap converge here; cross-major or otherwise
                // unsatisfiable pairs fall through to a hard error (a future
                // PR adds multi-version mangling as a Level-1 fallback).
                auto cfg = state.get_cfg(true);
                if (!cfg) return std::unexpected(cfg.error());

                // A program's requests together admit a version another
                // resolution holds: it is the merge (§21 A1, `held_version_for`).
                auto merged = ctx.held
                    ? std::expected<std::string, std::string>(spec.version)
                    : mcpp::pm::try_merge_semver(
                          key.ns, key.shortName,
                          effective_constraint(state, it->first, it->second),
                          request_constraint(item),
                          state.index_route(*cfg), *state.targetPlatform);
                if (!merged) {
                    // Level 1 fallback: multi-version mangling. Two
                    // versions can't be reconciled by SemVer, but they
                    // can coexist in the same build if we mangle the
                    // secondary copy's module name and rewrite the one
                    // consumer that asked for it. The primary keeps its
                    // authored module name so consumers that don't care
                    // about the secondary see no churn.
                    //
                    // MVP scope (these limits surface as clear errors):
                    //   * The conflicting consumer must be a dep, not
                    //     the main package — main-package mangling
                    //     would mean rewriting user-authored sources,
                    //     which is too surprising for a fallback path.
                    //     Only `kMainConsumer`: a selected member reaches here
                    //     only when two members pin two versions, which one
                    //     plan builds by mangling (not `declaredByRoot`).
                    //   * The secondary version must be a leaf (no own
                    //     transitive deps) — recursive mangling is
                    //     deferred to a follow-up.
                    // A BUILD DEPENDENCY IS NOT RENAMED (design 2026-11-15
                    // N29). It is a module of a build program, which the
                    // rename does not rewrite: the program that asked keeps
                    // importing the authored name, and the stage of its
                    // package's sources -- a data package has none -- failed
                    // with a message about the package rather than about the
                    // two requests (a project asking for mcpp:plugins 0.21.0
                    // over a platform that asks for 0.20.0).
                    // ONE PROGRAM, ONE VERSION (§21 A4): the requests of one
                    // build program's resolution disagree, and the message names
                    // the program. Two programs never reach here; each resolves
                    // its own `[build-dependencies]` closure.
                    if (item.fromBuildTable || !key.scope.empty()) {
                        return std::unexpected(std::format(
                            "build dependency '{}{}{}' has irreconcilable versions in {}:\n"
                            "  '{}', resolved for these requests:{}\n"
                            "  '{}' (constraint '{}') requested by '{}'\n"
                            "SemVer merge: {}\n"
                            "A build dependency is a module of a build program, and a program "
                            "loads one version of it. Align the program's requests on one version{}.",
                            key.ns, key.ns.empty() ? "" : ".", key.shortName,
                            scope_display(key.scope),
                            it->second.version, requests_of(state, it->first, it->second),
                            spec.version, request_constraint(item), item.requestedBy,
                            merged.error(),
                            state.platform.active
                                ? std::format(", or select the release of {} that carries the "
                                              "version you need", state.platform.display())
                                : std::string())
                            + override_hint(key, it->second.version, spec.version));
                    }
                    if (item.consumerDepIndex == kMainConsumer) {
                        return std::unexpected(std::format(
                            "dependency '{}{}{}' has irreconcilable versions:\n"
                            "  '{}', resolved for these requests:{}\n"
                            "  '{}' (constraint '{}') requested by '{}'\n"
                            "SemVer merge: {}\n"
                            "Multi-version mangling can't help here — the conflict "
                            "involves the main package directly. Pin one version "
                            "explicitly in your mcpp.toml.",
                            key.ns, key.ns.empty() ? "" : ".", key.shortName,
                            it->second.version, requests_of(state, it->first, it->second),
                            spec.version, request_constraint(item), item.requestedBy,
                            merged.error())
                        + override_hint(key, it->second.version, spec.version));
                    }

                    auto loaded = state.loadVersionDep(name, key.ns, key.shortName, spec.version);
                    if (!loaded) return std::unexpected(loaded.error());
                    auto& [secondaryRoot, secondaryManifest] = *loaded;

                    if (!secondaryManifest.dependencies.empty()) {
                        return std::unexpected(std::format(
                            "dependency '{}{}{}' has irreconcilable versions:\n"
                            "  '{}' requested by '{}'\n"
                            "  '{}' requested by '{}'\n"
                            "Multi-version mangling fallback only handles leaf "
                            "secondaries in 0.0.3 — but the secondary v{} declares "
                            "its own dependencies, which would need recursive "
                            "mangling. Pin one version explicitly, or wait for "
                            "the recursive-mangling extension.",
                            key.ns, key.ns.empty() ? "" : ".", key.shortName,
                            it->second.version, it->second.requestedBy,
                            spec.version, item.requestedBy,
                            spec.version)
                        + override_hint(key, it->second.version, spec.version));
                    }

                    // THE RENAME'S BOUNDARY (design 2026-10-28 §8.2): it renames
                    // C++ modules and nothing else, so it separates two versions
                    // only when their whole interface is named modules. A package
                    // that exports a header directory, or provides a target-side
                    // layer, has C names and link symbols the rename cannot touch:
                    // two of them meet in one link, or in one include path, at a
                    // place that names neither (measured with two openkal
                    // releases in one graph). Refused here, naming both requests.
                    {
                        const bool headers = !secondaryManifest.buildConfig.includeDirs.empty();
                        const bool layer = std::ranges::any_of(secondaryManifest.provides,
                            [](const std::string& c) { return c.starts_with("mcpp:"); });
                        if (headers || layer)
                            return std::unexpected(std::format(
                                "dependency '{}{}{}' has irreconcilable versions:\n"
                                "  '{}' requested by '{}'\n"
                                "  '{}' requested by '{}'\n"
                                "Two versions cannot share one build: the package {}, and a "
                                "renamed copy keeps those names, so they would collide in the "
                                "link or in the include path. Align the requests on one version "
                                "(pin it in your mcpp.toml){}.",
                                key.ns, key.ns.empty() ? "" : ".", key.shortName,
                                it->second.version, it->second.requestedBy,
                                spec.version, item.requestedBy,
                                layer ? "provides a target-side layer" : "exports a header directory",
                                state.platform.active
                                    ? std::format(", or select the release of {} that carries the "
                                                  "version you need", state.platform.display())
                                    : std::string())
                        + override_hint(key, it->second.version, spec.version));
                    }
                    // Module names are authored API and are not required to
                    // mirror package identity. Discover every provided module
                    // root from the secondary's source text, then rewrite the
                    // same map in both the secondary and its consumer.
                    auto moduleNames = declared_modules_for(
                        secondaryRoot, secondaryManifest);
                    // The two branches above name both versions and who asked
                    // for them; this one used to report only that the package
                    // declares no named C++ module, which is a true statement
                    // about a package the reader never asked to be staged. A
                    // C package -- compat.vulkan-runtime is one -- reaches
                    // here whenever a manifest pins one version of it and
                    // another dependency asks for a second, and the message
                    // has to say that before it says anything about modules.
                    if (!moduleNames) return std::unexpected(std::format(
                        "dependency '{}{}{}' has irreconcilable versions:\n"
                        "  '{}' requested by '{}'\n"
                        "  '{}' requested by '{}'\n"
                        "Multi-version mangling cannot separate them: {}.\n"
                        "A package with no named C++ module has nothing to "
                        "rewrite, so the two requests must agree. Align the "
                        "pin in your mcpp.toml with the version the other "
                        "dependency asks for.",
                        key.ns, key.ns.empty() ? "" : ".", key.shortName,
                        it->second.version, it->second.requestedBy,
                        spec.version, item.requestedBy,
                        moduleNames.error())
                        + override_hint(key, it->second.version, spec.version));
                    std::map<std::string, std::string> rename;
                    for (auto const& module : *moduleNames) {
                        rename.emplace(module,
                            mcpp::pm::mangle_name(module, spec.version));
                    }
                    const auto& moduleName = moduleNames->front();
                    const auto& mangledModule = rename.at(moduleName);
                    const std::string mangledPackage = mcpp::pm::mangle_name(
                        key.shortName, spec.version);

                    // Stage layout:
                    //   <root>/target/.mangled/<consumerPkg>/<dep>__<version>/    ← rewritten secondary source
                    //   <root>/target/.mangled/<consumerPkg>/__self__/             ← rewritten consumer source
                    auto& consumerManifest = *state.dep_manifests[item.consumerDepIndex];
                    auto consumerRoot      = state.packages[item.consumerDepIndex + 1].root;
                    // Under the write root, not the source root: the stage
                    // is build output, and BuildOverrides::work_dir promises
                    // that everything the build writes moves with it.
                    auto stageBase         = state.workRoot / "target" / ".mangled"
                                             / consumerManifest.package.name;
                    auto secStage          = stageBase
                                             / std::format("{}__{}", key.shortName, spec.version);
                    auto consumerStage     = stageBase / "__self__";

                    if (auto r = stage_with_rewrite(secondaryRoot, secStage,
                                                     secondaryManifest, rename); !r)
                        return std::unexpected(r.error());
                    if (auto r = stage_with_rewrite(consumerRoot, consumerStage,
                                                     consumerManifest, rename); !r)
                        return std::unexpected(r.error());

                    // Re-anchor the consumer's PackageRoot at its staged copy
                    // so the modgraph scanner picks up the rewritten imports.
                    state.packages[item.consumerDepIndex + 1].root = consumerStage;

                    // Record the staged secondary as a brand-new dep entry
                    // under its mangled name, so future encounters of this
                    // exact (ns, mangled) pair dedup cleanly. The original
                    // primary entry (it->second) is untouched.
                    auto stagedManifest = secondaryManifest;
                    // Give the staged package a distinct atomic identity too;
                    // authored module names remain independent and are carried
                    // exclusively by the rename map above.
                    stagedManifest.package.name = mangledPackage;
                    if (stagedManifest.package.namespace_.empty()) {
                        stagedManifest.package.namespace_ = key.ns.empty()
                            ? std::string(mcpp::pm::kDefaultNamespace) : key.ns;
                    }
                    stagedManifest.package.sourceProvenance = std::format(
                        "index+{}@{}", state.cache_index_name(key.ns), spec.version);
                    // Absolutize secondary's include_dirs against its original
                    // install root so the staged copy still finds headers.
                    for (auto& inc : stagedManifest.buildConfig.includeDirs) {
                        if (inc.is_relative()) inc = secondaryRoot / inc;
                    }
                    for (auto& inc : stagedManifest.buildConfig.includeDirsAfter) {
                        if (inc.is_relative()) inc = secondaryRoot / inc;
                    }

                    state.dep_manifests.push_back(
                        std::make_unique<mcpp::manifest::Manifest>(std::move(stagedManifest)));
                    state.dep_cache_identities.push_back({
                        .indexName   = state.cache_index_name(key.ns),
                        .packageName = mangledPackage,
                        .version     = spec.version,
                        .sourceKind  = "version",
                    });
                    const auto depPackageIndex = state.packages.size();
                    auto secPackage = makePackageRoot(state, secStage, *state.dep_manifests.back());
                    if (!secPackage) return std::unexpected(secPackage.error());
                    state.packages.push_back(std::move(*secPackage));
                    recordDependencyEdge(state, item.consumerDepIndex, depPackageIndex,
                                         spec, item.fromBuildTable, name, item.targetRowOnly, item.scope,
                                         item.mutexGroupInstance);
                    auto linkFlagsAdded = propagateLinkFlags(state, secStage, *state.dep_manifests.back());

                    ResolvedKey mangledKey{key.ns, mangledPackage};
                    state.resolved[mangledKey] = ResolvedRecord{
                        .version           = spec.version,
                        .constraint        = item.originalConstraint,
                        .requestedBy       = item.requestedBy,
                        .source            = "version",
                        .sourceRef         = item.originalConstraint.empty()
                                                 ? std::string("*") : item.originalConstraint,
                        // The mangling fallback refuses a main-package
                        // participant earlier (see the branch's comment
                        // above), so this record's requester is always a
                        // dependency.
                        .fromRoot          = false,
                        .devOnly           = item.devOnly,
                        .depIndex          = state.dep_manifests.size() - 1,
                        .linkFlagsAdded    = std::move(linkFlagsAdded),
                    };

                    mcpp::ui::info("Mangled",
                        std::format("{} v{} ↔ v{} → {} (cross-major fallback)",
                            moduleName, it->second.version, spec.version,
                            mangledModule));
                    return {};
                }

                // The request joins the record, so future merges AND with it
                // as well; the group's constraint goes with it.
                note_request(state, it->second, item);

                if (*merged == it->second.version) {
                    // The existing pin already satisfies the new constraint —
                    // no re-fetch needed; just record this consumer edge.
                    recordDependencyEdge(state, item.consumerDepIndex,
                                         it->second.depIndex + 1,
                                         spec, item.fromBuildTable, name, item.targetRowOnly, item.scope,
                                         item.mutexGroupInstance);
                    return {};
                }

                // The version this resolution leaves takes the requests it made
                // here with it (§21 A1).
                supersede_version(state, key, it->second);
                // A PROGRAM'S RECORD THAT MOVES LEAVES A SLOT OTHERS HOLD, OR
                // TAKES ONE ANOTHER RESOLUTION HOLDS (§21 A1): the target or
                // another program keeps the version it has, and this program
                // takes the merged one, in the slot that holds it or in one of
                // its own; the request is resolved again at that version, and
                // the edges the program made follow it (finish_scope_move). Two
                // slots of one version (an in-place merge onto a version held
                // elsewhere) would build that version's program twice.
                if (!key.scope.empty() && (slot_held_elsewhere(state, it->second.depIndex, key)
                                           || version_held_elsewhere(state, key, *merged))) {
                    PrepareState::ScopeMove move{it->second.depIndex + 1, it->second.constraintsBy};
                    state.scopeMoves[key] = std::move(move);
                    leave_slot(state, it);
                    WorkItem again = item;
                    again.spec.version = *merged;
                    again.originalConstraint = "=" + *merged;
                    state.worklist.push_front(std::move(again));
                    return {};
                }
                return step4b_replace_slot_version(state, ctx, it, *merged);
}

// The sides of a package's dependency table and the requests each makes are
// in graph_requests.cpp (SPEC-004 §4.8).
// A side's requests of a package it has not yet asked. The first walk of a
// package made the requests of the side that reached it; a request from the
// other side makes that side's here, so a package first reached by a build
// program and then by the target has its dependencies asked for the target as
// well, where the platform's version group binds them.
static std::expected<void, std::string>
step4b_walk_other_side(PrepareState& state, std::size_t depIndex, const WorkItem& item) {
    if (depIndex >= state.dep_manifests.size() || !state.dep_manifests[depIndex]) return {};
    if (state.depSidesWalked.size() <= depIndex) state.depSidesWalked.resize(depIndex + 1, 0);
    const unsigned char side = item.buildOnly ? kHostSide : kTargetSide;
    // A slot no walk has marked is one of the paths that walk no children
    // (a package of programs, a mangled secondary): it stays unwalked.
    if (state.depSidesWalked[depIndex] == 0) return {};
    // The target walks a table once; each build program walks it once for its
    // own resolution (§21 A1).
    if (item.scope.empty() ? (state.depSidesWalked[depIndex] & side) != 0
                           : state.scopesWalked.contains({depIndex, item.scope}))
        return {};
    std::string label = state.dep_manifests[depIndex]->package.name;
    for (auto const& [k, r] : state.resolved)
        if (r.depIndex == depIndex) {
            label = record_label(k, r);
            break;
        }
    const auto root = depIndex + 1 < state.packages.size() ? state.packages[depIndex + 1].root
                                                          : std::filesystem::path{};
    return step4b_walk_slot(state, item, depIndex, label, root, std::nullopt);
}

// A LATER EDGE THAT ASKS MORE FEATURES OF A RESOLVED PACKAGE (mcpp#897). The
// package was walked with the features its first edge asked; the union of its
// edges is what it is built with, so the feature-deps and the forwards of each
// feature that only a later edge activates are walked now, as the first walk
// would have walked them. Measured: `v` selected as a member and reached by
// `s` with `x` compiled `x`'s sources while `x`'s feature-deps never reached
// the graph.
static std::expected<void, std::string>
step4b_widen_features(PrepareState& state, std::size_t depIndex, const WorkItem& item,
                      const mcpp::manifest::DependencySpec& spec) {
    if (depIndex >= state.dep_manifests.size()) return {};
    auto requested = state.depFeatureRequests.find(depIndex);
    if (requested == state.depFeatureRequests.end()) return {};
    auto& [features, seeded] = requested->second;
    std::vector<std::string> wider = features;
    for (auto const& f : spec.features)
        if (std::ranges::find(wider, f) == wider.end()) wider.push_back(f);
    const bool widerSeed = seeded || spec.defaultFeatures;
    if (wider == features && widerSeed == seeded) return {};
    auto& dm = *state.dep_manifests[depIndex];
    const auto before = feature_closure(dm, features, seeded);
    const auto after = feature_closure(dm, wider, widerSeed);
    features = std::move(wider);
    seeded = widerSeed;
    if (after == before) return {};
    if (auto fe = validateForwards(state, dm, after, dm.package.name); !fe)
        return std::unexpected(fe.error());
    const auto previous = dm.dependencies;
    if (auto fm = mergeActiveFeatureDeps(dm, features, seeded); !fm)
        return std::unexpected(fm.error());
    if (depIndex + 1 < state.packages.size()) {
        state.packages[depIndex + 1].manifest.dependencies = dm.dependencies;
        if (auto sm = sync_mutex_group_target_manifest(state, depIndex + 1); !sm)
            return std::unexpected(sm.error());
    }
    std::string label = dm.package.name;
    for (auto const& [k, r] : state.resolved)
        if (r.depIndex == depIndex) {
            label = std::format("{}{}{}@{}", k.ns, k.ns.empty() ? "" : ".", k.shortName,
                                r.source == "version" ? r.version : r.source);
            break;
        }
    const auto root = depIndex + 1 < state.packages.size() ? state.packages[depIndex + 1].root
                                                          : std::filesystem::path{};
    for (auto const& [childName, childSpec] : dm.dependencies) {
        auto was = previous.find(childName);
        auto now = childSpec;
        auto then = was == previous.end() ? childSpec : was->second;
        injectForwards(dm, after, childName, now, /*skipMutexMembers=*/true);
        injectForwards(dm, before, childName, then, /*skipMutexMembers=*/true);
        if (was != previous.end() && now.features == then.features && now.tools == then.tools)
            continue;
        state.worklist.push_back({childName, now, label, now.version, depIndex, root,
                                  item.devOnly, item.buildOnly});
        state.worklist.back().scope = item.scope;
    }
    return {};
}

// Whether a request of one kind names the archive member the record of the
// other kind holds (D12): a path edge inside an index archive and the record of
// a version whose payload is that member, or a request by version whose
// constraint admits the version of a path record's member and whose entry for
// that version is the same archive.
static bool archive_member_answers(PrepareState& state, const WorklistItemCtx& ctx,
                                   const ResolvedRecord& rec) {
    const auto& item = ctx.item;
    if (ctx.sourceKind == "path" && rec.source == "version") {
        const auto held = slot_archive_ref(state, rec.depIndex);
        return held && *held == sourceRefOf(state, "path", item.spec, item);
    }
    constexpr std::string_view kArchive = "archive:";
    if (ctx.sourceKind != "version" || rec.source != "path" || !rec.sourceRef.starts_with(kArchive)
        || rec.depIndex >= state.dep_manifests.size() || !state.dep_manifests[rec.depIndex])
        return false;
    const auto& version = state.dep_manifests[rec.depIndex]->package.version;
    if (!item.originalConstraint.empty()) {
        const auto req = mcpp::version_req::parse_req(item.originalConstraint);
        const auto ver = mcpp::version_req::parse_version(version);
        if (!req || !ver || !mcpp::version_req::matches(*req, *ver)) return false;
    }
    const auto sha = rec.sourceRef.substr(kArchive.size(), rec.sourceRef.find('/') - kArchive.size());
    const auto lua = state.readStrictLuaForCandidate({
        .namespace_ = ctx.key.ns.empty() ? std::string(mcpp::pm::kDefaultNamespace) : ctx.key.ns,
        .shortName = ctx.key.shortName });
    if (!lua) return false;
    return std::ranges::any_of(mcpp::manifest::list_xpkg_version_entries(*lua, *state.targetPlatform),
        [&](const auto& e) { return e.version == version && e.sha256 == sha; });
}

static std::expected<void, std::string>
step4b_handle_already_resolved(PrepareState& state, WorklistItemCtx& ctx,
                                std::map<ResolvedKey, ResolvedRecord>::iterator it) {
    auto& item = ctx.item;
    auto& name = item.name;
    auto& spec = item.spec;
    auto& key = ctx.key;
    auto& sourceKind = ctx.sourceKind;

            if (sourceKind == "version" && it->second.depIndex < state.dep_manifests.size()
                && state.dep_manifests[it->second.depIndex])
                step4b_note_exact_pin(state, item, *state.dep_manifests[it->second.depIndex]);
            if (auto r = step4b_walk_other_side(state, it->second.depIndex, item); !r) return r;
            // A package is dev-only until some non-dev consumer wants it. Order
            // of arrival must not decide, so this is an AND over every request.
            it->second.devOnly = it->second.devOnly && item.devOnly;
            // ONE ARCHIVE MEMBER BY VERSION AND BY PATH (D12, mcpp#1098): a
            // path edge inside an index archive and a request by version whose
            // entry is that archive name one source; the slot that holds it
            // answers both, as for two requests of one kind.
            if (it->second.source != sourceKind && archive_member_answers(state, ctx, it->second)) {
                if (it->second.depIndex + 1 < state.packages.size())
                    recordDependencyEdge(state, item.consumerDepIndex, it->second.depIndex + 1,
                                         spec, item.fromBuildTable, name, item.targetRowOnly, item.scope,
                                         item.mutexGroupInstance);
                return step4b_widen_features(state, it->second.depIndex, item, spec);
            }
            // Conflict detection: a KIND clash (`path`/`git`/`version` differ).
            // Rows 4 and 5 of the decision table in the 2026-09-13-630 record
            // §2.2. Two non-root requesters keep the outright refusal (row
            // 5); when the root is a party, its declaration wins instead
            // (row 4) — a whole-graph choice of WHICH checkout an identity
            // resolves to is exactly the kind of decision
            // `DependencySpec::linkage` already reserves to the root's own
            // edges (dep_spec.cppm).
            if (it->second.source != sourceKind) {
                const bool existingIsRoot = it->second.fromRoot;
                const bool incomingIsRoot = state.declaredByRoot(item.consumerDepIndex);

                if (!existingIsRoot && !incomingIsRoot) {
                    return std::unexpected(std::format(
                        "dependency '{}{}{}' is requested as both a {} dep "
                        "(by '{}') and a {} dep (by '{}'). Pick one.\n"
                        "       declare '{}{}{}' in the root to settle it.",
                        key.ns, key.ns.empty() ? "" : ".", key.shortName,
                        it->second.source, it->second.requestedBy,
                        sourceKind, item.requestedBy,
                        key.ns, key.ns.empty() ? "" : ".", key.shortName));
                }
                // Two selected members, each a root: refused, naming both.
                if (it->second.fromSelectedMember && incomingIsRoot && item.consumerDepIndex
                    != kMainConsumer && it->second.requestedBy != item.requestedBy)
                    return std::unexpected(state.twoMembersRefusal(key,
                        std::format("a {} dep by '{}'", it->second.source, it->second.requestedBy),
                        std::format("a {} dep by '{}'", sourceKind, item.requestedBy)));
                if (incomingIsRoot && !existingIsRoot) {
                    // FIFO SEEDING MAKES THIS UNREACHABLE. Every root-declared
                    // identity is pushed onto `worklist` before this loop
                    // starts; a transitive dependency's request is pushed
                    // onto the BACK of the same deque while the loop runs.
                    // The root's own entry for any identity is therefore
                    // always dequeued — and resolved — before any
                    // dependency's request for that identity can arrive. If
                    // this branch is ever reached, the invariant broke
                    // upstream (the seed reordered, or a new seed source was
                    // added after the loop starts): refusing and naming the
                    // invariant is safer than silently letting whichever side
                    // arrived first win, which is the accident #630 reports.
                    return std::unexpected(std::format(
                        "internal: dependency '{}{}{}': the root's "
                        "declaration arrived after '{}' had already resolved "
                        "it. This is unreachable under first-in-first-out "
                        "worklist seeding; please report this as an mcpp "
                        "engine defect.",
                        key.ns, key.ns.empty() ? "" : ".", key.shortName,
                        it->second.requestedBy));
                }

                // The root already holds this identity (existingIsRoot); the
                // incoming, non-root declaration is overridden. When the
                // OVERRIDDEN declaration is a version requirement, it is
                // still a promise about the graph and is checked against
                // what the root's checkout actually is — the same
                // Holds/Violated test `addrset::unify` runs for a tool pin
                // (address_set.cppm).
                if (sourceKind == "version") {
                    const std::string winnerVersion = it->second.source == "version"
                        ? it->second.version
                        : (it->second.depIndex < state.dep_manifests.size()
                               ? state.dep_manifests[it->second.depIndex]->package.version
                               : std::string{});
                    auto req = mcpp::version_req::parse_req(item.originalConstraint);
                    auto ver = mcpp::version_req::parse_version(winnerVersion);
                    // An unparseable requirement or checkout version is
                    // reported as an override below rather than refused: a
                    // refusal manufactured from ignorance is worse than the
                    // silent override it would be preventing (the same
                    // reasoning `addrset::check` states for an unparseable
                    // spelling).
                    if (req && ver && !mcpp::version_req::matches(*req, *ver)) {
                        return std::unexpected(std::format(
                            "'{}{}{}' is pinned to {} (version {}) by '{}', "
                            "and '{}' requires {}.\n"
                            "       One checkout of a package is used, so the "
                            "two cannot both hold.\n"
                            "       fix: relax the requirement, or point the "
                            "root's pin at a checkout satisfying it.",
                            key.ns, key.ns.empty() ? "" : ".", key.shortName,
                            it->second.sourceRef, winnerVersion,
                            it->second.requestedBy,
                            item.requestedBy, item.originalConstraint));
                    }
                }

                mcpp::diag::warning("dependency/source-override", std::format(
                    "'{}{}{}' is declared as a {} dep (by '{}', {}) and as a "
                    "{} dep (by '{}', {}); the root's declaration wins.",
                    key.ns, key.ns.empty() ? "" : ".", key.shortName,
                    it->second.source, it->second.requestedBy, it->second.sourceRef,
                    sourceKind, item.requestedBy,
                    sourceKind == "version" ? item.originalConstraint
                                            : sourceRefOf(state, sourceKind, spec,
                                                          item)),
                    std::format("declare '{}{}{}' in the root to choose the other.",
                        key.ns, key.ns.empty() ? "" : ".", key.shortName));

                if (it->second.depIndex + 1 < state.packages.size()) {
                    recordDependencyEdge(state, item.consumerDepIndex,
                                         it->second.depIndex + 1,
                                         spec, item.fromBuildTable, name, item.targetRowOnly, item.scope,
                                         item.mutexGroupInstance);
                }
                return step4b_widen_features(state, it->second.depIndex, item, spec);
            }
            if (sourceKind == "version" && it->second.version != spec.version) {
                if (auto r = step4b_identity_version_merge(state, ctx, it); !r)
                    return std::unexpected(r.error());
                return {};
            }
            // SAME kind, possibly DIFFERENT reference: two `git` declarations
            // of different rev/tag/branch, or two `path` declarations of
            // different directories. Row 3 of the decision table (`version`
            // vs `version` is handled above and never reaches here). Before
            // this comparison existed, the second declaration's reference was
            // never even read — the record kept no `path`/`gitRev`, so there
            // was nothing to compare, and the winner was whichever request
            // happened to be dequeued first (the #630 "accident of queue
            // order").
            if (sourceKind != "version") {
                const std::string incomingRef =
                    sourceRefOf(state, sourceKind, spec, item);
                if (incomingRef != it->second.sourceRef) {
                    const bool existingIsRoot = it->second.fromRoot;
                    const bool incomingIsRoot = state.declaredByRoot(item.consumerDepIndex);
                    if (incomingIsRoot && !existingIsRoot) {
                        // See the identical comment in the kind-clash branch
                        // above: unreachable under FIFO seeding, and refused
                        // by name rather than silently swapped in.
                        return std::unexpected(std::format(
                            "internal: dependency '{}{}{}': the root's "
                            "declaration arrived after '{}' had already "
                            "resolved it. This is unreachable under "
                            "first-in-first-out worklist seeding; please "
                            "report this as an mcpp engine defect.",
                            key.ns, key.ns.empty() ? "" : ".", key.shortName,
                            it->second.requestedBy));
                    }
                    // Two selected members, as in the kind clash above.
                    if (it->second.fromSelectedMember && incomingIsRoot && item.consumerDepIndex
                        != kMainConsumer && it->second.requestedBy != item.requestedBy)
                        return std::unexpected(state.twoMembersRefusal(key,
                            std::format("{} '{}' by '{}'", sourceKind, it->second.sourceRef,
                                        it->second.requestedBy),
                            std::format("{} '{}' by '{}'", sourceKind, incomingRef,
                                        item.requestedBy)));
                    // The already-resolved record wins either way: it is the
                    // root's (existingIsRoot) or it is simply the first one
                    // dequeued (neither party is the root). Both are "the
                    // first requester" in the sense row 3 states — the root
                    // is dequeued before any transitive request under FIFO
                    // seeding, so "the root wins" and "the first dequeued
                    // wins" never disagree about WHICH record already sits in
                    // `resolved`.
                    mcpp::diag::warning("dependency/source-override", std::format(
                        "'{}{}{}' is declared as {} '{}' (by '{}') and as {} "
                        "'{}' (by '{}'); {} wins.",
                        key.ns, key.ns.empty() ? "" : ".", key.shortName,
                        sourceKind, it->second.sourceRef, it->second.requestedBy,
                        sourceKind, incomingRef, item.requestedBy,
                        existingIsRoot && !incomingIsRoot
                            ? std::string("the root's declaration")
                            : std::format("'{}', declared first",
                                          it->second.requestedBy)),
                        std::format("declare '{}{}{}' in the root to choose "
                                    "the other.",
                            key.ns, key.ns.empty() ? "" : ".", key.shortName));
                }
            }
            // Same key, same version (or compatible path/git) — already
            // processed; still record the dependency edge before skipping.
            // Usage propagation is per edge, not per unique package: two
            // consumers can need the same dep's public surface even though
            // the dep itself is fetched/scanned once.
            if (it->second.depIndex + 1 < state.packages.size()) {
                recordDependencyEdge(state, item.consumerDepIndex,
                                     it->second.depIndex + 1,
                                     spec, item.fromBuildTable, name, item.targetRowOnly, item.scope,
                                     item.mutexGroupInstance);
            }
            return step4b_widen_features(state, it->second.depIndex, item, spec);
    return {};
}

// ONE SLOT PER PACKAGE AND VERSION, ONE RECORD PER RESOLUTION (§21 A1). A
// request of a resolution that holds no record of the package, answered by the
// version or the source another resolution already holds, takes that slot: the
// target's request a program resolved first, or a program's request the target
// or another program answered. Nothing is fetched again, and the slot's table
// is walked once for this resolution. Returns whether it did.
static std::expected<bool, std::string>
step4b_adopt_slot(PrepareState& state, WorklistItemCtx& ctx) {
    auto& item = ctx.item;
    const auto& key = ctx.key;
    const auto& spec = item.spec;
    const std::string source = ctx.sourceKind == "version" ? std::string{}
        : sourceRefOf(state, ctx.sourceKind, spec, item);
    const ResolvedRecord* held = nullptr;
    for (auto const& [k, r] : state.resolved) {
        if (k.scope == key.scope || k.ns != key.ns || k.shortName != key.shortName
            || k.variant != key.variant || r.source != ctx.sourceKind)
            continue;
        if (ctx.sourceKind == "version" ? r.version != spec.version : r.sourceRef != source) continue;
        held = &r;
        break;
    }
    if (!held) return false;
    const std::size_t depIndex = held->depIndex;
    ResolvedRecord rec;
    rec.version = held->version;
    rec.requestedBy = item.requestedBy;
    rec.source = held->source;
    rec.sourceRef = held->sourceRef;
    rec.fromRoot = state.declaredByRoot(item.consumerDepIndex);
    rec.fromSelectedMember = item.consumerDepIndex != kMainConsumer && rec.fromRoot;
    rec.overridden = rec.fromRoot && spec.override_;
    rec.devOnly = item.devOnly;
    rec.depIndex = depIndex;
    rec.patches = held->patches;
    rec.patchesDeclared = held->patchesDeclared;
    rec.patchesOrigin = held->patchesOrigin;
    if (ctx.sourceKind == "version") note_request(state, rec, item);
    state.resolved[key] = std::move(rec);
    if (depIndex + 1 < state.packages.size())
        recordDependencyEdge(state, item.consumerDepIndex, depIndex + 1, spec, item.fromBuildTable,
                             item.name, item.targetRowOnly, item.scope, item.mutexGroupInstance);
    finish_scope_move(state, key, depIndex + 1);
    if (ctx.sourceKind == "version" && depIndex < state.dep_manifests.size() && state.dep_manifests[depIndex])
        step4b_note_exact_pin(state, item, *state.dep_manifests[depIndex]);
    if (auto r = step4b_walk_other_side(state, depIndex, item); !r) return std::unexpected(r.error());
    if (auto r = step4b_widen_features(state, depIndex, item, spec); !r) return std::unexpected(r.error());
    return true;
}

static std::expected<void, std::string>
step4b_acquire_dependency_source(PrepareState& state, WorklistItemCtx& ctx) {
    auto& item = ctx.item;
    auto& name = item.name;
    auto& spec = item.spec;
    auto& key = ctx.key;
    auto& sourceCommit = ctx.sourceCommit;
    auto& gitMember = ctx.gitMember;
    auto& gitMemberCloneRoot = ctx.gitMemberCloneRoot;

        auto& dep_root = ctx.dep_root;

        if (spec.isPath()) {
            // Path-based: resolve relative to the consumer's root dir.
            // For top-level deps this is the project root; for transitive
            // deps it's the parent dep's directory (stored in resolveRoot).
            dep_root = spec.path;
            auto base = item.resolveRoot.empty() ? *state.root : item.resolveRoot;
            if (dep_root.is_relative()) dep_root = base / dep_root;
            dep_root = mcpp::libs::path_identity::given(dep_root);
        } else if (spec.isGit()) {
            // Git-based (M4 #5): clone into ~/.mcpp/git/<hash>/ and treat
            // as a path dep from there.
            //
            // Two independent questions, each answered by at most one network
            // operation and therefore guarded by exactly one --offline gate:
            //
            //   1. WHICH COMMIT?  `tag`/`rev` name one outright. A `branch` is
            //      floating: mcpp.lock answers it, else `git ls-remote` does.
            //   2. IS IT ON DISK? The commit selects the cache directory, so a
            //      miss — or a clone parked on the wrong commit — is a clone.
            //
            // mcpp.lock is authoritative for (1), not a hint that (2) has to
            // confirm: a recorded commit is used whether or not the clone
            // survived, so evicting ~/.mcpp/git can never quietly move a build
            // onto a newer branch tip. `mcpp update <dep>` drops the entry and
            // stays the one way a branch advances.
            auto mcppHome = mcpp::home::root();   // single resolver (#311)

            const bool remoteIsLocal = is_local_git_remote(spec.git);
            auto refuse_offline = [&](std::string_view need,
                                      std::string_view why,
                                      std::string_view verb) {
                refusal::record(refusal::Code::OfflineDownloadRequired);
                return std::unexpected(std::format(
                    "offline mode: git dependency '{}' needs {} of '{}'\n"
                    "       {}\n"
                    "       {} to {} it, or bring the clone with `mcpp fetch --to <dir>` and `mcpp fetch --from <dir>`",
                    name, need, spec.git, why, mcpp::effects::offline_remedy(), verb));
            };
            const bool offline =
                !remoteIsLocal && mcpp::effects::offline_mode();

            // ── 1. which commit ──
            std::string resolvedGitRev = spec.gitRev;
            bool fromLock = false;
            // The key a lock line is written under: the declaring manifest's
            // map key for a dependency the root declares, the qualified
            // identity for one reached through another package.
            const bool rootDeclared = state.declaredByRoot(item.consumerDepIndex);
            const std::string lockKey = rootDeclared ? name
                : mcpp::pm::compat::qualified_name(
                      spec.namespace_, spec.shortName.empty() ? name : spec.shortName);
            // THE DEFAULT BRANCH (SPEC-001 §5): a git reference that names no
            // `tag`, `rev` or `branch` follows the remote's default branch,
            // whose name the remote announces (`git ls-remote --symref`); the
            // lock's entry for the same remote answers it offline. A remote
            // that announces none is tried for `main`, then `master`.
            if (spec.gitRefKind == "branch" && spec.gitRev.empty()) {
                if (auto it = state.gitLockAnchors.find(lockKey);
                    it != state.gitLockAnchors.end() && it->second.url == spec.git
                    && it->second.refKind == "branch" && !it->second.ref.empty())
                    spec.gitRev = it->second.ref;
                else if (offline)
                    return refuse_offline("`git ls-remote`",
                        "its default branch is resolved from the remote, and mcpp.lock records none",
                        "resolve");
                else {
                    auto head = run_with_network_retry({ "git", "ls-remote", "--symref", spec.git, "HEAD" });
                    if (head.exit_code == 0)
                        if (auto p = head.output.find("ref: refs/heads/"); p != std::string::npos) {
                            const auto from = p + 16;
                            const auto end = head.output.find_first_of("\t \r\n", from);
                            spec.gitRev = head.output.substr(from, end == std::string::npos ? end : end - from);
                        }
                    for (auto candidate : { "main", "master" }) {
                        if (!spec.gitRev.empty()) break;
                        auto r = run_with_network_retry({ "git", "ls-remote", spec.git,
                                                          std::format("refs/heads/{}", candidate) });
                        if (r.exit_code == 0 && !r.output.empty()) spec.gitRev = candidate;
                    }
                    if (spec.gitRev.empty())
                        return std::unexpected(std::format(
                            "git dependency '{}': '{}' announces no default branch and has neither "
                            "`main` nor `master`; name one with tag, rev or branch", name, spec.git));
                    mcpp::ui::info("Resolved", std::format("{}: the default branch of {} is {}",
                                                           name, spec.git, spec.gitRev));
                }
            }
            // A branch is answered once per resolution (mcpp#1089): by the
            // lock's entry of this package, else by the lock's entry of any
            // package of the same branch, else by the remote; every later
            // package of the branch takes that commit. Answered per package,
            // a lock that held one package of a repository and not another,
            // or a branch that moved between two `ls-remote`s, put two
            // checkouts of one repository in one graph, and a path edge inside
            // one of them no longer reached the git dependency on its target.
            const std::string branchKey = std::format("{}#branch={}", spec.git, spec.gitRev);
            const auto lockedFor = [&](const mcpp::pm::LockedGitSource& a) {
                return a.url == spec.git && a.refKind == spec.gitRefKind
                    && a.ref == spec.gitRev && a.resolvedCommit;
            };
            const mcpp::pm::LockedGitSource* locked = nullptr;
            if (spec.gitRefKind == "branch" && !state.gitBranchCommits.contains(branchKey)) {
                if (auto it = state.gitLockAnchors.find(lockKey);
                    it != state.gitLockAnchors.end() && lockedFor(it->second))
                    locked = &it->second;
                for (auto const& [_, anchor] : state.gitLockAnchors)
                    if (!locked && lockedFor(anchor)) locked = &anchor;
            }
            if (spec.gitRefKind == "branch") {
                if (auto held = state.gitBranchCommits.find(branchKey);
                    held != state.gitBranchCommits.end()) {
                    resolvedGitRev = held->second.commit;
                    fromLock = held->second.fromLock;
                } else if (locked) {
                    resolvedGitRev = *locked->resolvedCommit;
                    fromLock = true;
                } else {
                    if (offline)
                        return refuse_offline("`git ls-remote`",
                            std::format("mcpp.lock records no commit for branch "
                                        "'{}'", spec.gitRev),
                            "resolve");
                    // The FIRST network step of a git dependency, and therefore
                    // the one a transient fault is most likely to meet.
                    auto r = run_with_network_retry({ "git", "ls-remote", spec.git,
                                                      std::format("refs/heads/{}", spec.gitRev) });
                    if (r.exit_code != 0)
                        return std::unexpected(std::format(
                            "git ls-remote of '{}' failed:\n{}",
                            spec.git, r.output));
                    // Cleared first: `operator>>` leaves the target untouched
                    // when the stream is already at EOF, which would otherwise
                    // let the declared branch name pass the emptiness check.
                    resolvedGitRev.clear();
                    std::istringstream is(r.output);
                    is >> resolvedGitRev;
                    if (resolvedGitRev.empty())
                        return std::unexpected(std::format(
                            "git branch '{}' not found in '{}'",
                            spec.gitRev, spec.git));
                }
                state.gitBranchCommits.try_emplace(branchKey,
                    PrepareState::BranchCommit{ resolvedGitRev, fromLock });
            }

            // ── 2. is it on disk ──
            // Cache key: hash(url + refkind + declared ref + resolved commit).
            // For fixed rev/tag deps the declared ref is also the resolved ref.
            // Deterministic across hosts: `std::hash` is not (see the note on
            // mcpp::pm::index_package_digest). This key names the git cache
            // directory AND the lock hash below, so a host-dependent hash made
            // both the cache directory and mcpp.lock differ by platform.
            auto H = [](std::string_view s) -> std::string {
                return mcpp::toolchain::hash_string(s);
            };
            auto gitRoot = mcppHome / "git" / H(spec.git + "|" + spec.gitRefKind
                  + "|" + spec.gitRev + "|" + resolvedGitRev);
            std::error_code ec;
            std::filesystem::create_directories(gitRoot.parent_path(), ec);

            // A branch's resolved rev is always a sha by now, so the clone can
            // be checked against it — catching one killed between `git clone`
            // and `git checkout`, which would otherwise serve the wrong commit
            // from a correctly-named directory forever. tag/rev keep their ref
            // name as the identity, so there is nothing to compare.
            bool cachePresent = std::filesystem::exists(gitRoot / ".git");
            if (cachePresent && spec.gitRefKind == "branch"
                && git_cache_head(gitRoot) != resolvedGitRev) {
                std::filesystem::remove_all(gitRoot, ec);
                cachePresent = false;
            }

            // Reported before the clone, not instead of it: when the cache is
            // gone this line is the whole explanation for why the build is on
            // an older commit than the branch now points at.
            if (fromLock)
                mcpp::ui::info("Resolved",
                    std::format("{} (branch = {}) from mcpp.lock",
                        spec.git, spec.gitRev));

            if (!cachePresent) {
                if (offline)
                    return refuse_offline("a clone",
                        std::format("no cached clone at {}", gitRoot.string()),
                        "fetch");
                mcpp::ui::info("Cloning",
                    std::format("{} ({} = {})", spec.git, spec.gitRefKind, spec.gitRev));
                // A commit taken from the lock may sit behind the branch tip,
                // and a tag/rev may sit anywhere in history — both need full
                // history before the checkout. Only a tip just read from
                // ls-remote is guaranteed present in a depth-1 clone.
                //
                // AND ONLY WHILE THE BRANCH STAYS WHERE ls-remote SAW IT. A push
                // between the two leaves the clone at a newer tip without the
                // commit the build resolved; the commit is then fetched by its
                // name, or, from a server that refuses that, the branch's whole
                // history. Measured in mcpp's own CI: a push to mcpplibs.os
                // between ls-remote and the clone ended the build with
                // "unable to read tree (787988c…)".
                //
                // `git -C` rather than a working directory: every step names
                // the clone it acts on.
                const auto dir = gitRoot.string();
                auto git_in = [&](std::vector<std::string> args) {
                    args.insert(args.begin(), { "git", "-C", dir });
                    return args;
                };
                const bool tipJustRead = spec.gitRefKind == "branch" && !fromLock;
                auto cloneArgv = tipJustRead
                    ? std::vector<std::string>{ "git", "clone", "--progress", "--depth", "1",
                                                "--branch", spec.gitRev, spec.git, dir }
                    : std::vector<std::string>{ "git", "clone", "--progress", spec.git, dir };
                // See `run_with_network_retry` for why, and for what the
                // callback is removing between attempts.
                auto r = run_with_network_retry(cloneArgv, [&] {
                    std::filesystem::remove_all(gitRoot, ec);
                }, spec.git);
                if (r.exit_code == 0) {
                    auto checkout = mcpp::run::execute(git_in({ "checkout", "--quiet", resolvedGitRev }));
                    if (checkout.exit_code != 0 && tipJustRead) {
                        // The commit by its name, else the branch's whole history.
                        auto fetched = run_with_network_retry(
                            git_in({ "fetch", "--quiet", "--depth", "1", "origin", resolvedGitRev }));
                        if (fetched.exit_code != 0)
                            fetched = run_with_network_retry(
                                git_in({ "fetch", "--quiet", "--unshallow", "origin" }));
                        if (fetched.exit_code == 0)
                            checkout = mcpp::run::execute(git_in({ "checkout", "--quiet", resolvedGitRev }));
                        else
                            checkout.output += fetched.output;
                    }
                    r.exit_code = checkout.exit_code;
                    r.output += checkout.output;
                }
                if (r.exit_code != 0) {
                    std::filesystem::remove_all(gitRoot, ec);
                    return std::unexpected(std::format(
                        "git clone of '{}' failed:\n{}", spec.git, r.output));
                }
            }
            // A selected workspace member's own git dependencies are locked
            // as a root's are (workspace design 2026-09-29 §15).
            //
            // AND ONE REACHED THROUGH ANOTHER PACKAGE, under its qualified
            // identity. Until 2026.10.26.2 only the root's were written, so a
            // branch two edges away had no anchor: every build asked `git
            // ls-remote` again, and an offline build stopped at it. Measured
            // in mcpp's own CI: the platform member depends on mcpplibs.os by
            // branch, os on openkal by branch, and `--offline test` refused
            // with "mcpp.lock records no commit for branch 'openkal-0.17.0'".
            {
                auto source = std::format("git+{}#{}={}",
                    spec.git, spec.gitRefKind, spec.gitRev);
                if (spec.gitRefKind == "branch") source += "@" + resolvedGitRev;
                auto& identities = rootDeclared ? state.root_git_lock_identities
                                                : state.transitive_git_lock_identities;
                identities.try_emplace(lockKey, GitLockIdentity{
                    .source = std::move(source),
                    .hash = "fnv1a:" + H(spec.git + "|"
                        + spec.gitRefKind + "|" + spec.gitRev + "|"
                        + resolvedGitRev),
                });
            }
            sourceCommit = resolvedGitRev;
            dep_root = gitRoot;
            // A clone this run used (`mcpp fetch --to` carries it).
            mcpp::effects::note_git_used({spec.git, resolvedGitRev, gitRoot});
            state.gitCloneBySource.try_emplace(
                sourceRefOf(state, "git", spec, item),
                GitClone{ gitRoot, spec.git, spec.gitRefKind, spec.gitRev });
            if (auto member = state.gitMemberDeclaring(gitRoot, key)) {
                gitMember = *member;
                gitMemberCloneRoot = gitRoot;
                dep_root = gitRoot / *member;
            }
            // A git dependency's variant: the checkout copied and patched under
            // the mcpp home, and read from there (design 2026-11-02 §14.1).
            if (!spec.patches.empty()) {
                auto cfg = state.get_cfg(true);
                if (!cfg) return std::unexpected(cfg.error());
                const auto variant = (*cfg)->metaCacheDir / "src"
                    / (key.ns.empty() ? key.shortName : key.ns + "." + key.shortName)
                    / mcpp::pm::patch::variant_dir_name(resolvedGitRev.substr(0, 12), spec.patchesDigest);
                if (std::filesystem::path(spec.patchRoot).lexically_normal().generic_string().starts_with(".."))
                    return std::unexpected(std::format(
                        "dependency '{}': patch_root '{}' leaves the package's source", name, spec.patchRoot));
                std::vector<std::string> notes;
                // A MEMBER IS PATCHED IN A COPY OF ITS WHOLE CLONE, so its `path` edges keep
                // their targets (design 2026-11-10 E6); `+repo` keeps it apart from an older copy.
                const bool member = !gitMember.empty();
                const auto tree = member ? variant.parent_path() / (variant.filename().string() + "+repo") : variant;
                const auto patchRoot = member
                    ? (std::filesystem::path(gitMember) / spec.patchRoot).lexically_normal().generic_string()
                    : spec.patchRoot;
                if (auto r = mcpp::pm::patch::materialize(member ? gitMemberCloneRoot : dep_root, spec.patches,
                                                          spec.patchesDigest, tree, patchRoot, &notes); !r)
                    return std::unexpected(std::format("dependency '{}': {}", name, r.error()));
                for (auto const& n : notes) mcpp::diag::note("build", std::format("dependency '{}': {}", name, n));
                dep_root = member ? tree / gitMember : tree;
            }
        }
        // (version-source: dep_root + manifest are loaded together via
        // loadVersionDep below since the index entry drives both.)

        // Manifest acquisition.
        //   - Path/git dep: dep_root is the source tree, mcpp.toml at root.
        //   - Version dep: delegate to loadVersionDep — the index entry's
        //     `mcpp` field decides where mcpp.toml lives (StringPath /
        //     TableBody / default lookup).
        auto& dep_manifest = ctx.dep_manifest;
        if (spec.isPath() || spec.isGit()) {
            if (!std::filesystem::exists(dep_root / "mcpp.toml")) {
                return std::unexpected(std::format(
                    "{} dependency '{}' (at '{}') has no mcpp.toml",
                    spec.isGit() ? "git" : "path", name, dep_root.string()));
            }
            // A MEMBER IS A MEMBER HOWEVER IT IS REACHED.
            //
            // A workspace member that omits `package.version` because
            // `[workspace.package]` supplies it is legal — and it is reached
            // here as a sibling's `path` dependency, which is the ordinary
            // shape rather than an exotic one. Loading it as an anonymous path
            // dependency would refuse it for a field the workspace does
            // provide, and the message would name the member's manifest rather
            // than the table that answers.
            //
            // `is_workspace_member` asks the workspace's own `members` list, so
            // a vendored copy or an example living inside the tree is still
            // refused for a missing version, exactly as before.
            const bool depIsMember =
                state.wsManifest && !state.runtimeWorkspaceRoot.empty()
                && mcpp::project::is_workspace_member(
                       *state.wsManifest, state.runtimeWorkspaceRoot, dep_root);
            // A PATH PACKAGE INHERITS FROM ITS OWN WORKSPACE (design
            // 2026-12-18 D13, mcpp#1099): the nearest one whose `members`
            // list it, searched upward within its container --- the archive
            // or the checkout it was read from, else the file system --- the
            // function an index archive's member is read with. A member a
            // build program imports, or a project outside the workspace takes
            // by path, was refused for `x.workspace = true`, because only the
            // workspace planning the build was asked.
            std::optional<mcpp::pm::WorkspaceListing> ownWorkspace;
            if (spec.isPath() && !depIsMember) {
                std::filesystem::path bound = dep_root.root_path();
                if (auto a = state.archiveOfSlot.find(item.consumerDepIndex);
                    a != state.archiveOfSlot.end() && mcpp::libs::path_identity::beneath(dep_root, a->second.root))
                    bound = a->second.root;
                for (auto const& [_, clone] : state.gitCloneBySource)
                    if (mcpp::libs::path_identity::beneath(dep_root, clone.root)) bound = clone.root;
                ownWorkspace = mcpp::pm::workspace_listing(dep_root, bound);
            }
            auto dm = mcpp::manifest::load(
                dep_root / "mcpp.toml",
                {.insideWorkspace = depIsMember || !gitMember.empty() || ownWorkspace.has_value()});
            if (!dm) {
                return std::unexpected(std::format(
                    "dependency '{}' (at '{}'): {}",
                    name, dep_root.string(), dm.error().format()));
            }
            dep_manifest = std::move(*dm);
            // A member reached as a dependency inherits here, at its load
            // site; see `inherit_as_workspace_member`. A member of a
            // git-hosted workspace inherits from ITS repository, anchored at
            // the clone.
            auto inheritAsMember = [&](const mcpp::manifest::Manifest& ws,
                                       const std::filesystem::path& wsRoot,
                                       bool reportPosition) {
                return mcpp::pm::inherit_as_workspace_member(*dep_manifest, ws, wsRoot,
                                                             dep_root, reportPosition);
            };
            // A rooted workspace's own package, the member "." of a workspace
            // plan (§15), is the workspace's manifest: it reads its own
            // `[workspace.dependencies]`, as it did as the root, and receives
            // `[workspace.package]` and `[workspace.build]` as every member does.
            const bool depIsWorkspacePackage = state.workspacePlan() && state.wsManifest
                && dep_root.lexically_normal() == state.runtimeWorkspaceRoot.lexically_normal();
            if (depIsWorkspacePackage) {
                mcpp::project::merge_workspace_deps(*dep_manifest, *state.wsManifest,
                                                    state.runtimeWorkspaceRoot);
                mcpp::project::inherit_as_root_package(*dep_manifest,
                                                       state.runtimeWorkspaceRoot,
                                                       /*asBuildRoot=*/false);
            } else if (depIsMember) {
                if (auto bad = inheritAsMember(*state.wsManifest, state.runtimeWorkspaceRoot,
                                               /*reportPosition=*/false))
                    return std::unexpected(*bad);
            } else if (!gitMember.empty()) {
                if (auto rm = mcpp::manifest::load(gitMemberCloneRoot / "mcpp.toml")) {
                    if (auto bad = inheritAsMember(*rm, gitMemberCloneRoot, /*reportPosition=*/true))
                        return std::unexpected(*bad);
                }
            } else if (ownWorkspace) {
                if (auto bad = inheritAsMember(ownWorkspace->manifest, ownWorkspace->root, /*reportPosition=*/true))
                    return std::unexpected(*bad);
            }
            if (auto bad = mcpp::project::unresolved_workspace_dependency_error(
                    *dep_manifest, dep_root))
                return std::unexpected(std::format("dependency '{}': {}", name, *bad));
            // #229: path/git-dep half of the L1 cfg funnel — mirrors the
            // loadVersionDep call site above (loadFrom's L1 cfg merge, ~1740
            // lines up). Before this fix, path/git deps never ran this merge
            // at all: their `[target.'cfg(...)'.build] sources` were parsed
            // into `conditionalConfigs` but never folded into
            // `buildConfig.sources` / `modules.sources`, so the modgraph scan
            // never saw the file — link-time `undefined reference`. Must run
            // BEFORE `propagateLinkFlags`/`makePackageRoot` below, which
            // snapshot this manifest's flags/sources into `packages[]`.
            if (!dep_manifest->conditionalConfigs.empty()) {
                merge_conditional_config(*dep_manifest,
                    state.cfgCtx());
            }
            report_flag_words_changes(*dep_manifest);
            fold_build_defines_into_flags(dep_manifest->buildConfig);
            // The root's ABI reaches this dependency's C translation units
            // here, as it does for a version dependency.
            render_abi(state.abi, dep_manifest->buildConfig, AbiPlace::Dependency);
        } else {
            auto loaded = spec.patches.empty()
                ? state.loadVersionDep(name, key.ns, key.shortName, spec.version)
                : state.loadVersionDepVariant(name, key.ns, key.shortName, spec.version,
                                              spec.patches, spec.patchesDigest, spec.patchRoot);
            if (!loaded) return std::unexpected(loaded.error());
            dep_root     = std::move(loaded->first);
            dep_manifest = std::move(loaded->second);
        }
    return {};
}

static std::expected<void, std::string>
step4b_finalize_dependency(PrepareState& state, WorklistItemCtx& ctx) {
    auto& item = ctx.item;
    auto& name = item.name;
    auto& spec = item.spec;
    auto& key = ctx.key;
    auto& sourceKind = ctx.sourceKind;
    auto& sourceCommit = ctx.sourceCommit;
    auto& gitMember = ctx.gitMember;

        // Name match via compat::resolve_package_name — handles both
        // canonical (explicit namespace field) and legacy (dotted name)
        // forms transparently.
        {
            auto resolved = mcpp::pm::compat::resolve_package_name(
                ctx.dep_manifest->package.name, ctx.dep_manifest->package.namespace_);
            const std::string& expectedShort =
                spec.shortName.empty() ? name : spec.shortName;
            const bool nameOk =
                resolved.shortName == expectedShort
                || ctx.dep_manifest->package.name == expectedShort
                || ctx.dep_manifest->package.name ==
                    mcpp::pm::compat::qualified_name(spec.namespace_, expectedShort);
            if (!nameOk) {
                return std::unexpected(std::format(
                    "dependency '{}' resolved to package '{}' (mismatch with declared name '{}')",
                    name, ctx.dep_manifest->package.name, expectedShort));
            }
        }

        // The identity a `path` or `git` manifest declares is the package's,
        // whatever key reached it (#634, A2). Before this, only the short name
        // was compared, so `fw` reaching a manifest that declares `huxdemo.fw`
        // resolved as `mcpplibs.fw` while every reader that builds a name from
        // the manifest saw `huxdemo.fw`, and a second edge written
        // `huxdemo.fw` put the same sources into the build twice.
        const bool namespaceDeclared = !ctx.dep_manifest->package.namespace_.empty();
        const std::string manifestPath = sourceKind == "version"
            ? std::string{}
            : (ctx.dep_root / "mcpp.toml").lexically_normal().generic_string();
        if (sourceKind != "version" && namespaceDeclared) {
            auto declaredName = mcpp::pm::compat::resolve_package_name(
                ctx.dep_manifest->package.name, ctx.dep_manifest->package.namespace_);
            ResolvedKey declared{ ctx.dep_manifest->package.namespace_,
                                  declaredName.shortName, {}, key.scope };
            if (!(declared == key)) {
                note_key_adoption(state, item, key, declared);
                state.reportAdoption(item, key, declared);
                state.stateAdoptedIdentity(item, declared);
                if (state.resolved.contains(declared)) {
                    // Another source already resolved the declared identity,
                    // and the rules for two declarations of one identity
                    // decide (the #630 decision table, at the resolved-record
                    // hit above). The edge is queued again stating that
                    // identity, which sends it there.
                    item.spec.namespace_ = declared.ns;
                    item.spec.shortName = declared.shortName;
                    item.spec.candidates = {{ .namespace_ = declared.ns,
                                              .shortName = declared.shortName }};
                    item.spec.namespaceOmitted = false;
                    item.spec.legacyCandidateSearch = false;
                    item.spec.legacyDottedKey = false;
                    state.worklist.push_front(std::move(item));
                    return {};
                }
                key = declared;
            }
        }

        // Stamp the identity with the resolver's exact coordinate and source.
        // A descriptor that omitted namespace inherits the coordinate that
        // answered it; otherwise two indices containing the same short name
        // collapse in runtime provenance even though resolution distinguished
        // them correctly.
        //
        // A workspace member of a workspace plan is the project being
        // developed, and keeps the identity its own manifest states, as when
        // it was the root of its own build (workspace design 2026-09-29 §15):
        // a member that declares no namespace is named by its bare name.
        const bool workspaceMemberHere = state.workspacePlan() && sourceKind == "path"
            && (ctx.dep_root.lexically_normal() == state.runtimeWorkspaceRoot.lexically_normal()
                || !workspace_member_of(state, ctx.dep_root).empty());
        if (ctx.dep_manifest->package.namespace_.empty() && !workspaceMemberHere) {
            ctx.dep_manifest->package.namespace_ = key.ns.empty()
                ? std::string(mcpp::pm::kDefaultNamespace) : key.ns;
        }
        if (sourceKind == "version") {
            ctx.dep_manifest->package.sourceProvenance = std::format(
                "index+{}@{}", state.cache_index_name(key.ns), spec.version);
        } else if (sourceKind == "git") {
            ctx.dep_manifest->package.sourceProvenance = std::format(
                "git+{}#{}={}", spec.git, spec.gitRefKind, spec.gitRev);
        } else {
            ctx.dep_manifest->package.sourceProvenance =
                "path+" + ctx.dep_root.lexically_normal().generic_string();
        }

        // Stage 2a: merge this dependency's active feature-deps into its own
        // dependency set before its children are pushed, so a dep's feature can
        // transitively pull a provider. `spec.features` = features the consumer
        // requested for this dep.
        if (auto fm = mergeActiveFeatureDeps(*ctx.dep_manifest, spec.features,
                                             spec.defaultFeatures); !fm)
            return std::unexpected(fm.error());

        // A PACKAGE OF PROGRAMS HAS NOTHING TO LINK (#649 E6). Its tools are
        // built by the tool sub-build, which resolves the package as its own
        // root; in this graph it is a provider of tools and of its directory,
        // and nothing more. Walking its dependencies here put a tool's own
        // library into the application's link (a tool depending on `z` gave the
        // application `z.o`), compiled its sources in the consumer's build, and
        // made a tool that depends on the package declaring it a cycle of the
        // consumer's graph although the two builds never meet.
        // A selected workspace member is built in this plan whatever its
        // targets are (workspace design 2026-09-29 §15).
        const auto selectedMember = state.selectedMemberAt(ctx.dep_root);
        const bool depProgramOnly = state.isProgramOnlyPackage(*ctx.dep_manifest)
                                 && spec.artifacts.empty() && !selectedMember;
        // A root receives the profile's own compile flags; in a workspace plan
        // each selected member does, as it did when it was the root. The
        // tests `mcpp test` discovered are the selected member's targets; a
        // plan of several members receives each member's own.
        if (selectedMember && state.selectedMembers.size() == 1)
            for (auto const& t : state.extraTargets) ctx.dep_manifest->targets.push_back(t);
        if (selectedMember)
            if (auto t = state.memberTargets.find(*selectedMember); t != state.memberTargets.end())
                for (auto const& target : t->second) ctx.dep_manifest->targets.push_back(target);
        if (selectedMember) {
            auto& mbc = ctx.dep_manifest->buildConfig;
            mbc.cflags.insert(mbc.cflags.end(), state.profileCflags.begin(),
                              state.profileCflags.end());
            mbc.cxxflags.insert(mbc.cxxflags.end(), state.profileCxxflags.begin(),
                                state.profileCxxflags.end());
        }
        auto linkFlagsAdded = depProgramOnly
            ? std::vector<std::string>{}
            : propagateLinkFlags(state, ctx.dep_root, *ctx.dep_manifest);

        // A VARIANT IS NAMED AS ANOTHER PACKAGE from here on (design
        // 2026-11-02 §14.1): every reader that keys a package by its name ---
        // its build directory, its closure, its cache entry --- keeps two
        // variants of one package apart, and the names its sources declare
        // (its modules) are untouched. Two variants of one package meeting in
        // one program are refused where closures are known (scan).
        if (!key.variant.empty())
            ctx.dep_manifest->package.name += "+p" + key.variant.substr(0, 12);
        // Move the manifest into stable storage so we can later look it up
        // by depIndex (the SemVer merger needs to overwrite the slot).
        state.dep_manifests.push_back(
            std::make_unique<mcpp::manifest::Manifest>(std::move(*ctx.dep_manifest)));
        // The archive the package was read from (D12): a version dependency's
        // own, or its consumer's when a path edge stays inside that archive.
        if (sourceKind == "version") {
            if (auto a = state.archiveOfRoot.find(ctx.dep_root.lexically_normal()); a != state.archiveOfRoot.end())
                state.archiveOfSlot.insert_or_assign(state.dep_manifests.size() - 1, a->second);
        } else if (sourceKind == "path") {
            if (auto a = state.archiveOfSlot.find(item.consumerDepIndex);
                a != state.archiveOfSlot.end() && mcpp::libs::path_identity::beneath(ctx.dep_root, a->second.root))
                state.archiveOfSlot.insert_or_assign(state.dep_manifests.size() - 1, a->second);
        }
        state.dep_cache_identities.push_back({
            .indexName   = state.cache_index_name(key.ns),
            .packageName = name,
            .version     = sourceKind == "version"
                ? spec.version
                : state.dep_manifests.back()->package.version,
            .sourceKind  = sourceKind,
            .sourceRef   = sourceKind == "git"  ? sourceCommit
                         : sourceKind == "path" ? ctx.dep_root.string()
                         : std::string{},
        });
        // A variant's cache entry is its own (design 2026-11-02 §14.1).
        if (!key.variant.empty()) {
            state.dep_cache_identities.back().version += "+p" + key.variant.substr(0, 12);
            state.dep_cache_identities.back().sourceRef = ctx.dep_root.generic_string();
        }
        // The engine interface (mcpp#797) is addressed in the dependency cache
        // by the engine's name and the version of its text, in the global
        // cache, because its directory is a function of that text.
        if (sourceKind == "path" && mcpp::build::engine::is_engine_package(ctx.dep_root)) {
            auto& ident = state.dep_cache_identities.back();
            ident.indexName   = std::string(mcpp::build::engine::kCacheIndex);
            ident.packageName = std::string(mcpp::build::engine::kCachePackage);
            ident.version     = mcpp::build::engine::cache_version();
            ident.sourceKind  = "version";
            ident.sourceRef.clear();
        }
        const auto depPackageIndex = state.packages.size();
        auto depPackage = makePackageRoot(state, ctx.dep_root, *state.dep_manifests.back());
        if (!depPackage) return std::unexpected(depPackage.error());
        if (selectedMember) {
            // P3 (mcpp#797): a selected member that is a build plugin.
            auto memberFeats = resolve_manifest_mutex_groups(
                *state.dep_manifests.back(), spec.features, /*recordFailureReport=*/false);
            const auto pluginFeats = memberFeats
                ? std::move(*memberFeats)
                : feature_closure(*state.dep_manifests.back(), spec.features);
            if (auto r = configure_build_plugin_root(
                    state, *state.dep_manifests.back(), ctx.dep_root, pluginFeats);
                !r)
                return std::unexpected(r.error());
            depPackage->selectedMember = true;
            depPackage->memberProducts = state.selectedMembers.at(*selectedMember);
            // A selected member is the root of its build: its overrides answer the requests of
            // the graph, as the root's do (mcpp#1045). The virtual root declares only its
            // members, so every member is read here before any request of a member is walked.
            if (auto r = step4b_read_member_overrides(state, *state.dep_manifests.back()); !r)
                return std::unexpected(r.error());
        }
        state.packages.push_back(std::move(*depPackage));
        recordDependencyEdge(state, item.consumerDepIndex, depPackageIndex, spec,
                             item.fromBuildTable, name, item.targetRowOnly, item.scope,
                             item.mutexGroupInstance);

        // Record this dep as resolved so future encounters of the same
        // (ns, name) hit the fast path (skip / merge / conflict).
        if (sourceKind != "version") {
            // The identity a source names, whichever program resolved it.
            auto identity = key;
            identity.scope.clear();
            state.identityBySource.emplace(
                sourceRefOf(state, sourceKind, spec, item)
                    + (gitMember.empty() ? std::string{} : "#member=" + gitMember),
                identity);
            state.declaringManifest[identity] = DeclaringManifest{ manifestPath, namespaceDeclared };
        }
        state.resolved[key] = ResolvedRecord{
            .version           = sourceKind == "version" ? spec.version : "",
            .constraint        = sourceKind == "version" ? item.originalConstraint : "",
            .requestedBy       = item.requestedBy,
            .source            = sourceKind,
            .sourceRef         = sourceRefOf(state, sourceKind, spec, item),
            .fromRoot          = state.declaredByRoot(item.consumerDepIndex),
            .fromSelectedMember = item.consumerDepIndex != kMainConsumer
                                  && state.declaredByRoot(item.consumerDepIndex),
            .overridden        = state.declaredByRoot(item.consumerDepIndex) && spec.override_,
            .devOnly           = item.devOnly,
            .depIndex          = state.dep_manifests.size() - 1,
            .linkFlagsAdded    = std::move(linkFlagsAdded),
            .patches           = spec.patches,
            .patchesDeclared   = spec.patchesDeclared,
            .patchesOrigin     = spec.patchesOrigin,
        };
        if (sourceKind == "version") {
            state.resolved[key].constraint.clear();
            note_request(state, state.resolved[key], item);
        }
        finish_scope_move(state, key, depPackageIndex);

        if (sourceKind == "version" && !state.dep_manifests.empty() && state.dep_manifests.back())
            step4b_note_exact_pin(state, item, *state.dep_manifests.back());

        // Recurse: the dep's own [dependencies] become new worklist items.
        // dev-dependencies are intentionally NOT walked — those are
        // private to the dep's test runs, not part of its public ABI.
        // A package of programs is not walked at all; see `depProgramOnly`.
        if (depProgramOnly) return {};
        const std::size_t selfIdx = state.dep_manifests.size() - 1;
        state.depFeatureRequests[selfIdx] = {spec.features, spec.defaultFeatures};
        return step4b_walk_slot(state, item, selfIdx, record_label(key, state.resolved.at(key)),
                                ctx.dep_root, selectedMember);
}


// A DEPENDENCY KEY IS ITS IDENTITY (design 2026-12-18 D14, mcpp#1088). A key
// that names another identity than the manifest it reaches declares took the
// package by the name the two share. Where the graph holds a second package of
// that name the reading is ambiguous: xlings wrote `i18n = { path = ... }`
// (the package is `xlings.i18n`) beside `luban.i18n`, and a program reaching
// both lost one of them at the link. That is refused; a bare key over another
// namespace without a second package is a deprecated reading.
static std::expected<void, std::string> step4b_key_identities(PrepareState& state) {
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

static std::expected<void, std::string> step4b_cycle_check(PrepareState& state) {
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
        if (auto order = mcpp::graph::topological_order(deps); !order) {
            std::string path;
            for (auto p : order.error().cycle) {
                if (!path.empty()) path += " -> ";
                path += std::format("'{}'",
                    mcpp::build::qualified_package_name(state.packages[p].manifest));
            }
            refusal::record(refusal::Code::PackageCycle);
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


std::expected<void, std::string> phase4b_graph_worklist(PrepareState& state) {

    // #634, X: every request that reached a package, as the requester wrote
    // it, for the `graph` section of resolution.json. Kept apart from
    // `dependencyEdges`, which merges two requests of one consumer for one
    // dependency into one edge; the record has to keep both keys, because two
    // keys over one identity (A2) and the table a declaration came from (A1)
    // are what it exists to show.
    // The link form each dependency takes and the facts it was decided from,
    // by package index. COMPUTED ONCE, before the root build program runs, so
    // that program can read the answer (#642 E2); APPLIED after the scan, where
    // it always was. Every reader below reads this, never a second resolution.
    // #355: consumer package index → (env var, absolute path) for each host
    // tool that consumer requested. Filled by the provisioning pass below;
    // read by BOTH build.mcpp call sites (the dependency loop and the root),
    // which is why it lives out here rather than inside the resolution block.
    // #355 step 5: consumer package index → (logical module name, interface
    // path) for each dependency that offers HOST build rules. Same fan-out
    // shape as toolEnvByConsumer, and read by the same two call sites.
    // The same providers by INDEX, and the reason they are needed twice.
    //
    // A rule's code runs inside its CONSUMER's build program, so
    // `mcpp::xpkg_dir("cuda-nvcc")` is asked there -- while the payload that
    // answers it was declared by the RULE, under `[feature-xlings.<f>]`, which
    // is where it belongs: which packages a device compiler needs is the
    // rule's knowledge and no project should have to rediscover it.
    //
    // The graph pass already INSTALLS what a dependency declares. Only the
    // answer was missing: `fillXpkgDirs` read one manifest, so the address was
    // fetched, unpacked, and then unreachable from the only code that wanted
    // it -- a failure that reads as "the toolkit is not installed" while it
    // sits on disk.
    //
    // The set is the host-module providers rather than every dependency: the
    // code that can call `xpkg_dir` in this build program is the consumer's
    // own `build.mcpp` plus exactly the rule modules compiled into it.
    // #359: who can see which build-time provision. Computed once by the
    // provisioning pass below (a fixpoint over `dependencyEdges`, the same
    // shape as computeUsageRequirements) and read by every consumer of the
    // three env channels above. Declared here because `fillDepDirs` closes
    // over it and is defined long before the pass runs; every call site is
    // after it.
    // The spellings a given consumer may address a provider by. The qualified
    // name always works; the bare tail only when the namespace ladder binds it
    // to exactly this package FOR THIS CONSUMER. Scoped per consumer rather
    // than globally because two packages sharing a tail only collide inside an
    // environment that contains both.
    step4b_define_lookup_closures(state);

    if (auto r = step4b_define_provisioning_closures(state); !r)
        return std::unexpected(r.error());

    // Pull the root package's active feature-deps into its dependency set before
    // seeding, so `mcpp build --features X` resolves X's optional deps.
    state.rootReq = parse_feature_request(state.overrides.features);
    auto rootResolved = resolve_root_mutex_groups(state, state.rootReq);
    if (!rootResolved) return std::unexpected(rootResolved.error());
    std::vector<std::string> rootActive = std::move(*rootResolved);
    if (auto fm = mergeActiveFeatureDeps(*state.m, rootActive, /*seedDefault=*/true,
                                         /*skipMutexMembers=*/false); !fm)
        return std::unexpected(fm.error());
    // #243: the root's active features may forward features to its direct deps.
    if (auto fe = validateForwards(state, *state.m, rootActive, state.m->package.name); !fe)
        return std::unexpected(fe.error());
    state.activeFeaturesByPackage.assign(1, rootActive);

    // `--features <dependency key>/<feature>` (#649 E8): a forward of the root,
    // applied to the edges exactly as a `[features]` forward is and checked
    // against the same tables. Named whether or not the root declares
    // `[features]`: the token cannot be a macro of the root, so there is no
    // "pure macro usage" to preserve for it.
    std::vector<std::pair<std::string, std::string>> cliForwards;
    for (auto const& tok : feature_forward_request_tokens(state.overrides.features)) {
        auto fwd = mcpp::pm::split_feature_forward_token(tok);
        std::string msg;
        if (!fwd)
            msg = std::format("--features requests '{}', which names neither a "
                              "feature nor `<dependency>/<feature>`", tok);
        else if (!declaresDependencyKey(*state.m, fwd->first))
            msg = std::format("--features requests '{}', and no dependency table "
                              "of '{}' declares '{}'", tok, state.m->package.name,
                              fwd->first);
        if (!msg.empty()) {
            if (state.overrides.strict) return std::unexpected(msg);
            mcpp::diag::warning("features/request", msg);
            continue;
        }
        cliForwards.push_back(std::move(*fwd));
    }
    auto injectCliForwards = [&](const std::string& childKey,
                                 mcpp::manifest::DependencySpec& childSpec) {
        for (auto const& [depKey, depFeat] : cliForwards)
            if (depKey == childKey
                && std::ranges::find(childSpec.features, depFeat)
                       == childSpec.features.end())
                childSpec.features.push_back(depFeat);
    };

    // The platform package first: its `[platform]` decides what the graph
    // is completed with once the root's own requests are walked (SPEC-013).
    step4b_seed_platform(state);
    if (auto r = step4b_platform_within_engine(state); !r) return r;

    // The root's overrides (T2), before any request is resolved.
    if (auto r = step4b_read_root_overrides(state); !r) return std::unexpected(r.error());

    // Seed the worklist from the main manifest. Dev-deps only when the
    // caller wants them; they're never propagated transitively.
    const std::string mainPkgLabel = state.m->package.name;
    for (auto& [n, s] : state.m->dependencies) {
        auto req = s;
        injectForwards(*state.m, rootActive, n, req);
        injectCliForwards(n, req);
        state.worklist.push_back({n, req, mainPkgLabel, req.version, kMainConsumer, {}});
    }
    if (state.includeDevDeps) {
        for (auto& [n, s] : state.m->devDependencies) {
            auto req = s;
            injectForwards(*state.m, rootActive, n, req);
            injectCliForwards(n, req);
            state.worklist.push_back({n, req, mainPkgLabel + " (dev-dep)",
                                req.version, kMainConsumer, {}, /*devOnly=*/true});
        }
    }
    // `[build-dependencies]`. Parsed since 0.0.x, merged across workspace
    // members, conditionalised by target predicate — and until now read by
    // nothing that made a decision, so writing it produced a manifest that
    // loaded, no diagnostic, and no effect. Seeded here, and unlike dev-deps
    // it IS walked transitively: a build dependency's own dependencies are
    // what make it work, and they inherit its build-only nature.
    for (auto& [n, s] : state.m->buildDependencies) {
        auto req = s;
        injectForwards(*state.m, rootActive, n, req);
        injectCliForwards(n, req);
        state.worklist.push_back({n, req, mainPkgLabel + " (build-dep)",
                            req.version, kMainConsumer, {}, /*devOnly=*/false,
                            /*buildOnly=*/true, /*fromBuildTable=*/true});
        state.worklist.back().scope = root_program_scope(state);
    }


    // ONE WAVE AT A TIME (§21 A1): an item of a later wave waits until every
    // item of the waves before it is walked. The target's wave is drained
    // alone until the platform has completed it; the build programs' waves
    // follow, each after its consumers'.
    auto drain = [&]() -> std::expected<void, std::string> {
        for (;;) {
            if (state.worklist.empty()) {
                if (!state.programsOpen || state.laterWaves.empty()) return {};
                auto next = state.laterWaves.begin();
                state.wave = next->first;
                state.worklist = std::move(next->second);
                state.laterWaves.erase(next);
                continue;
            }
            if (state.prefetchPending) state.prefetchPending();
            WorklistItemCtx ctx;
            ctx.item = std::move(state.worklist.front());
            state.worklist.pop_front();
            if (const int wave = scope_wave(state, ctx.item.scope); wave > state.wave) {
                state.laterWaves[wave].push_back(std::move(ctx.item));
                continue;
            }
            if (request_superseded(state, ctx.item.scope, ctx.item.requestedBy)) {
                mcpp::log::verbose("resolve", std::format(
                    "{} is not walked: {}, which asked for it, was replaced by a merge",
                    ctx.item.name, ctx.item.requestedBy));
                continue;
            }

            if (auto r = step4b_resolve_identity(state, ctx); !r)
                return std::unexpected(r.error());
            if (names_the_root(state, ctx.item, ctx.key)) continue;

            if (auto it = state.resolved.find(ctx.key); it != state.resolved.end()) {
                if (auto r = step4b_handle_already_resolved(state, ctx, it); !r)
                    return std::unexpected(r.error());
                continue;
            }
            // A program's request of a package the root holds by path or git
            // takes the root's checkout, as the target's does (T2, §21 A1).
            if (ctx.rootHeld && !ctx.key.scope.empty()) {
                auto target = ctx.key;
                target.scope.clear();
                if (auto it = state.resolved.find(target); it != state.resolved.end()) {
                    if (auto r = step4b_handle_already_resolved(state, ctx, it); !r)
                        return std::unexpected(r.error());
                    continue;
                }
            }
            if (auto adopted = step4b_adopt_slot(state, ctx); !adopted)
                return std::unexpected(adopted.error());
            else if (*adopted)
                continue;

            if (auto r = step4b_acquire_dependency_source(state, ctx); !r)
                return std::unexpected(r.error());
            if (auto r = step4b_finalize_dependency(state, ctx); !r)
                return std::unexpected(r.error());
            step4b_read_platform_group(state, ctx.key.shortName);
        }
        return {};
    };
    if (auto r = drain(); !r) return r;
    // Deferred feature-mutex-group resolution (mcpp#1071): explicit
    // decisions/requests expand their `[feature-deps]` before default-only
    // groups fall back, so unused default dependencies are never pulled into
    // the graph or lockfile.
    auto resolve_mutex_fixed_point = [&](bool buildProgramInstance, bool finalPass)
        -> std::expected<void, std::string> {
        constexpr int kMaxRounds = 16;
        bool converged = false;
        for (int round = 0; round < kMaxRounds; ++round) {
            auto pushedExplicit = resolve_mutex_groups_round(
                state, buildProgramInstance, /*allowDefaults=*/false, /*finalPass=*/false);
            if (!pushedExplicit) return std::unexpected(pushedExplicit.error());
            if (*pushedExplicit) {
                if (auto dr = drain(); !dr) return dr;
                continue;
            }
            auto pushedDefault = resolve_mutex_groups_round(
                state, buildProgramInstance, /*allowDefaults=*/true, /*finalPass=*/false);
            if (!pushedDefault) return std::unexpected(pushedDefault.error());
            if (*pushedDefault) {
                if (auto dr = drain(); !dr) return dr;
                continue;
            }
            converged = true;
            break;
        }
        if (!converged) {
            return std::unexpected(std::format(
                "feature mutex group resolution ({} instance) did not converge within {} rounds; "
                "check for cyclic or overly deep deferred [feature-deps] chains",
                buildProgramInstance ? "build" : "target", kMaxRounds));
        }
        if (finalPass) {
            auto finalRes = resolve_mutex_groups_round(
                state, buildProgramInstance, /*allowDefaults=*/true, /*finalPass=*/true);
            if (!finalRes) return std::unexpected(finalRes.error());
        }
        return {};
    };
    if (auto r = resolve_mutex_fixed_point(/*buildProgramInstance=*/false, /*finalPass=*/false); !r)
        return r;
    // THE PLATFORM COMPLETES THE GRAPH (SPEC-013 §4.3, §4.4): the layers no
    // package of the graph provides and the tools it does not build are added
    // as the platform's, and walked like any request. A few rounds at most: the
    // packages one round adds may provide a layer the next then leaves.
    // The version group is checked before each round's walk as well as after
    // the last: a package of the family the project pinned outside the group
    // is refused as such, before the platform's own packages would meet it as
    // a second version of themselves.
    for (int round = 0; round < 3; ++round) {
        auto pushed = step4b_apply_platform(state);
        if (!pushed) return std::unexpected(pushed.error());
        if (auto r = step4b_check_platform_versions(state); !r) return r;
        // AND A PACKAGE'S OWN DEFAULTS AFTER THE PLATFORM'S LAYERS (mcpp#911
        // G7): graph > platform > default.
        auto defaulted = step4b_capability_defaults(state);
        if (!defaulted) return std::unexpected(defaulted.error());
        if (!*pushed && !*defaulted) break;
        if (auto r = drain(); !r) return r;
        if (auto r = resolve_mutex_fixed_point(/*buildProgramInstance=*/false, /*finalPass=*/false); !r)
            return r;
    }
    if (auto r = step4b_check_platform_versions(state); !r) return r;
    step4b_platform_member_edges(state);
    if (auto r = resolve_mutex_fixed_point(/*buildProgramInstance=*/false, /*finalPass=*/true); !r)
        return r;
    // THE BUILD PROGRAMS RESOLVE AFTER THE TARGET IS COMPLETE (§21 A1): its
    // layers and capability defaults included, which the platform adds in the
    // rounds above. The host row's layers and defaults are the build
    // programs' own graph's to choose, when it is prepared.
    state.programsOpen = true;
    if (auto r = drain(); !r) return r;
    step4b_drop_program_edges_from_target(state);
    if (auto r = resolve_mutex_fixed_point(/*buildProgramInstance=*/true, /*finalPass=*/true); !r)
        return r;

    if (auto r = step4b_cycle_check(state); !r) return std::unexpected(r.error());
    if (auto r = step4b_key_identities(state); !r) return r;

    state.emitAdoptionWarnings();
    state.computeUsageRequirements();

    return {};
}


} // namespace mcpp::build
