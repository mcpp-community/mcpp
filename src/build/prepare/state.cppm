// mcpp.build.prepare:state -- the implementation partition holding
// PrepareState and the phase functions' declarations. Imported only by
// this module's own implementation units (driver.cpp and every
// phaseN.cpp): never by the primary interface, which must not import any
// partition (see the file-header comment in prepare.cppm for why -- a
// GCC 16.1 constraint). An implementation partition rather than an
// interface partition for the same reason.
module mcpp.build.prepare:state;

// A partition sees only what it explicitly imports -- unlike an
// implementation unit of this module, it does not implicitly see the
// primary interface. PrepareState needs BuildOverrides, BuildContext,
// PlanNote, CacheMode, TcOrigin and ToolPurpose, all exported from there.
import mcpp.build.prepare;
import mcpp.libs.entry_payloads;
import mcpp.libs.path_identity;

import mcpp.build.prepare_inputs;

import std;
import mcpp.targetside;
import mcpp.build.version_floor;
import mcpp.toolchain.platform;
import mcpp.run;
import nlohmann.json;
import mcpp.manifest;
import mcpp.platform;
import mcpp.source_kind;
import mcpp.modgraph.glob;
import mcpp.modgraph.graph;
import mcpp.modgraph.scanner;
import mcpp.modgraph.validate;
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
import mcpp.toolchain.target_schema;
import mcpp.toolchain.target_select;
import mcpp.toolchain.base;
import mcpp.build.linkage_form;   // #519 — which form each dependency takes
import mcpp.build.plan;
import mcpp.build.flags;          // compute_flags — the per-role contracts (#418)
import mcpp.build.graph_shape;  // #407: the graph says which mode wrote it
import mcpp.build.source_digest;   // TreeDigest
import mcpp.build.tool_store;      // Key, Inputs
import mcpp.build.build_program;
import mcpp.build.directives;   // directive table: mark / fold_private_tail
import mcpp.build.dep_graph;    // queries over the resolved edge graph
import mcpp.build.provisions;   // #359 build-time provisions: table + propagation
import mcpp.build.backend;      // BuildOptions for the tool sub-build
import mcpp.build.ninja;        // make_ninja_backend — driving that sub-build
import mcpp.build.reproducibility;
import mcpp.config;
import mcpp.provider;
import mcpp.provider.select;
import mcpp.provider.runtime_selection;
import mcpp.provider.address_set;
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
import mcpp.project;

namespace mcpp::build {


// The platform key used to read `[toolchain].<platform>` — a pure constant,
// so it lives at file scope rather than in PrepareState: nothing about it
// depends on any phase's state, and every phase that reads it (P1's
// `tcSpecSource` included) can just name it.
const std::string_view kCurrentPlatform = mcpp::toolchain::platform::name();

// Namespace aliases used across several phases (P4's own declarations and
// P7/P9's reuse of its helpers); hoisted here so every phase function sees
// them under the short spelling instead of each repeating the full path.
namespace prov = mcpp::build::provisions;
namespace dg = mcpp::build::dep_graph;

// Sentinel for "the consumer is the main package" (no dep_manifests entry).
// A pure constant; used by both halves of the P4 split (graph_load, graph).
constexpr std::size_t kMainConsumer = static_cast<std::size_t>(-1);

    struct DepCacheIdentity {
        std::string indexName;
        std::string packageName;
        std::string version;
        // "version" | "path" | "git". Only "version" is cacheable: an index
        // package's payload lives in the xpkgs store under a version-keyed
        // directory, so its name, version and packaging revision
        // (`source_identity_suffix`) identify its sources. Path and git
        // checkouts can change under an unchanged identity.
        std::string sourceKind;
        // What identifies the SOURCES when the version does not: the resolved
        // commit for `git`, the package root for `path`, empty for an index
        // package. Read by the tool store, whose key must hold everything
        // that can change a built tool's bytes (#630, item 6).
        std::string sourceRef;
    };

    struct GitLockIdentity {
        std::string source;
        std::string hash;
    };

    struct DependencyEdge {
        std::size_t consumerPackageIndex = 0;
        std::size_t dependencyPackageIndex = 0;
        mcpp::modgraph::DependencyVisibility visibility =
            mcpp::modgraph::DependencyVisibility::Public;
        // #242/#243: the per-edge feature request that THIS consumer made of
        // THIS dependency. Feature activation must consume these off the edge
        // graph (union over all incoming edges) rather than re-scanning only
        // the root manifest's direct deps — otherwise a transitive dep's
        // requested features and its consumer's `default-features = false` are
        // silently dropped (resolution honors them per-edge; activation did not).
        std::vector<std::string> requestedFeatures;
        bool defaultFeatures = true;
        // Of those requests: the features of the consumer that make each, and
        // the ones that bring the edge (`DependencySpec::askedBy`,
        // `broughtBy`); read through `InstanceRequests`.
        std::map<std::string, std::vector<std::string>> askedBy;
        std::vector<std::string> broughtBy;
        // #355: HOST tools this consumer asked the dependency for. Aggregated
        // off the edge graph exactly like requestedFeatures — a transitive
        // consumer's request must not be silently dropped, which is the
        // #242/#243 failure shape.
        std::vector<std::string> requestedTools;
        // mcpp#711: the dependency's programs this consumer ships, built in
        // THIS plan for its target. A package asked for them is scanned and
        // configured here even when every target it declares is a program.
        std::vector<std::string> requestedArtifacts;
        // WHICH CONFIGURATION THE EDGE SERVES, AND WHAT IT ASKS FOR (mcpp#797).
        //
        // `buildTable`: the declaration is in `[build-dependencies]` (or is a
        // compatibility reading of one, `host-module-in-dependencies`), so the
        // edge serves the consumer's BUILD PROGRAM and never its target. It is
        // the declaration's own table and is not inherited: a build
        // dependency's `[dependencies]` are ordinary edges, and they serve the
        // build program only because the package they start from does. Which
        // packages have a target instance follows from reachability over the
        // edges that are not `buildTable` (`step6_instances`).
        //
        // `wantsLibrary`: on a `buildTable` edge, the build program uses the
        // dependency's library (`host-module`, default true unless the edge
        // lists `tools` or `artifacts`, implied by a `rule_module` feature).
        // On an ordinary edge the library is what the edge means, and the
        // field is not read.
        bool buildTable = false;
        // `devTable`: the declaration is in a `[dev-dependencies]` table of the
        // root or a selected member. The dependency serves the consumer's
        // tests: its usage reaches the test units (`PackageRoot::testBuild`),
        // not the consumer's own sources.
        bool devTable = false;
        bool wantsLibrary = false;
        // The edge is of the target's reading of the consumer's table alone
        // (SPEC-004 §4.8): the consumer's instance in a build program does not
        // have it. An edge of this machine's reading alone is a `buildTable`
        // edge, which the target's instance does not have.
        bool targetRowOnly = false;
        bool reexport = false;
        // `embed = true` and its `exclude` (design 2026-11-02 §14.1): the
        // dependency's sources are compiled into the consumer.
        bool embed = false;
        std::vector<std::string> exclude;
        // Assignable macros this edge writes (design 2026-12-08). An edge of
        // the root or of a selected member is a decision; any other edge is a
        // request. `defineDisagreements` are two values of one macro written
        // for this edge. `defineValueErrors` are entries that are not an
        // integer and not a string.
        std::map<std::string, mcpp::pm::DefineValue> requestedDefines;
        std::vector<mcpp::pm::DefineDisagreement> defineDisagreements;
        std::vector<std::string> defineValueErrors;
        // Feature request provenance for mutex-group diagnostics (mcpp#1071):
        // preserves which table and role (request vs decision) each requested
        // feature came from even when multiple declarations merge into one edge.
        struct FeatureRequestSite {
            std::string feature;
            std::string table;
            bool        isDecision = false;
        };
        std::vector<FeatureRequestSite> featureRequestSites;
        // The build program whose resolution first made the edge (§21 A1);
        // empty once the target's resolution makes it too. A program whose
        // record moves to another slot moves the edges it alone made.
        std::string scope;
        // Set on an edge a deferred `[feature-deps]` expansion introduced for
        // one mutex-group instance (mcpp#1071); unset means the edge belongs to
        // both instances, as an ordinary dependency table entry does.
        std::optional<MutexGroupInstance> mutexGroupInstance;
        bool matches_mutex_instance(MutexGroupInstance instance) const {
            return !mutexGroupInstance || *mutexGroupInstance == instance;
        }
    };

    struct GraphRequest {
        std::size_t consumerPackageIndex = 0;
        std::size_t dependencyPackageIndex = 0;
        std::string key;        // the dependency key as the requester wrote it
        std::string table;      // `DependencySpec::declaredIn`
    };

    struct DependencyLinkForm {
        mcpp::build::linkage_form::PackageFacts facts;
        mcpp::build::linkage_form::Resolution   answer;
        // The package has a library form to report: a package of programs or
        // rules has none, and is neither recorded nor offered to a program.
        bool recorded = false;
    };

    struct ResolvedKey {
        std::string ns;
        std::string shortName;
        // The patch set's digest, for a variant (design 2026-11-02 §14.1):
        // a patched library is another library, so two patch sets of one
        // package are two identities, resolved, built and cached apart.
        std::string variant;
        // THE PROGRAM WHOSE RESOLUTION THIS IS (design 2026-11-19 §21 A1,
        // mcpp#972): empty for the target's, `build:<package>@<version>` for a
        // build program's. A C++ program loads one version of a package; two
        // programs do not constrain each other, so each build program's
        // `[build-dependencies]` closure is resolved apart from the target's
        // and from every other program's. Records of one package in several
        // scopes share its slot while they share its version.
        std::string scope;
        auto operator<=>(const ResolvedKey&) const = default;
    };

    struct ResolvedRecord {
        std::string version;            // empty for path/git deps
        std::string constraint;         // AND-combined original constraints (version src only)
        std::string requestedBy;        // human-readable for error messages
        std::string source;             // "version" | "path" | "git" — for type-clash check
        // The declaration's identity beyond `source`, so a SECOND declaration
        // of the same (ns, name) can be compared for "the same reference"
        // rather than merely "the same kind". `git`: "<url>#<refKind>=<ref>",
        // from the DECLARED ref (never the resolved commit — comparing two
        // branch names must not need a network round trip to decide whether
        // they conflict). `path`: the canonical absolute directory. `version`:
        // the original constraint string ("*" for none). See the
        // `dependency/source-override` decision at the resolve hit (2026-09-13
        // #630 record, §2.2).
        std::string sourceRef;
        // True when this record's declaration came from the root manifest's
        // own [dependencies]/[dev-dependencies]/[build-dependencies]
        // (`item.consumerDepIndex == kMainConsumer` at the time the record
        // was created). Bounds the root's privilege to override a
        // conflicting declaration of the SAME identity the way
        // `DependencySpec::linkage` is honoured only on the project's
        // edges — see dep_spec.cppm.
        bool        fromRoot = false;
        // True when that declaration is a selected workspace member's own:
        // `fromRoot` without being the virtual root's member edge. Two
        // selected members that disagree about one dependency are refused,
        // since neither outranks the other.
        bool        fromSelectedMember = false;
        // The root declared it with `override = true` (T2); mcpp.lock says so.
        bool        overridden = false;
        // Reached ONLY through [dev-dependencies]. mcpp.lock excludes these:
        // dev-deps are resolved under `mcpp test` and not under `mcpp build`, so
        // recording them makes a VCS-committed file depend on which command ran
        // last and ping-pong between the two. The lock must be a function of the
        // MANIFEST, not of the command. Cleared the moment a non-dev consumer
        // asks for the same package.
        bool        devOnly = false;
        std::size_t depIndex = 0;       // index into dep_manifests/packages-1 (for in-place re-fetch)
        std::vector<std::string> linkFlagsAdded;  // entries appended to m->buildConfig.ldflags by this dep
        // A variant's patches, as its edge stated them (absolute paths), for
        // the lock (design 2026-11-02 §14.1).
        std::vector<std::string> patches;
        // How the edge's manifest wrote them and where it lives (DependencySpec): what the lock
        // needs to write each patch as a document path (SPEC-020 §10).
        std::vector<std::string> patchesDeclared;
        std::string              patchesOrigin;
        // `constraint`, by who asked: a request made by a version a merge has
        // since replaced is withdrawn with that version (supersededRequesters).
        std::vector<std::pair<std::string, std::string>> constraintsBy;
    };

    struct WorkItem {
        std::string                          name;                // dep map key as written
        mcpp::manifest::DependencySpec       spec;                // copy (we may mutate version)
        std::string                          requestedBy;         // who asked for it
        std::string                          originalConstraint;  // spec.version BEFORE pinning (for SemVer merge)
        std::size_t                          consumerDepIndex;    // dep_manifests slot of who pushed this child; kMainConsumer for main
        std::filesystem::path                resolveRoot;         // base dir for relative path deps (empty = use project root)
        bool                                 devOnly = false;     // seeded from [dev-dependencies]; inherited by children
        // Seeded from `[build-dependencies]`, and inherited by children the
        // same way `devOnly` is. It answers "does this serve the build or the
        // target", which is a different question from "which build-time
        // product do I want" — that one is answered per edge by `tools` and
        // `host-module`, and the two are orthogonal. A package linked into the
        // target that also provides a tool is written once, in
        // `[dependencies]`, with a `tools` request on it.
        bool                                 buildOnly = false;
        // The item was declared in its consumer's `[build-dependencies]`. NOT
        // inherited, unlike `buildOnly`: it is the table of this one
        // declaration, which is what an edge records (DependencyEdge).
        bool                                 fromBuildTable = false;
        // The root's override answered this request (T2): its source is the
        // root's, and the platform's version group does not bind it.
        bool                                 overridden = false;
        // Last, since items are written positionally. `=<version>` where the platform's version group binds this request
        // (SPEC-013 §7.5). It is a constraint of the request as the written one
        // is, so it enters the resolution record and every later merge: a
        // request of the same package that the group does not bind (a build
        // program's) is then resolved with it, in whichever order the two
        // arrive (mcpp#956).
        std::string                          groupConstraint;
        // The package is named by its place alone (`platform = { path = "..." }`): no table holds a key for it, and
        // its identity is the one its manifest declares.
        bool                                 byPlace = false;
        // The request is of the target's reading of its consumer's table
        // alone: a `[target.<selector>.dependencies]` entry the row of this
        // machine does not match (SPEC-004 §4.8). Its edge does not make the
        // dependency a module of a build program.
        bool                                 targetRowOnly = false;
        // The program whose resolution the request belongs to (ResolvedKey::
        // scope): set where a package's `[build-dependencies]` are seeded, and
        // inherited by every request below them.
        std::string                          scope;
        // Deferred `[feature-deps]` expansion of one mutex-group instance
        // (mcpp#1071): unset for an ordinary request.
        std::optional<MutexGroupInstance>    mutexGroupInstance;
    };

    struct DeclaringManifest {
        std::string path;
        bool        namespaceDeclared = false;
    };

    struct GitClone {
        std::filesystem::path root;
        std::string url, refKind, ref;
    };

// A build program as its graph compiled it (host_graph.cpp, mcpp#797): where
// the binary is, the identity it was compiled from -- which the program's run
// cache keys on -- and how long the compile took when this build made it.
struct BuildProgramBinary {
    std::filesystem::path     path;
    // What its compile read: the prediction and the files observed (design
    // 2026-11-21, build programs' inputs §3.2). The run cache is keyed on it.
    std::string               identity;
    std::chrono::milliseconds compile{0};
    // The argv that runs it, `{}` the program, when the host graph has a
    // platform (an ok image run by okrun, SPEC-013 §6); empty: run directly.
    std::vector<std::string>  runner;
    // The files its compile read that no package identity covers: below its
    // own package, or outside every package and the store.
    std::vector<std::filesystem::path> reads;
};

// PrepareState carries prepare_build's working state across the phases it
// decomposes into (see the layout comment at the top of prepare.cppm). Each
// phase is an ordinary function taking `PrepareState&`; the state itself is
// constructed once, in driver.cpp's prepare_build(), and lives for the
// whole call — including across a phase that stores a closure for a LATER
// phase to call (resolve_target_toolchain, defined in toolchain_resolver.cpp's P2 and
// called from P5): such a closure captures `state` itself rather
// than individual locals, so it stays valid no matter which phase's stack
// frame created it.
//
// A member exists here because some phase after the one that computes it
// still reads it, or because a stored closure needs it to remain valid past
// its own phase — several members exist ONLY for that second reason and are
// never read by name from another phase (bootstrap_checked, kMainConsumer's
// siblings). A value read and written within a single phase stays an
// ordinary local in that phase's function body; it does not move here.
//
// Not copied: copying this by value would copy every dependency-graph and
// plan structure prepare_build ever builds, silently, at whichever call
// happened to pass it by value instead of by reference.
// WHICH ROW AND WHICH PROVIDER A REQUEST WAS GIVEN (SPEC-016 §4), as the report,
// the machine output, the lock and `mcpp why target` state it.
struct TargetChoice {
    std::string request;      // as written: `--target`, `[build] target`, the default
    std::string identity;     // the row taken
    std::string provider;     // its provider; empty when no provider serves it
    int         priority = 0;
    bool        fallback = false;   // the first candidate was not available here
    std::string why;          // why the first candidate was not taken
    std::vector<mcpp::toolchain::target::Candidate> candidates;
};

// The selection context of a configuration (prepare/target_choice.cpp): this host,
// MSVC's presence, a declared family, a provider chosen by name, and the
// priorities `[target.<selector>.priority]` of the project and the machine set.
mcpp::toolchain::target::Context target_context(std::span<const mcpp::manifest::platform::Override> project,
                                                std::span<const mcpp::manifest::platform::Override> config,
                                                std::string family, std::string provider,
                                                std::function<bool()> msvcInstalled);

struct PrepareState {
    PrepareState(bool print_fingerprint_, bool includeDevDeps_,
                 std::vector<mcpp::manifest::Target> extraTargets_,
                 BuildOverrides overrides_)
        : print_fingerprint(print_fingerprint_),
          includeDevDeps(includeDevDeps_),
          extraTargets(std::move(extraTargets_)),
          overrides(std::move(overrides_)),
          // Which tool tiers this invocation needs. Named once so the two
          // provisioning passes cannot disagree — a `mcpp build` that
          // installed the run tier and a `mcpp run` that did not would be the
          // same defect twice.
          toolPurpose(overrides.will_run ? ToolPurpose::Run : ToolPurpose::Build) {
        // A host tool of a group member is built under the group of the build
        // that asked (BuildOverrides::version_group).
        if (!overrides.version_group.empty()) {
            platformGroup     = overrides.version_group;
            platformGroupFrom = overrides.version_group_from;
            platformGroupRead = true;
        }
    }

    PrepareState(const PrepareState&) = delete;
    PrepareState& operator=(const PrepareState&) = delete;

    // ── prepare_build's parameters, unchanged for every phase ──────────────
    bool print_fingerprint;
    bool includeDevDeps;
    std::vector<mcpp::manifest::Target> extraTargets;
    BuildOverrides overrides;
    const ToolPurpose toolPurpose;

    // ── P0: manifest and workspace resolution ───────────────────────────────
    std::string unservedTargetDiagnosis;
    std::optional<std::filesystem::path> appleSdkLocated;
    std::optional<mcpp::toolchain::base::AppleSdk> appleSdkFound;
    bool iosFloorFromSdk = false;
    std::string pinReplacedDefault;
    std::optional<std::string> hostSpecBeforeRowPin;
    std::string graphCompilerRequiredBy;
    std::string graphCompilerFamily;
    std::string graphCompilerReplaced;
    std::string requestedCAbi;
    std::string targetDisplayName;
    std::string targetPinCandidate;
    bool targetPinIsCapability = false;
    std::string targetRowPin;
    // A PROVIDER THAT PAIRS WITH THE DECLARED COMPILER SUPPLIES THE SYSTEM
    // (SPEC-016 §6): the payload the row's own toolchain names (the MinGW-w64
    // payload of `x86_64-windows-gnu`) is then the declared clang's sysroot and
    // C++ runtime. Empty when the compiler is the row's own.
    std::string pairedSystem;
    std::string targetRowName;
    TargetChoice targetChoice;
    // The request names a row no definition knows yet, assumed while the platform
    // chosen for it is fetched (mcpp#911 G1).
    bool provisionalTarget = false;
    // The row of the identity, with the facts of the provider that serves it
    // (its toolchain, C library, linkage, platform) in place of the default
    // provider's.
    std::optional<mcpp::toolchain::triple::TargetInfo> selectedTarget;
    bool tcSpecIsMsvc = false;
    std::optional<std::filesystem::path> root;
    std::optional<mcpp::project::EffectiveManifest> effective;
    std::expected<mcpp::manifest::Manifest, std::string> m = std::unexpected(std::string{});
    std::optional<mcpp::manifest::Manifest> wsManifest;  // keep workspace manifest alive
    // The members this plan builds (workspace design 2026-09-29 §15), by
    // normalised directory, each with the directory below `bin/` its products
    // are placed in. Empty outside a workspace plan. The members as written in
    // `[workspace] members`, in selection order, beside it.
    std::map<std::filesystem::path, std::string> selectedMembers;
    std::vector<std::string> selectedMemberPaths;
    // Each selected member's directory and manifest, as loaded when the
    // selection was made: read by what runs before the graph is walked (the
    // index refresh), which a root's own declarations reach and a member's
    // must as well (`declaredByRoot`).
    std::vector<std::pair<std::filesystem::path, mcpp::manifest::Manifest>> selectedMemberManifests;
    // `--features <dependency>/<feature>` tokens, by the selected member that
    // declares the dependency key: the forwards its edges receive.
    std::map<std::filesystem::path, std::vector<std::pair<std::string, std::string>>>
        memberCliForwards;
    // The test targets a selected member receives (`BuildOverrides::
    // member_targets`), by the same key.
    std::map<std::filesystem::path, std::vector<mcpp::manifest::Target>> memberTargets;
    // The profile's own compile flags (`[profile.<name>] cflags`/`cxxflags`),
    // which a root receives; in a workspace plan every selected member does.
    std::vector<std::string> profileCflags, profileCxxflags;
    bool workspacePlan() const { return !selectedMemberPaths.empty(); }
    // ── The packaging pass: which packed member a package acts for ──────────
    //
    // `mcpp pack` over several members plans them as one graph (member
    // selection design 2026-09-30, K1), and a package of it may serve one
    // member, several, or be a member itself. A program that provides a pack
    // format submits an action against the staged tree of the member it packs,
    // so each program must be told which member that is: its own when it is a
    // selected member, the one selected member whose closure reaches it when
    // exactly one does, and none when several do (`pack_owner`). The closures
    // are read from the dependency edges recorded while the graph was walked,
    // which is why this is asked for only after the graph is complete.
    //
    // Empty, and never asked for, when the plan holds fewer than two selected
    // members: its one subject is what every package acts for.
    std::map<std::string, std::vector<std::string>> packReach;
    bool packReachComputed = false;
    std::size_t selectedMemberCount() const {
        std::size_t n = 0;
        for (std::size_t i = 1; i < packages.size(); ++i)
            if (packages[i].selectedMember) ++n;
        return n;
    }
    void computePackReach() {
        if (packReachComputed) return;
        packReachComputed = true;
        if (selectedMemberCount() < 2) return;
        for (std::size_t m = 1; m < packages.size(); ++m) {
            if (!packages[m].selectedMember) continue;
            std::vector<bool> reached(packages.size(), false);
            reached[m] = true;
            for (bool grew = true; grew;) {
                grew = false;
                for (auto const& r : graphRequests)
                    if (r.consumerPackageIndex < reached.size() && reached[r.consumerPackageIndex]
                        && r.dependencyPackageIndex < reached.size()
                        && !reached[r.dependencyPackageIndex]) {
                        reached[r.dependencyPackageIndex] = true;
                        grew = true;
                    }
            }
            const auto member = mcpp::build::qualified_package_name(packages[m].manifest);
            for (std::size_t i = 1; i < packages.size(); ++i)
                if (reached[i])
                    packReach[mcpp::build::qualified_package_name(packages[i].manifest)]
                        .push_back(member);
        }
    }
    // Why package `i` has no stage when several packed members reach it: such a
    // package acts for none of them (`pack_owner`). Empty otherwise.
    std::string packSharedWhy(std::size_t i) {
        computePackReach();
        if (i >= packages.size()) return {};
        const auto name = mcpp::build::qualified_package_name(packages[i].manifest);
        auto reach = packReach.find(name);
        if (reach == packReach.end() || reach->second.size() < 2) return {};
        std::string members;
        for (auto const& m : reach->second) members += (members.empty() ? "'" : ", '") + m + "'";
        return std::format("package '{}' is reached by the packed members {}", name, members);
    }
    // What the packaging pass tells the programs that act for package `i`, or
    // null when there is none to tell: outside a packaging pass, for a package
    // several packed members reach, and for a member that has no stage.
    const BuildOverrides::PackStage* packStageOf(std::size_t i) {
        auto& stages = overrides.pack_stages;
        if (stages.empty()) return nullptr;
        if (selectedMemberCount() < 2) return &stages.begin()->second;
        computePackReach();
        if (i >= packages.size()) return nullptr;
        const auto name = mcpp::build::qualified_package_name(packages[i].manifest);
        auto reach = packReach.find(name);
        if (reach == packReach.end()) return nullptr;
        auto stage = stages.find(pack_owner(name, reach->second));
        return stage == stages.end() ? nullptr : &stage->second;
    }
    // The selected member package `i` acts for in a plan of several members:
    // itself when it is one, the one member whose closure reaches it when
    // exactly one does, and none (empty) otherwise, by `pack_owner`'s rule. It
    // is what a name the package's actions use is resolved against when two
    // members give that name to different things (`${mcpp.target_file:}`).
    std::string actingMemberOf(std::size_t i) {
        if (selectedMemberCount() < 2 || i >= packages.size()) return {};
        computePackReach();
        const auto name = mcpp::build::qualified_package_name(packages[i].manifest);
        auto reach = packReach.find(name);
        return reach == packReach.end() ? std::string{} : pack_owner(name, reach->second);
    }
    // The packaging pass's values of a build program's environment, for the
    // program of package `i`. A package that acts for no packed member is told
    // nothing, not even the format: its answer cannot depend on a request it
    // has no member to serve, so its program is not run again for it, and one
    // run serves every member that reaches it.
    void fillPackEnv(mcpp::build::BuildProgramEnv& env, std::size_t i) {
        if (overrides.pack_stages.empty()) {
            env.packFormat = overrides.pack_format;
            return;
        }
        if (const auto* stage = packStageOf(i)) {
            env.packFormat          = overrides.pack_format;
            env.packStageDir        = stage->dir;
            env.packStrip           = stage->strip;
            env.packDebugSymbolsDir = stage->debugSymbolsDir;
            env.packCompress        = stage->compress;
        }
    }
    // `--features` as the command gave it. A workspace plan hands the tokens to
    // its members and clears `overrides.features`; the request is still what
    // the build was asked for, and what its fast-path record names.
    std::string requestedFeatures;
    // A package of a workspace plan that is a member of the workspace, selected
    // or reached as another member's dependency (the workspace's own package
    // included): its build program runs where a root's does (§15).
    std::function<bool(std::size_t)> isWorkspaceMemberPackage;
    // The selected member whose directory is `dir`, when there is one: the
    // key into `selectedMembers` and `memberCliForwards` (its links followed,
    // so a symbolic link in the path names the same member; SPEC-020).
    std::optional<std::filesystem::path> selectedMemberAt(const std::filesystem::path& dir) const {
        if (selectedMembers.empty()) return std::nullopt;
        const auto key = mcpp::libs::path_identity::resolved(dir);
        if (selectedMembers.contains(key)) return key;
        return std::nullopt;
    }
    // A declaration the root makes: the root manifest's own
    // (`consumerDepIndex == kMainConsumer`), or, in a workspace plan, a
    // selected member's. Each selected member stands where the root stood
    // before a workspace became one plan (workspace design 2026-09-29 §15):
    // the virtual root of 2026.9.29.1 declares nothing but its members, so a
    // rule that read only its edges treated a rooted workspace's own
    // declarations as a dependency's. Every privilege the root's own edges
    // hold asks this one question: the dependency kind clash and the
    // reference clash, the git lock, the identity a declaration adopts,
    // which target-side candidates are direct, and the index refresh. A
    // declared `linkage` is the project's and asks `statesLinkForms`. (The
    // refusal to mangle the root's sources stays with the root alone; see the
    // multi-version branch in graph.cpp.)
    bool declaredByRoot(std::size_t consumerDepIndex) const {
        if (consumerDepIndex == kMainConsumer) return true;
        const auto i = consumerDepIndex + 1;
        return i < packages.size() && packages[i].selectedMember;
    }
    // A package whose edges state the project's link forms (SPEC-004 §3.1.1, mcpp#1122): the root,
    // a selected member, and a member of the root's workspace the build reaches. A member's code is
    // in the images this build makes whether the command selected it or another member reached it,
    // and a form its code needs holds in both; a package outside the workspace states none.
    bool statesLinkForms(std::size_t i) const {
        if (i == 0) return true;
        if (i >= packages.size() || packages[i].hostInstance) return false;
        if (packages[i].selectedMember) return true;
        return wsManifest && !runtimeWorkspaceRoot.empty()
            && mcpp::project::is_workspace_member(*wsManifest, runtimeWorkspaceRoot, packages[i].root);
    }
    // The refusal of two selected members that point one dependency at two
    // checkouts, `first` and `second` each saying how and by whom: neither
    // outranks the other, and one configuration holds one checkout.
    std::string twoMembersRefusal(const ResolvedKey& key, std::string_view first,
                                  std::string_view second) const {
        const auto name = qualifiedKey(key);
        return std::format("dependency '{}' is declared as {} and as {}, two members "
                           "this build selects.\n       A configuration holds one "
                           "checkout of a package: declare '{}' alike in both.",
                           name, first, second, name);
    }
    // The manifests that hold the root declarations of `consumerDepIndex`:
    // the root manifest, or a selected member's two copies (its load record
    // in `dep_manifests` and its package's snapshot). Empty for any other
    // consumer. A write that states what a root declaration resolved to
    // writes all of them, so no reader sees the stale one.
    std::vector<mcpp::manifest::Manifest*> rootDeclarationManifests(std::size_t consumerDepIndex) {
        if (consumerDepIndex == kMainConsumer) {
            if (!m) return {};
            return {&*m};
        }
        if (!declaredByRoot(consumerDepIndex)) return {};
        std::vector<mcpp::manifest::Manifest*> out{&packages[consumerDepIndex + 1].manifest};
        if (consumerDepIndex < dep_manifests.size() && dep_manifests[consumerDepIndex])
            out.push_back(dep_manifests[consumerDepIndex].get());
        return out;
    }
    std::filesystem::path runtimeWorkspaceRoot;
    // THE TARGET THE PERSON'S ENVIRONMENT MAKES THE DEFAULT (design 2027-01-01 §6.1), and the order of platforms it
    // was read from; empty where the build states a target or a toolchain that decides one, or none is declared.
    std::string environmentTarget;
    std::string environmentOrder;
    // The platform that order begins with, whatever the build states; empty for a host tool and where none is declared.
    std::string environmentFirst;
    mcpp::provider::runtime::RuntimeSelection runtimeSelection;
    std::filesystem::path workRoot;
    // The project whose `.mcpp/` the custom indices are registered in and their
    // packages installed into: `overrides.project_index_root`, else the project
    // being built. A host tool's sub-build takes the directory it writes into
    // (`workRoot`): its project is another package's directory, for a version
    // dependency the store's copy. A description reads what its project holds.
    std::filesystem::path projectIndexRoot() const {
        if (!overrides.project_index_root.empty()) return overrides.project_index_root;
        return overrides.describes() ? *root : workRoot;
    }
    // Where the packages of the custom indices are looked for, in order. What a
    // tool package's own `.mcpp/` already holds (a group member's, built with
    // the group) is read there, and never written.
    std::vector<std::filesystem::path> projectIndexReadRoots() const {
        const auto written = projectIndexRoot();
        if (!overrides.project_index_root.empty() || written == *root) return {written};
        return {*root, written};
    }
    std::vector<PlanNote> planNotes;
    std::map<std::string, mcpp::pm::LockedGitSource> gitLockAnchors;
    // ONE COMMIT FOR ONE BRANCH OF A REPOSITORY IN ONE RESOLUTION (mcpp#1089):
    // `<url>#branch=<name>` to the commit the first package of that branch
    // resolved, and whether mcpp.lock gave it. Every later package of the same
    // branch takes it, so a path dependency inside one checkout and a git
    // dependency on the same member name one commit and one source.
    struct BranchCommit {
        std::string commit;
        bool        fromLock = false;
    };
    std::map<std::string, BranchCommit> gitBranchCommits;
    // THE ARCHIVE A PACKAGE WAS READ FROM (design 2026-12-18 D12, mcpp#1098).
    // An index entry's payload is one archive unpacked, the archive named by
    // the sha256 its descriptor states; a package inside it is that archive's
    // member at a relative path, whichever copy of the archive it was read
    // from. Several entries of one repository name one archive and each is
    // unpacked apart, so a path edge between two members reached two
    // directories and was taken for two sources. `root` is the copy's
    // directory. A package read from the project's tree has none, and a
    // checkout is named by its commit already.
    struct SourceArchive {
        std::string           sha256;
        std::filesystem::path root;
    };
    // By dependency slot, for the packages read from an archive.
    std::map<std::size_t, SourceArchive> archiveOfSlot;
    // By the package root a version dependency was loaded at, as the loader
    // read it from the descriptor; the slot takes it when it is filled.
    std::map<std::filesystem::path, SourceArchive> archiveOfRoot;
    // The versions mcpp.lock records for the packages the platform put in the
    // graph (`origin = "platform"`), by qualified name: a platform selected by a
    // series (`^0.24`) is taken at the recorded release while it satisfies the
    // series, until `mcpp update` drops the entry (SPEC-013 §14).
    std::map<std::string, std::string> platformLockAnchors;
    // THE PLATFORM'S VERSION GROUP AS A CONSTRAINT (SPEC-013 §7.5): its
    // `[platform.versions]`, read as soon as the platform package is in the
    // graph, so that each later request of a member resolves to the group's
    // version or is refused naming both.
    std::map<std::string, std::string> platformGroup;
    std::string platformGroupFrom;   // `openkal-platform 0.24.1`, for a refusal
    bool platformGroupRead = false;
    // The release a platform selected as a series took in this pass, when
    // neither an exact version nor mcpp.lock chose it: a refusal by its version
    // group moves the series below it (design 2026-11-19 §21 A5).
    std::string platformSeriesTook;
    std::map<std::string, std::string> packageIdentityLockAnchors;
    // mcpp.lock as this run read it (design 2026-10-26 §4.1): the write at the
    // end compares, so a lock another run wrote meanwhile is not overwritten.
    std::filesystem::path lockReadPath;
    std::optional<std::string> lockReadText;   // nullopt: there was no file
    // The version the toolchain the project states resolved to, for the lock to
    // record (SPEC-006 §2.7); none when the project states none, or when
    // `--locked` keeps the lock as it is.
    std::optional<mcpp::pm::LockedToolchain> toolchainLocked;
    CacheMode cacheMode{};

    // ── P1: toolchain spec resolution, target axis, L1 cfg merge ────────────
    // `get_cfg`, `provide_runtime_payload`,
    // `msvc_usable_either_origin`, `native_first_run_spec`, `tcSpecSource`,
    // `resolvedAccel`, `cfgCtx` and `add_once` are closures that outlive P1
    // (later phases call them by name): each captures `state` itself, not the
    // individual fields below, so it stays valid regardless of which phase's
    // stack frame created it (see the PrepareState comment above).
    std::filesystem::path explicit_compiler;
    // The tools the payload of `explicit_compiler` states by role (its descriptor's, else its
    // built-in entry's; design 2026-12-21 D5), given to the toolchain under the roles a project
    // stated (step2_apply_payload_tools).
    std::vector<mcpp::toolchain::Toolchain::ToolOverride> payloadTools;
    std::optional<mcpp::config::GlobalConfig> cfg_opt;
    bool bootstrap_checked = false;
    std::function<std::expected<mcpp::config::GlobalConfig*, std::string>(bool)> get_cfg;
    mcpp::runtime::RuntimeBinding runtimeBindingSnapshot;
    std::string projectSubosBin;
    // A package of the project's own index was installed through the
    // project's environment (mcpp#1081): its run-time dependencies live in
    // that environment's library view.
    bool projectEnvironmentInstalled = false;
    std::string runtimePayload;
    std::filesystem::path runtimeLibDir;
    bool runtimePayloadProvided = false;
    std::function<std::expected<void, std::string>(const mcpp::toolchain::XimToolchainPackage&,
                                                   const std::filesystem::path&)> provide_runtime_payload;
    std::string effectiveProfile;
    // The level of the build (`[build] reproducibility`), settled with the
    // root's manifest.
    mcpp::build::reproducibility::Level reproducibility = mcpp::build::reproducibility::Level::Default;
    std::vector<std::filesystem::path> storeRoots;
    // The payloads of those stores this build reads (`name_store_payloads`). `ofToolchain`: the compiler's and its C
    // library's, which every unit reads and no command need name.
    struct StorePayload {
        std::filesystem::path dir;
        int                   revision = 0;
        bool                  ofToolchain = false;
        // The digest of what the package's description writes into it (`generated_files`); empty: nothing.
        std::string           written;
        std::string name() const { return std::format("{}/{}", dir.parent_path().filename().string(), dir.filename().string()); }
        // What an entry of a cache states of it: nothing where it is as first packaged.
        mcpp::libs::entry_payloads::Payloads stated() const;
    };
    std::vector<StorePayload> storePayloads;
    std::optional<std::string> tcSpec;
    TcOrigin tcOrigin{};
    bool tcFromCommandLine = false;
    bool tcFromConsumer = false;
    std::function<std::string()> tcSpecSource;
    std::function<bool()> msvc_usable_either_origin;
    std::function<std::string()> native_first_run_spec;
    bool windowsGnuFirstRun = false;
    std::function<std::string()> resolvedAccel;
    std::function<cfgpred::Ctx()> cfgCtx;
    std::optional<mcpp::toolchain::platform::TargetPlatform> targetPlatform;
    // The root's ABI (render_abi): resolved in the toolchain phase, rendered
    // into the root there and into each dependency where it is loaded.
    AbiRecord abi;
    std::function<void(std::vector<std::string>&, std::string_view)> add_once;
    std::optional<mcpp::toolchain::Toolchain> tc;
    bool firstRunNeedsTargetPass = false;
    bool targetPassDone = false;

    // ── P2: the toolchain resolver, defined here and called from P5 ─────────
    // A std::function, not auto, because the first-run branch inside calls
    // back into it (see the comment at its definition). Captures `state`
    // itself, like every other stored closure here.
    std::function<std::expected<void, std::string>()> resolve_target_toolchain;

    // ── P3: xlings payload before the dependency graph is built ─────────────
    std::function<std::string()> host_spec_for_build_program;
    std::optional<std::pair<std::filesystem::path, mcpp::toolchain::Toolchain>> hostTcCache;
    std::function<std::expected<
        std::pair<std::filesystem::path, mcpp::toolchain::Toolchain>, std::string>()>
        host_tc_for_build_program;
    std::string resolvedTargetCanonical;
    // See its assignment: a pointer because a PrepareState member cannot be a
    // reference, not because ownership is in question -- it always aliases
    // either wsManifest or m, both of which outlive every phase.
    const mcpp::manifest::Manifest* runtimeOwnerManifest = nullptr;

    // ── P4: the dependency graph ─────────────────────────────────────────────
    // Escaping closures called again from P6/P7/P13 (fillXpkgDirs,
    // fillDepDirs, adoptActionOutputs, markDirectiveTail, computeUsageRequirements,
    // graph_xlings_split), plus the closures THEY call that are themselves
    // referenced by reference from inside those (compilesHere,
    // bareBindingsFor, isProgramOnlyPackage, isArtifactPackage,
    // publishedNamesFor, appendUniqueFlags, appendUniquePaths,
    // appendUniquePath): every one of the latter is a local lambda that would
    // otherwise be captured by reference into one of the former and dangle
    // the moment that former's phase returns, which the compiler cannot
    // detect (nothing outside the escaping closure's own body names them).
    std::vector<mcpp::modgraph::PackageRoot> packages;
    // The features active in the instance this plan compiles: the target
    // instance's where the package has one, the build-program instance's
    // otherwise (mcpp#797). A request made only through `[build-dependencies]`
    // does not reach a target instance (R3).
    std::vector<std::vector<std::string>> activeFeaturesByPackage;
    // The features of each package's build-program instance (empty where it
    // has none). The build program's graph activates the same set; payloads a
    // feature declares serve this build in either instance.
    std::vector<std::vector<std::string>> buildProgramFeaturesByPackage;
    std::map<std::string, std::string> xlingsWinner;
    // The `[xlings.workspace]` addresses the early pass provisioned, the
    // root's then the graph's: the payloads a build program's PATH states
    // (set_build_program_path).
    std::vector<std::string> statedXlingsSpecs;

    // ── Sources (mcpp#755): see sources.cpp ─────────────────────────────────
    // The decision record, one entry per subject, and the subjects whose
    // `Using` line has been printed (each is printed once per prepare).
    std::vector<SourceDecision> sources;
    std::set<std::string> announcedSources;
    // Where an overridden payload comes from, resolved once per package key:
    // the environment variable, the project's `[xlings.overrides]`, then
    // config.toml. A key with no override maps to nullopt.
    struct PayloadOverride {
        std::string root;      // the directory `xpkg_dir` answers
        std::string program;   // the program, when the override named one
        std::string version;   // the version it states, empty when none
        SourceClass cls = SourceClass::Custom;
        std::string originKind, originFile, originKey;
        int         originLine = 0;
    };
    std::map<std::string, std::optional<PayloadOverride>> payloadOverrideCache;
    // Package keys whose payload this build does not install: overridden, or
    // declared `provision = "on-request"` and not asked for (yet). And the
    // addresses so skipped, for the run-tier record in plan.cpp.
    std::set<std::string> xlingsOverridden;
    std::set<std::string> xlingsDeferred;
    std::set<std::string> xlingsSkipped;
    // Package keys a build program asked for, installed on request.
    std::set<std::string> requestedPayloads;
    // What the provider's scope has opted into, with what starts its programs (`mcpp::xpkg_command`): asked when
    // a build program is first told of a declared payload, and again after one is installed on request.
    std::optional<std::vector<mcpp::provider::InstalledPackage>> installedPackages;
    // A toolchain named by path, or stated by the build program (mcpp#755):
    // the description the resolver uses, and the decision it is reported as.
    std::optional<mcpp::manifest::LocalToolchain> localToolchain;
    SourceDecision localToolchainOrigin;
    // A toolchain phase that stated `spec` and `sysroot`: a program stating
    // the target's base (design 2026-10-23 §3.5), with where it said so.
    std::string programSysroot;
    SourceDecision programSysrootOrigin;
    // THE TARGET BASE STATEMENT, decided once per target (base.cpp) and read
    // by every site that used to read `[target.<t>].sysroot` itself.
    std::optional<mcpp::toolchain::base::Statement> baseStatement;
    std::string baseStatementFor;
    // Decided by the engine's tier before the dependency graph was loaded:
    // asked again once it is (a provider's base yields to a graph supplier).
    bool baseStatementProvisional = false;
    // The artifact's runtime when a stated base re-derived it (§4.2 step 6).
    // `runtimeBindingSnapshot` stays what the COMPILER runs on and what a
    // host sub-build inherits; the plan and the context read this one.
    std::optional<mcpp::runtime::RuntimeBinding> targetRuntimeBinding;
    // The execution host's wrapper for this target (§3.7), with its origin.
    std::vector<std::string> runUnder;
    SourceDecision runUnderOrigin;
    // `[toolchain] <key> = { configure = "build.mcpp" }` and this is the first
    // pass: the toolchain resolved is the bootstrap, and the root build
    // program runs its toolchain phase once host modules are registered.
    bool toolchainConfigure = false;
    // The toolchain that compiles and runs build programs, when it is not the
    // build toolchain on a native build: `[toolchain] bootstrap`, or the
    // toolchain that ran the toolchain phase. Empty otherwise.
    std::string bootstrapSpec;
    std::vector<std::unique_ptr<mcpp::manifest::Manifest>> dep_manifests;
    std::vector<DepCacheIdentity> dep_cache_identities;
    // The content digest of each tree that can change in place, once per
    // preparation (`tree_digest`, mcpp#974).
    std::map<std::string, TreeDigest> treeDigests;
    std::map<std::string, GitLockIdentity> root_git_lock_identities;
    // Git dependencies reached through another package, by qualified
    // identity; written to mcpp.lock beside the root's and read back as their
    // anchors.
    std::map<std::string, GitLockIdentity> transitive_git_lock_identities;
    std::vector<DependencyEdge> dependencyEdges;
    std::vector<GraphRequest> graphRequests;
    std::map<std::size_t, DependencyLinkForm> dependencyLinkForms;
    // Every package of a consumer's build program's graph: the libraries the
    // program uses and everything they reach (mcpp#797). Their payloads are
    // what the program asks `xpkg_dir` about.
    std::map<std::size_t, std::vector<std::size_t>> buildProgramLibrariesByConsumer;
    std::string runnerProvider;
    std::map<std::string, std::string> namedRunnerProvider;
    std::vector<std::string> rootReq;
    mcpp::build::provisions::Propagation provisionGraph;

    std::function<std::expected<
        std::pair<std::vector<std::string>, std::vector<std::string>>,
        std::string>()> graph_xlings_split;
    std::function<void()> computeUsageRequirements;
    // The assignable macros this build resolved, one row per package that
    // declares them. `mcpp why defines` prints the rows.
    std::vector<DefineResolution> defineResolutions;
    // The digest each index entry states, by (namespace, name, version).
    std::map<std::tuple<std::string, std::string, std::string>, std::string> entryDigests;
    // The same entries' `mcpp_prebuilt`, where one states it.
    std::map<std::tuple<std::string, std::string, std::string>, std::string> entryPrebuilts;
    // LIBRARY PACKAGES (SPEC-014 §4.9). `libraryPackages`: what `mcpp pack` wrote of
    // a package that the graph resolved to its source, by package index;
    // `libraryPackage` answers with it, or with the package itself where the graph
    // reached such a package directly.
    struct LibraryPackage {
        std::shared_ptr<const mcpp::manifest::Manifest> manifest;
        std::filesystem::path                           root;
    };
    std::map<std::size_t, LibraryPackage> libraryPackages;
    // A DEPENDENCY ASKED PREBUILT (SPEC-004 `try-prebuilt`): each package it was tried for, by
    // package index (prebuilt.cpp).
    struct Prebuilt {
        std::string ref;          // the package the index names, `xim:grpc@1.83.0`
        std::string reason;       // why it is built from source; empty while it is not
        std::string form;         // what was taken: `native, libstdc++`
        std::size_t under = 0;    // the package the project asked it with; itself where it names it
        bool        taken = false;
    };
    std::map<std::size_t, Prebuilt> prebuilt;
    std::optional<LibraryPackage> libraryPackage(std::size_t i) const;
    // Those used by the interface of their images: the images' target, the files in
    // the order they are opened, the package that opens them, and whether they lie
    // beside the program or are carried in it.
    struct UsedImages {
        mcpp::toolchain::triple::Triple    target;
        std::vector<std::filesystem::path> files;
        std::string                        carrier;
        std::vector<std::string>           compilers;   // those that compile the interface; none stated: any
        bool                               beside = false;
    };
    std::map<std::size_t, UsedImages> usedImages;
    // The run-time of the images' target, from the base package of its platform.
    struct ImageRunTime {
        std::string           package, version;
        std::filesystem::path file;
    };
    std::map<std::string, ImageRunTime> imageRunTimes;
    // The packages read for it that this graph does not hold: the platform of
    // the images' target and its base package. A tree of the user's among them
    // is one the fast path watches.
    std::vector<std::filesystem::path> readPackages;
    // Why a library package without a leg of this target is not used that way.
    std::map<std::size_t, std::string> interfaceRefusals;
    // The interface macros of the root and of each selected member, by package
    // index: each declaration with the chosen value.
    std::map<std::size_t, std::vector<std::pair<std::string, mcpp::manifest::Manifest::AssignableDefine>>>
        interfaceDefines;
    // Feature mutex groups resolved for this build (mcpp#1071).
    std::vector<MutexGroupResolution> mutexGroupResolutions;
    // Per-package winning mutex-group members and additive features from
    // root overrides / `[decisions]`, separated by instance (target vs build).
    std::vector<std::vector<std::string>> mutexGroupWinnersByPackage;
    std::vector<std::vector<std::string>> buildProgramMutexGroupWinnersByPackage;
    std::vector<std::vector<std::string>> mutexGroupAdditiveByPackage;
    std::vector<std::vector<std::string>> buildProgramMutexGroupAdditiveByPackage;
    // Track which winning mutex-group members have already had their
    // `[feature-deps]` expanded in the dependency worklist, per package & instance.
    std::map<std::size_t, std::set<std::string>> mutexGroupExpandedTarget;
    std::map<std::size_t, std::set<std::string>> mutexGroupExpandedBuild;
    // Dependency packages whose ignored `[decisions]` has already been
    // reported, so the target and build final passes do not warn twice for
    // one package.
    std::set<std::size_t> warnedNonRootDecisionPackages;
    std::function<void(mcpp::manifest::Manifest&, const std::filesystem::path&,
                        std::size_t)> adoptActionOutputs;
    // A package's build-program output directory (`mcpp::out_dir()`,
    // MCPP_OUT_DIR) for this build's configuration (D7, D25): below `base`,
    // one directory per configuration -- the target, the profile, the
    // toolchain, the accelerators and the features the package is built
    // with -- and per package. `base` is the root that holds the program's
    // cache, so a plan under `BuildOverrides::work_dir` gives a program whose
    // cache is in the project the same directory a build gives it. The
    // program binary and its cache stay in the configuration-independent
    // `.build-mcpp`.
    std::function<std::filesystem::path(const std::filesystem::path&,
                                        const mcpp::manifest::Manifest&,
                                        const std::vector<std::string>&)> programOutDir;
    // The OUT_DIR of each package whose program ran in the home (design
    // 2026-11-20 §5.2), by its index: what the graph document states for it.
    std::map<std::size_t, std::filesystem::path> programOutDirs;
    // What this configuration uses outside its own directory, written into it
    // as `uses.list` so that `mcpp clean --stale` keeps these and collects the
    // rest (mcpp#874): the `.build-mcpp/out/<hash>` of each program it ran and
    // the `.build-mcpp/host/<group>` of the build programs it built.
    std::set<std::string> usedProgramOut;
    std::set<std::string> usedHostGroups;
    // The record files of the build-cache entries this configuration used (a
    // package's, a host tool's), so that a build that replays the graph without
    // planning still counts as their use (design 2026-10-31 §4.6).
    std::set<std::string> usedCacheRecords;
    // The files the builds of the `path` packages' host tools read, whichever build
    // that was (UTF-8, absolute): an edit of one plans again (mcpp#1174).
    std::set<std::string> toolReads;
    std::function<void(mcpp::build::BuildProgramEnv&, const mcpp::manifest::Manifest&,
                        std::size_t)> fillXpkgDirs;
    std::function<void(mcpp::build::BuildProgramEnv&, std::size_t,
                        const std::map<std::size_t, std::string>*)> fillDepDirs;
    std::function<mcpp::build::directives::Mark(const mcpp::manifest::Manifest&)>
        markDirectiveTail;
    std::function<std::map<std::string, mcpp::build::provisions::BareBinding>(std::size_t)>
        bareBindingsFor;
    std::function<bool(std::size_t)> compilesHere;
    // The build programs this prepare compiled or found current, by package
    // index (`ensure_build_programs`).
    std::map<std::size_t, BuildProgramBinary> buildProgramBinaries;
    // The roots (package directories) planned as build plugins (P3).
    std::set<std::string> buildPluginRoots;
    // The build programs' graphs planned for description (`PrepareIntent::Describe`).
    std::vector<BuildProgramGraph> buildProgramGraphs;
    // A use of a deprecated reading (mcpp.pm.compat.registry) by the manifest
    // of package `i`: warned where that manifest can be edited -- the root, a
    // workspace member, a path package outside the package store -- and
    // recorded for `mcpp why compat` either way.
    std::function<void(std::string_view id, std::size_t i, std::string detail)>
        reportCompatUse;
    // The same, naming what to write instead in the use's own words (the
    // registry's replacement is an example).
    std::function<void(std::string_view id, std::size_t i, std::string detail, std::string instead)>
        reportCompatUseInstead;
    // Whether the manifest of package `i` is one the person running the build
    // can edit (SPEC-008 §4: a diagnostic is given to the package that can act
    // on it).
    std::function<bool(std::size_t)> editablePackage;
    std::function<bool(const mcpp::manifest::Manifest&)> isProgramOnlyPackage;
    std::function<bool(std::vector<std::string>&, const std::vector<std::string>&)>
        appendUniqueFlags;
    std::function<bool(std::vector<std::filesystem::path>&,
                        const std::vector<std::filesystem::path>&)> appendUniquePaths;
    std::function<bool(std::vector<std::filesystem::path>&, const std::filesystem::path&)>
        appendUniquePath;
    std::function<bool(std::size_t)> isArtifactPackage;
    std::function<std::vector<std::string>(std::size_t,
        const std::map<std::string, mcpp::build::provisions::BareBinding>&)>
        publishedNamesFor;

    // ── the graph-loading half of P4 (graph_load.cpp), called from the
    // worklist engine (graph.cpp): the same escaping-closure pattern as
    // everything above, one level deeper. loadVersionDep is defined once
    // (with these helpers as its own captures) and called repeatedly from
    // the worklist loop, well after its defining call returns. ────────────
    std::deque<WorkItem> worklist;
    // THE REQUESTS OF A VERSION A RESOLUTION LEFT, by resolution (its scope)
    // and requester (`<ns>.<name>@<old>`). A merge that replaces a version, or
    // a program's record that moves off it, takes the requests that version
    // made in that resolution out with it: its queued items are not walked and
    // its constraints no longer bound a merge. Kept, they reported a conflict
    // between a version and a request of a version that had already left (os
    // 0.4.4 and openkal-linux 0.26.0 after both were merged down, measured). A
    // resolution that still holds the version keeps its requests (§21 A1).
    std::set<std::pair<std::string, std::string>> supersededRequests;
    // The sides a package's dependency table has been walked for, by dep slot
    // (SPEC-004 §4.8; mcpp#956): 1 the target's, 2 this machine's. A package is
    // built once for each side that asks for it, and each side reads the table
    // by its own row and makes its own requests.
    std::vector<unsigned char> depSidesWalked;
    // The build programs a slot's table has been walked for (§21 A1): each
    // program resolves the package's requests in its own scope.
    std::set<std::pair<std::size_t, std::string>> scopesWalked;
    // THE RESOLUTIONS RESOLVE IN WAVES (§21 A1): the target's requests, the
    // platform's layers and the capability defaults among them; then the
    // requests of the build programs of the packages the target holds; then
    // those of the programs of the packages those programs hold. A resolution
    // makes its choices before a program of a package it holds asks, so the
    // program takes them where its own requests allow, and a merge that
    // replaces a version finds that version's program still unwalked
    // (`withdraw_program`). A program scope's wave is its consumer's plus one
    // (`open_program_scope`); a scope none opened (the root's program, the
    // platform's tools) is the first after the target's. Measured before: the
    // programs resolved in the target's first round, took the newest release
    // of a layer package the platform added a round later at the group's
    // version, and two versions of it entered the build.
    std::map<std::string, int> scopeWaves;
    std::map<int, std::deque<WorkItem>> laterWaves;
    int wave = 0;
    bool programsOpen = false;
    // A program's record that a merge moved off a slot another program or the
    // target uses: the slot its edges are moved from, and the requests the
    // record held (§21 A1).
    struct ScopeMove {
        std::size_t oldPackageIndex = 0;
        std::vector<std::pair<std::string, std::string>> constraintsBy;
    };
    std::map<ResolvedKey, ScopeMove> scopeMoves;
    // The package slots a move left with no resolution holding them (by
    // package index): no instance of the target's or of a build program's.
    std::set<std::size_t> withdrawnSlots;
    // THE ROOT'S OVERRIDES (design 2026-11-10 supplement, T2): each
    // `override = true` declaration of the root's tables and of
    // `[workspace.dependencies]`, with the identity it answers for and the
    // graph its table governs. Read once, before the walk.
    struct RootOverride {
        std::string                    key;          // the declaration's key as written
        std::string                    ns, shortName;
        mcpp::manifest::DependencySpec spec;
        std::string                    declaredIn;   // "[dependencies] of app"
        bool                           buildSide = false;   // [build-dependencies]
    };
    std::vector<RootOverride> rootOverrides;
    std::set<std::string>     overrideStated;    // the lines printed, once each
    // The root's own exact pins of a package that every consumer shares (T3),
    // which `mcpp publish` refuses for a library; a dependency's are noted.
    std::vector<std::string>  sharedExactPins;
    std::map<std::string, ResolvedKey> identityBySource;
    // THE KEYS THAT NAMED ANOTHER IDENTITY than the manifest they reach
    // declares (design 2026-12-18 D14, mcpp#1088), judged once the graph is
    // complete: a second package bearing the name refuses the key, and a bare
    // key over another namespace is a deprecated reading.
    struct KeyAdoption {
        std::string key;               // as written
        ResolvedKey written;           // the identity the key spells
        ResolvedKey declared;          // the identity the manifest declares
        std::size_t consumerPackage = 0;
        std::string example;           // the declaration to write instead
        bool        bare = false;      // the key states no namespace
    };
    std::vector<KeyAdoption> keyAdoptions;
    std::map<ResolvedKey, DeclaringManifest> declaringManifest;
    std::set<std::pair<std::string, std::string>> adoptionsReported;
    // The adoptions that are corrections (rule W-b), collected while the graph
    // is walked and reported once after it, grouped by the consumer manifest
    // and the namespace its dependencies declare.
    struct AdoptionGroup {
        std::string              consumer;       // manifest path, relative to the project root
        std::string              declaredNs;
        std::set<std::string>    writtenNs;      // the namespaces the keys stated
        std::vector<std::string> keys;           // as written, in walk order
        std::string              example;        // a TOML line for the hint
    };
    std::map<std::pair<std::string, std::string>, AdoptionGroup> adoptionGroups;
    std::map<std::string, GitClone> gitCloneBySource;
    std::set<std::string> selectorMigrationWarnings;
    std::set<std::string> preinstallStack;
    std::set<std::string> preinstallDone;
    std::function<std::string(std::string_view)> cache_index_name;
    std::function<std::optional<std::string>(const std::filesystem::path&,
                                              const ResolvedKey&)> gitMemberDeclaring;
    std::function<std::string(const ResolvedKey&)> qualifiedKey;
    std::function<void(const WorkItem&, const ResolvedKey&)> stateAdoptedIdentity;
    std::function<void(const WorkItem&, const ResolvedKey&,
                        const ResolvedKey&)> reportAdoption;
    std::function<void()> emitAdoptionWarnings;
    std::function<mcpp::pm::IndexRoute(mcpp::config::GlobalConfig*)> index_route;
    std::function<std::expected<void, std::string>(mcpp::manifest::DependencySpec&,
                                                    const std::string&)> resolveSemver;
    std::function<std::optional<std::string>(const mcpp::pm::DependencyCoordinate&)>
        readStrictLuaForCandidate;
    std::function<bool(const mcpp::pm::DependencyCoordinate&, std::string_view, bool)>
        xpkgLuaMatchesCandidate;
    std::function<std::vector<mcpp::pm::DependencyCoordinate>(
        const mcpp::manifest::DependencySpec&, const std::string&)> dependencyCoordinates;
    std::function<std::expected<void, std::string>(mcpp::manifest::DependencySpec&,
                                                    const std::string&)> selectDependencyCandidate;
    std::function<std::expected<std::pair<std::filesystem::path, mcpp::manifest::Manifest>,
                                 std::string>(const std::string&, const std::string&,
                                              const std::string&, const std::string&)>
        loadVersionDep;
    // The same for an edge that carries patches: the verified source is
    // copied to the variant's own tree and patched before the package's
    // description is read from it (design 2026-11-02 §14.1).
    std::function<std::expected<std::pair<std::filesystem::path, mcpp::manifest::Manifest>,
                                 std::string>(const std::string&, const std::string&,
                                              const std::string&, const std::string&,
                                              const std::vector<std::string>&, const std::string&,
                                              const std::string&)>
        loadVersionDepVariant;
    // FETCHING BY WAVES (SPEC-019 `batch-fetch`, design 2026-11-27 §3.11.2,
    // point 9): the version dependencies the worklist holds now, not yet
    // installed, asked of the provider in one call before they are walked one
    // by one. Each is then found installed; one the call did not install takes
    // the path of one dependency, which says why. `prefetchConsidered` holds
    // the `ns:name@version` already asked about.
    std::function<void()> prefetchPending;
    std::set<std::string> prefetchConsidered;

    std::map<ResolvedKey, ResolvedRecord> resolved;
    // The features asked of each resolved dependency so far (by dep_manifests
    // slot) and whether its default set is seeded: the union of its edges, as
    // its feature-deps and forwards were walked (mcpp#897).
    std::map<std::size_t, std::pair<std::vector<std::string>, bool>> depFeatureRequests;
    std::map<std::size_t, std::vector<mcpp::build::ContractAnswer>> toolEnvByConsumer;
    // The programs the graph built for this machine at the ROOT's request
    // (`tools = [...]`), by program name. A runner's program and an ok image's
    // `okld` are looked up here first.
    std::map<std::string, std::filesystem::path> rootTools;

    // ── PLATFORMS (SPEC-013; design 2026-10-28) ────────────────────────────
    // The target graph's platform: selected in P1, loaded, merged and applied
    // to the graph in P4b, its toolchain read in P5, finished in P13
    // (prepare/platform.cpp).
    mcpp::platform::Resolved platform;
    // The platform package's own `[platform]` (or its hosted view), before
    // any override.
    mcpp::manifest::platform::Statement platformData;
    // The package name `cfg(platform = ...)` is answered from, known in P1.
    std::string platformPackageShortName;
    // What the platform added to the graph: qualified package names, and
    // `layer:<key>` / `tool:<name>` markers. A package listed here is locked
    // with `origin = "platform"` and reported as the platform's.
    std::set<std::string> platformInjected;
    // The layer providers the platform added, by the key the root declares
    // them under: a workspace's members are given the same declarations.
    std::map<std::string, mcpp::manifest::DependencySpec> platformLayerSpecs;
    // The base a row takes from the graph (SPEC-002 §2.5) was asked for: once,
    // in the platform's first round, when the graph's own packages are known.
    bool graphBaseDecided = false;
    // The layer another supplier took from it, as `mcpp why sysroot` says it;
    // empty where the base is used. Known before the toolchain in some builds.
    std::string graphBaseNotTaken;
    // The platform's toolchain is the pin of this build (P5), for the line
    // that announces the compiler.
    bool platformToolchainPin = false;
    // `platformData` was read in P1 (a directory, or a second pass), so the
    // target base reads the platform's `sysroot` (base.cpp, tier four).
    bool platformEarly = false;
    // A `planned` row requested with a platform chosen for it and no toolchain
    // named: the platform serves it when its statement lists the row with a
    // toolchain, which is known once the platform is read (P1 for a directory
    // or a second pass, P4 for a package fetched by this pass).
    std::string plannedRow;
    // What build programs stated with the platform's directives (Tier::Program):
    // a dependency's, the root's, and the platform's plugin.
    mcpp::manifest::platform::Statement programPlatform;
    // THE HOST GRAPH'S PLATFORM (SPEC-013 §6): selected in P1 of the
    // outermost prepare only -- a nested one (tools, build programs) builds
    // with the host conventions, which is the bootstrap boundary: a
    // platform's own tools and runner are never built by the platform.
    mcpp::platform::Selection hostPlatformSel;
    // Loaded when the build programs are built: the package, its version and
    // the target of this machine's architecture it serves.
    mcpp::platform::Resolved hostPlatform;
    std::string hostPlatformTarget;
    // The runner the host graph's platform runs a build program with, its
    // program located by the build programs' sub-build.
    std::vector<std::string> hostPlatformRunner;
    std::function<void(mcpp::modgraph::PackageRoot&, const mcpp::manifest::Manifest&,
                        const mcpp::build::directives::Mark&)>
        foldDirectiveTailIntoPrivateBuild;

    // ── P6-P8: feature activation, capability/ABI accumulation, target side,
    // host tool provisioning ─────────────────────────────────────────────────
    std::set<std::string> activeRootFeatures;
    std::map<std::string, std::vector<std::size_t>> capProviders;
    std::vector<std::pair<std::string, std::size_t>> capRequires;
    std::vector<std::pair<std::string, std::string>> abiRequires;
    std::vector<std::pair<std::string, std::string>> abiRequiresExceptions;
    std::map<std::string, std::vector<std::size_t>> capExclusive;
    std::map<std::string, std::vector<std::string>> deviceSourcesByPackage;
    // Keyed like `deviceSourcesByPackage`, by `pkg.root.string()` (root
    // package included: `packages[0].root == *root`). Holds a package whose
    // build program failed IN THIS PASS, under `PrepareIntent::Describe` (`emit
    // build-database`) — the one case a failed program does not already end
    // the whole call (SPEC-005 R5.2, #699 item 2, E3). A check whose premise
    // is that program's directives must not run for such a package: with no
    // directives applied, every premise reads as unmet, which is a symptom of
    // the recorded `MCPP_BUILD_DATABASE_PROGRAM_FAILED`, not a second defect
    // (design 2026-09-27 §4.2, mcpp#724 side finding A).
    std::set<std::string> programFailedPackages;
    std::function<std::optional<std::string>()> checkVersionFloors;
    mcpp::targetside::TargetSide resolvedTargetSide;
    // The C++ islands of this build (design 2026-10-26 §6.3): packages whose
    // private `mcpp:c++-abi` requirement the resolved C++ layer does not meet.
    std::vector<mcpp::targetside::Island> cxxIslands;
    std::optional<std::size_t> cxxLayerProviderIndex;
    // The package that supplies the C library, and every package that supplies
    // a layer of this target (SPEC-002 §2.5): which of them has its library
    // built is asked of the first, and an image that holds its own run-time
    // takes the objects of all of them.
    std::optional<std::size_t> cLayerProviderIndex;
    std::vector<std::size_t>   layerProviderIndices;
    bool targetSideResolved = false;
    // The kernel interface is supplied by a package only the tests reach
    // (`PackageRoot::devOnly`): it serves the dev-only packages and the test
    // units, and the configuration of the shipped graph keeps none.
    bool kernelAbiForTestsOnly = false;
    mcpp::modgraph::UsageRequirements targetSideUsage;
    // The same, with the engine's predefines and the realised C environment:
    // what the build's contract states (BuildPlan::contractTargetSide).
    mcpp::modgraph::UsageRequirements contractTargetSide;

    // ── P9/P11: the module scan, its validation, and the fingerprint they
    // feed; read again by P13 (the plan, resolution.json) ───────────────────
    mcpp::toolchain::Fingerprint fp;
    std::filesystem::path stdBmiPath;
    std::filesystem::path stdObjectPath;
    std::filesystem::path stdCompatBmiPath;
    // A unit of the plan imports `std.compat` (2026.10.5.2): its BMI is built
    // only then.
    bool needsStdCompat = false;
    // The packages whose units `scope_lto` compiles without LTO, and the word
    // that does it (2026.10.5.2). A package's dependency-cache key folds the
    // word in, because the same package is compiled with LTO in another plan.
    std::set<std::string> ltoWithheld;
    std::string           ltoOffWord;
    std::filesystem::path stdCompatObjectPath;
    std::optional<mcpp::toolchain::StdModuleDescription> describedStdModule;
    std::string stdFlagAndDialect;
    // The same words, one argument each and unquoted: what a program mcpp starts
    // with an argument vector is given (the planning scan of a unit, mcpp#1026).
    std::vector<std::string> stdWords;
    // The entry of package `i`; with `requesters`, only the requests made by
    // the packages it marks (a build program's closure).
    std::function<nlohmann::json(std::size_t, bool, const std::vector<bool>*)> graph_package_entry;
    mcpp::modgraph::ScanResult scan;
    mcpp::modgraph::ValidateReport report;
};

// Phase declarations. Defined across manifest.cpp, toolchain.cpp,
// toolchain_resolver.cpp, xlings.cpp, graph_load.cpp, graph.cpp, features.cpp, target_side.cpp,
// scan.cpp and plan.cpp; called in order from driver.cpp's
// prepare_build(). Ordinary (non-static) module-linkage declarations --
// static would give each definition internal linkage, invisible outside
// its own file.
std::expected<void, std::string> phase0_manifest_and_workspace(PrepareState& state);

// plan.cpp: the member path of a package root within the workspace this build
// runs in, or empty (W3).
std::string workspace_member_of(const PrepareState& state, const std::filesystem::path& root);
// windows_resources.cpp: the Windows resources of the plan's images (P13).
std::expected<void, std::string> step13_windows_resources(PrepareState& state, BuildContext& ctx);
// link_scope.cpp: what an image links with beyond its objects (P13, 2026.10.5.2).
void note_root_link_words_withheld(const PrepareState& state, const BuildContext& ctx);
std::expected<void, std::string> scope_lto(PrepareState& state, BuildContext& ctx);
// graph.cpp: a dependency's link flags as its consumer's link reads them --
// word by word, each search path made absolute against the package.
std::vector<std::string> normalized_dependency_ldflags(
    const std::filesystem::path& depRoot, const std::vector<std::string>& ldflags);
std::expected<void, std::string> phase1_toolchain_spec_and_axes(PrepareState& state);
std::expected<void, std::string> phase2_define_toolchain_resolver(PrepareState& state);
std::expected<void, std::string> phase3_xlings_before_graph(PrepareState& state);
std::expected<void, std::string> phase4a_graph_load(PrepareState& state);
// graph_edges.cpp: the package index of a work item's consumer
// (`WorkItem::consumerDepIndex`).
std::size_t packageIndexForConsumer(std::size_t consumerDepIndex);
// graph_edges.cpp: the edge one request adds to the graph, or the one it
// merges with.
void recordDependencyEdge(PrepareState& state, std::size_t consumerDepIndex,
                          std::size_t dependencyPackageIndex,
                          const mcpp::manifest::DependencySpec& spec, bool buildTable,
                          const std::string& writtenKey, bool targetRowOnly = false,
                          const std::string& scope = {},
                          std::optional<MutexGroupInstance> mutexGroupInstance = std::nullopt);
// graph_edges.cpp: the package being built stands for itself in its tests'
// graph -- an edge reached through its `[dev-dependencies]` naming it is its
// own, recorded here; true when the request is so answered.
bool names_the_root(PrepareState& state, const WorkItem& item, const ResolvedKey& key);
// graph_edges.cpp: defines `PrepareState::computeUsageRequirements`.
void define_usage_requirements(PrepareState& state);
std::expected<void, std::string> phase4b_graph_worklist(PrepareState& state);
// graph_checks.cpp: a dependency key that names another identity than the
// manifest it reaches, where the graph holds a second package of that name
// (refused), or over another namespace (a deprecated reading).
std::expected<void, std::string> step4b_key_identities(PrepareState& state);
// graph_checks.cpp: the one place a cycle of packages is found and refused.
std::expected<void, std::string> step4b_cycle_check(PrepareState& state);
// graph.cpp: takes the link flags package `p` added to the root's pooled list
// back out of it (a package that serves the build alone; an embedded one).
// Flags that package `p` states after it joined the root's link line (a
// condition on a layer is answered then) join it too, and are withdrawn with
// the rest.
void add_link_flags(PrepareState& state, std::size_t p, const std::vector<std::string>& ldflags);
void withdraw_link_flags(PrepareState& state, std::size_t p);
// The lookups the later phases ask of the graph (graph_closures.cpp).
void step4b_define_lookup_closures(PrepareState& state);
// The roots' overrides (overrides.cpp, T2): the root's tables and
// `[workspace.dependencies]` before the walk, a selected member's tables when the
// walk reaches it (a member is the root of its build); two that answer one
// package differently are refused. Applied to a dependency's request for an
// identity one of them answers for, which then takes the root's source; a
// library's `override` is reported and ignored.
std::expected<void, std::string> step4b_read_root_overrides(PrepareState& state);
std::expected<void, std::string> step4b_read_member_overrides(PrepareState& state,
                                                              const mcpp::manifest::Manifest& member);
bool step4b_apply_root_override(PrepareState& state, WorkItem& item);
// A root's override of a member of the platform's version group, the root's own
// request or a request it answered: it is not pinned to the group, which is said
// once (SPEC-013 §7.5: the platform gives the defaults, the project may override
// them), and the check after the walk takes the version it chose.
bool step4b_root_overrides_group(PrepareState& state, const WorkItem& item, std::string_view shortName,
                                 std::string_view groupVersion);
bool step4b_overridden_by_root(const PrepareState& state, std::string_view ns, std::string_view shortName);
// A request that pins one release of a package every consumer shares (it
// provides a target-side layer or a kernel ABI): noted for a dependency,
// recorded for the root (overrides.cpp, T3).
void step4b_note_exact_pin(PrepareState& state, const WorkItem& item, const mcpp::manifest::Manifest& dep);
// The root the graph records for a package: its build inputs, normalised at its
// load site, with its include directories expanded (package_root.cpp).
std::expected<mcpp::modgraph::PackageRoot, std::string> makePackageRoot(
        PrepareState& state, const std::filesystem::path& packageRoot,
        const mcpp::manifest::Manifest& manifest);
// The include directories of `pkg`'s active features joined to its own, in the order
// given (package_root.cpp; design 2026-12-21 D7).
void joinFeatureIncludeDirs(PrepareState& state, mcpp::modgraph::PackageRoot& pkg,
                            const std::vector<std::string>& activeInOrder);
// THE IDENTITY OF A PACKAGE'S SOURCES (mcpp#974): what names the bytes a
// package's build reads where its version does not. An index package's version
// does: empty (that its payload was packaged again under it is stated beside a
// key, `payload_of`). A `git` package's resolved commit: `+git.<commit>`. A
// `path` package's tree by the digest of its content: `+path.<digest>`. One
// answer for the dependency cache, the tool store and the build programs'
// identity (host_graph.cpp).
std::string source_identity_suffix(PrepareState& state, std::size_t pkgIdx);
// The payload package `pkgIdx` was installed from, where it was packaged again (mcpp#1140).
mcpp::libs::entry_payloads::Payloads payload_of(const PrepareState& state, std::size_t pkgIdx);
std::string revision_suffix(int revision);
// The payloads of the stores this build reads, each with the packaging revision that gave it its files, into
// `state.storePayloads`; and what the toolchain is made of (payloads.cpp).
void name_store_payloads(PrepareState& state);
// The first payload a build directory's record names with another revision than this build has, as a sentence says it.
std::optional<std::string> payload_replaced(const PrepareState& state, std::string_view record);
// That record, `was` with what this build read.
std::string payloads_text(const PrepareState& state, std::string_view was);
// The digest of a tree that can change in place, once per tree in a
// preparation; the stat rows that spare reading unchanged files are kept under
// the home, shared by every project that reaches the tree.
const TreeDigest& tree_digest(PrepareState& state, const std::filesystem::path& root,
                              const mcpp::manifest::Manifest& manifest);
// Where those stat rows are kept for `root`.
std::filesystem::path tree_digest_rows(const std::filesystem::path& root);
// Where the build program of package `i` keeps its files: its cache, its
// graph document, and the program mcpp synthesises for it. The root's and a
// workspace member's are below their own target/; a dependency's is below the
// build's, by name and version (host_graph.cpp).
std::filesystem::path build_program_dir(const PrepareState& state, std::size_t i);
std::expected<void, std::string> phase5_toolchain_after_graph(PrepareState& state);
std::expected<void, std::string> phase6_features_and_host_tools(PrepareState& state);
std::expected<void, std::string> phase9_target_side(PrepareState& state);
std::expected<void, std::string> phase11_scan(PrepareState& state);
// E9 (#734): every package's `mcpp = ">=V"` against this binary. Checked for the
// root right after its manifest is final and for the whole graph after loading,
// so a too-new root fails before any later phase can fail on a key it uses.
std::expected<void, std::string> check_engine_floors(const PrepareState& state,
                                                     bool rootOnly);
std::expected<BuildContext, std::string> phase13_finish(PrepareState& state);
// P13's records half (records.cpp), called by phase13_finish.
std::expected<void, std::string> step13_lockfile(PrepareState& state, BuildContext& ctx);
void step13_resolution_json(PrepareState& state, BuildContext& ctx);
// P13's global dependency cache (dependency_cache.cpp), called by phase13_finish:
// whether package `i`'s sources are named (an index version, a git commit, a
// path tree's content digest), and each package's key, hit or fill task.
bool sources_named(const PrepareState& state, std::size_t i);
std::expected<void, std::string> step13_dependency_cache(PrepareState& state, BuildContext& ctx);

// ── Helpers the phases share, defined in the files named below ─────────────

// config.cpp: manifest conditional merges, build flags and defines, workspace inheritance, feature requests, std-module detection
void warn_unknown_xpkg_keys(const mcpp::manifest::Manifest& dm,
                                   std::string_view depLabel);
std::expected<void, std::string>
materialize_generated_files(const std::filesystem::path& root,
                            const mcpp::manifest::Manifest& manifest,
                            std::vector<std::filesystem::path>* stale = nullptr);
bool same_dependency_identity(const mcpp::manifest::DependencySpec& a,
                              const mcpp::manifest::DependencySpec& b);
void replace_dependencies(
    std::map<std::string, mcpp::manifest::DependencySpec>& into,
    const std::map<std::string, mcpp::manifest::DependencySpec>& from);
std::vector<std::pair<std::string, std::string>>& pending_flag_words_notes();
void report_flag_words_changes(const mcpp::manifest::Manifest& m);
bool merge_layer_conditional_config(mcpp::manifest::Manifest& m,
                                    const cfgpred::Ctx& ctx);
// defines.cpp: a matching condition rewrites an assignable macro's bounds,
// and the program's closure resolves each declared macro once.
void apply_define_bound_patches(mcpp::manifest::Manifest& m,
                                const mcpp::manifest::ConditionalConfig& cc);
std::expected<void, std::string> resolve_assignable_defines(PrepareState& state);
// mutex_groups.cpp: `[feature-mutex-groups.*]` resolution, deferred
// `[feature-deps]` expansion, and structured diagnostics (mcpp#1071).
void apply_mutex_group_patches(mcpp::manifest::Manifest& m,
                               const mcpp::manifest::ConditionalConfig& cc);
bool is_mutex_group_member(const mcpp::manifest::Manifest& pm, std::string_view feat);
std::expected<std::vector<std::string>, std::string>
resolve_manifest_mutex_groups(const mcpp::manifest::Manifest& pm,
                              const std::vector<std::string>& requested,
                              bool recordFailureReport = true);
std::expected<std::vector<std::string>, std::string>
resolve_root_mutex_groups(PrepareState& state, const std::vector<std::string>& rootReq);
std::expected<bool, std::string>
resolve_mutex_groups_round(PrepareState& state, bool buildProgramInstance, bool allowDefaults,
                           bool finalPass);
void warn_non_root_decisions(PrepareState& state);
void record_mutex_group_report(std::vector<MutexGroupResolution> report);
std::vector<std::string> apply_mutex_selection(const PrepareState& state,
                                               const mcpp::manifest::Manifest& pm,
                                               std::size_t pkgIndex,
                                               bool buildProgramInstance,
                                               std::vector<std::string> requested);
// Recomputes a target package's dependency view after its deferred mutex
// `[feature-deps]` were expanded (mcpp#1071), so later manifest readers see
// the winning members' dependencies; the build-program instance is isolated
// and does not write the shared manifest.
std::expected<void, std::string> sync_mutex_group_target_manifest(
    PrepareState& state, std::size_t pkgIndex);
// graph.cpp: merge the `[feature-deps]` of `features` into `dependencies`,
// refusing a restatement that names another source (#647 E4.2).
std::expected<void, std::string> merge_feature_deps_into(
    const mcpp::manifest::Manifest& pm,
    std::map<std::string, mcpp::manifest::DependencySpec>& dependencies,
    const std::vector<std::string>& features,
    bool skipMutexMembers);
// graph.cpp: what a forward names that no dependency table declares.
std::expected<void, std::string> validateForwards(
    PrepareState& state, const mcpp::manifest::Manifest& parent,
    const std::vector<std::string>& parentActive, std::string_view parentName);
// The `requires` of the layer-predicated tables `ctx` matches
// (`[target.'cfg(compiler = "llvm")'] requires = [...]`): answerable only once
// the layers are resolved, and checked then.
std::vector<std::string> layer_conditional_requires(const mcpp::manifest::Manifest& m,
                                                    const cfgpred::Ctx& ctx);
std::vector<std::string> feature_closure(const mcpp::manifest::Manifest& pm,
                                         const std::vector<std::string>& requested,
                                         bool seedDefault = true);

// WHAT ONE INSTANCE OF A PACKAGE ASKS OF ITS DEPENDENCIES (mcpp#1134). A package
// has a set of features of its own in the target's graph and in a build
// program's (mcpp#797), and the resolution merges the `[feature-deps]` and the
// forwards of the features either turns on into its one table. An instance asks
// what its own features ask: a rule library that wants `lib` with a feature
// turned on that feature's requests in the program that is built as well.
class InstanceRequests {
public:
    // Whether an edge's consumer has the instance: the target's, or a build program's.
    using Serves = std::function<bool(const DependencyEdge&, bool buildProgram)>;
    InstanceRequests(const PrepareState& state, Serves serves);
    // The edge is one the instance has; it asks for `feature` there.
    bool has(const DependencyEdge& edge, bool buildProgram);
    bool asks(const DependencyEdge& edge, const std::string& feature, bool buildProgram);
private:
    bool any_on(const DependencyEdge& edge, const std::vector<std::string>& features, bool buildProgram);
    const std::set<std::string>& on(std::size_t package, bool buildProgram);
    const PrepareState& state_;
    Serves serves_;
    std::vector<std::vector<std::size_t>> incoming_;   // by dependency
    std::map<std::pair<std::size_t, bool>, std::set<std::string>> on_;
};
bool is_std_module(std::string_view name);
bool graph_or_targets_import_std(const mcpp::modgraph::Graph& graph,
                                 const mcpp::manifest::Manifest& manifest,
                                 const std::filesystem::path& projectRoot,
                                 const std::vector<mcpp::modgraph::PackageRoot>& packages);
bool graph_or_targets_import_std_compat(const mcpp::modgraph::Graph& graph,
                                        const mcpp::manifest::Manifest& manifest,
                                        const std::filesystem::path& projectRoot,
                                        const std::vector<mcpp::modgraph::PackageRoot>& packages);
bool graph_or_targets_import(const mcpp::modgraph::Graph& graph,
                             const mcpp::manifest::Manifest& manifest,
                             const std::filesystem::path& projectRoot,
                             const std::vector<mcpp::modgraph::PackageRoot>& packages,
                             const std::function<bool(std::string_view)>& wanted);

// platform.cpp: the target this build is for, the one it was asked for, else this machine's
mcpp::toolchain::triple::Triple target_of(const PrepareState& state);
// The target of a build that requests none and whose toolchain builds for one that is not this machine's row:
// `musl-gcc', a cross GCC by its name, and GCC on Windows, which is MinGW's. Nothing otherwise. What the
// plan asks of its target asked the machine's instead: `cfg(env = "gnu")' selected nothing under `[toolchain]
// windows = "gcc@16"', and a library package lost the words that link it.
std::optional<mcpp::toolchain::triple::Triple> toolchain_target(const PrepareState& state);
// The same said to a build program and to an install hook.
void tell_target(mcpp::build::BuildProgramEnv& env, const PrepareState& state);

// base.cpp: the target base -- which statement applies, and its resolution
std::string target_env_name(const mcpp::toolchain::triple::Triple& t, std::string_view key);
std::expected<mcpp::toolchain::base::Statement, std::string>
base_statement(PrepareState& state, const mcpp::toolchain::triple::Triple& t);
// The statement's canonical text when one applies, nullptr otherwise: what
// the readers that predate the statement (`effective_sysroot`) take.
const std::string* base_statement_text(PrepareState& state,
                                       const mcpp::toolchain::triple::Triple& t);
// The base package that the project, then this machine, states for a target that is not the build's own; nothing
// where neither states one.
std::optional<mcpp::toolchain::base::Statement>
base_package_stated_for(PrepareState& state, const mcpp::toolchain::triple::Triple& t);
std::expected<void, std::string> step2_resolve_base(PrepareState& state);
// The kernel headers a build compiles against, on a system that publishes them
// apart from its C library (design 2026-11-22 §3.3): decided after the target
// side, into `tc->base.kernel` and the kernel-abi layer's report.
std::expected<void, std::string> step9_kernel_headers(PrepareState& state);
// The shared form of the base package `base` for `images`, its package and version.
std::expected<void, std::string> take_run_time(PrepareState& state, const mcpp::toolchain::triple::Triple& images,
                                               const mcpp::toolchain::base::Statement& base,
                                               PrepareState::ImageRunTime& runtime);
// The directory a package statement names (`xim:<name>@<version>`): where its
// payload stands, installed first when `install` and it does not stand.
std::expected<std::filesystem::path, std::string>
package_dir(PrepareState& state, const std::string& ref, bool install);
// The provider entry the selection took: the one of that name that serves the
// identity, the entry available on this host before one that is not. Null when
// no provider serves it.
const mcpp::toolchain::target::Provider* chosen_provider(const PrepareState& state);
// The execution host's wrapper (`run_under`), decided once (§3.7).
std::expected<void, std::string> step2_resolve_run_under(PrepareState& state);

// toolchain_env.cpp: target rows, sysroots, the MSVC binding, build-program environments
std::expected<void, std::string>
bind_msvc_sysroot(mcpp::toolchain::Toolchain& tc,
                  const std::string* declared,
                  const std::function<std::expected<mcpp::config::GlobalConfig*,
                                                    std::string>()>& cfgOf);
std::expected<void, std::string>
check_cl_row_sysroot(const mcpp::toolchain::Toolchain& tc, const std::string* declared);
void fill_package_build_env(mcpp::build::BuildProgramEnv& e,
                            const mcpp::manifest::Manifest& m);
void fill_target_build_env(mcpp::build::BuildProgramEnv& e,
                           const mcpp::manifest::Manifest& m,
                           const mcpp::toolchain::Toolchain* tc,
                           const mcpp::config::GlobalConfig* cfg);
// The `c++-abi` a package of the graph supplies, over the payload's: its
// interface as `cxxStdlib` and its root as `cxxAbiRoot`. Read from the
// declarations, so it is known to the build programs that run before the
// target side is resolved; rule one (one supplier per layer) is enforced
// where the target side is.
void apply_graph_cxx_abi(mcpp::build::BuildProgramEnv& e,
                         const std::vector<mcpp::modgraph::PackageRoot>& packages);
// The program `{tool:<role>}` names in a seal step (SPEC-013 §9.3): the
// target's toolchain's, the one `mcpp::tool()` answers for the role; empty
// where that toolchain has none.
std::filesystem::path seal_tool(const mcpp::manifest::Manifest& m,
                                const mcpp::toolchain::Toolchain& tc, std::string_view role);
std::string min_platform_version(const mcpp::manifest::Manifest& m,
                                 const mcpp::toolchain::triple::Triple& t,
                                 const std::filesystem::path& compilerPath);

// fetch.cpp: xlings addresses and their provisioning
std::vector<std::string>
applicable_xlings_addresses(const mcpp::manifest::Manifest& man,
                            const std::vector<std::string>& activeFeatures,
                            ToolPurpose purpose, bool isRoot);
std::expected<void, std::string>
provision_xlings_addresses(const mcpp::config::GlobalConfig& cfg,
                           const std::vector<std::string>& declaredDeps,
                           const std::filesystem::path& legacyStampRoot,
                           std::string_view label);
std::string with_index_cause(std::string msg);

// ── A configuration's build directory over time, defined in build_dir.cpp ──
// A new fingerprint of a lineage takes over its predecessor's directory, or
// removes it when the toolchain changed (design 2026-10-31 §8.2).
void adopt_predecessor_dir(const PrepareState& state, const std::filesystem::path& outputDir);
// The configuration's directory, under its lock (2026-11-12 §17, W1): emptied
// when the compiler build it records is not this one's, its compiler records
// dropped when another engine wrote them; returns the engine its graph names,
// made this one.
std::filesystem::path renew_build_dir(const PrepareState& state, const std::filesystem::path& outputDir);
// `uses.list`, `lineage` and `toolchain` in the directory.
// Where this plan's products are placed (mcpp.build.products): the engine's own
// path and those the build programs of the packages being built stated. Nothing
// for a plan that is not a build of the project.
void place_plan_products(const PrepareState& state, BuildPlan& plan);
void record_build_dir(const PrepareState& state, const BuildPlan& plan, const std::filesystem::path& outputDir,
                      const std::filesystem::path& stateDir = {});
// Whether a build that shares the directory has to hold it alone first: the
// directory is new or taken over, of another toolchain or fingerprint, or its
// engine link is another engine's (design 2026-11-27 §3.7.1).
bool build_dir_needs_whole(const PrepareState& state, const std::filesystem::path& outputDir);

// ── The build programs' graph (mcpp#797), defined in host_graph.cpp ───────
// Compile, in one build of the build programs' graph, every program of
// `packages` whose identity moved; a current one is recorded and not planned.
std::expected<void, std::string>
ensure_build_programs(PrepareState& state, const std::vector<std::size_t>& packages);
// The program of package `i`, compiled first when it is not current. An empty
// path: the package has no program.
std::expected<BuildProgramBinary, std::string>
build_program_binary(PrepareState& state, std::size_t i);
// P3: plan a build plugin built as a root in the build-program configuration.
std::expected<void, std::string>
configure_build_plugin_root(PrepareState& state, mcpp::manifest::Manifest& m,
                            const std::filesystem::path& root,
                            const std::vector<std::string>& features);
// P1, P4: refuse a build-plugin unit in a target instance (after the scan).
std::expected<void, std::string> refuse_plugin_units_in_target(PrepareState& state);

// ── Sources (mcpp#755), defined in sources.cpp ─────────────────────────────
// Record (or replace) the decision for `d.subject`; a non-default source is
// announced once with its `Using` line.
void record_source(PrepareState& state, SourceDecision d);
// Whether an override value names a file path rather than a program on PATH.
bool names_a_file_path(std::string_view v);
// The override for a package key, resolved and cached; nullptr when none.
std::expected<const PrepareState::PayloadOverride*, std::string>
payload_override(PrepareState& state, std::string_view key);

// THE DIRECTORIES OF THE TOOLS THE GRAPH STATES (design 2026-11-27 §4.2): the
// programs its packages' `tools` built for this machine, then each overridden
// payload's, then each provisioned `[xlings.workspace]` payload's `bin/` and
// root, root package first. The first segment of a child's PATH
// (launch_env::child_path) and the runner lookup's directories; one list.
std::vector<std::filesystem::path> stated_tool_dirs(PrepareState& state,
                                                    const std::vector<std::string>& xlingsSpecs);
// The tree a `path` tool package is read from, a user of its store entry
// (mcpp#1025); empty for any other package.
std::filesystem::path tool_source_tree(const PrepareState& state, std::size_t depIdx);
// The packages a host tool is built from: how its key names them, and the ones
// whose trees can change in place, the tool's own among them.
struct ToolClosure {
    std::vector<std::string> keys;
    std::vector<std::pair<std::filesystem::path, mcpp::manifest::Manifest>> trees;
    std::string shape;   // of the trees
};
ToolClosure tool_closure(PrepareState& state, const std::filesystem::path& root,
                         const mcpp::manifest::Manifest& manifest);
std::optional<mcpp::build::tool_store::Inputs>
tool_inputs(PrepareState& state, const mcpp::build::BuildPlan& plan, const ToolClosure& closure,
            const std::filesystem::path& tree, const std::filesystem::path& scratch);
// The files the tool of `entry` was built from, for the check of the graph planned over it.
void note_tool_reads(PrepareState& state, const std::filesystem::path& entry, const std::filesystem::path& tree);
// The shared objects of the graph a tool sub-build's `goal` loads, relative to
// its output directory: published beside the tool (mcpp#535).
std::vector<std::filesystem::path> tool_shared_objects(const mcpp::build::BuildPlan& plan,
                                                       const std::filesystem::path& goal);
// A build program's PATH: the stated tool directories, then the project's
// stated environment's `bin` (launch_env::child_path).
void set_build_program_path(mcpp::build::BuildProgramEnv& env, PrepareState& state);
// The winners of one unification that this build installs from the registry
// now: overridden and deferred (`on-request`, not asked for) packages are left
// out, recorded, and announced. `onRequest[i]` says whether claim `i` was
// declared `provision = "on-request"`.
std::expected<std::vector<std::string>, std::string>
payloads_to_provision(PrepareState& state,
                      const mcpp::provider::addrset::Resolution& unified,
                      std::span<const mcpp::provider::addrset::Claim> claims,
                      const std::vector<char>& onRequest);
// A dependency that states `[xlings.overrides]` is refused: where a payload
// comes from is the root's statement (mcpp#755).
std::optional<std::string> dependency_override_refusal(const PrepareState& state);
// `MCPP_XPKG_<NS>_<NAME>_{DIR,SOURCE,PROGRAM}` for what `owner` and the host
// modules compiled into consumer `consumer`'s program declared.
// The packages the provider's scope has opted into, asked once a preparation and again after an install on request.
std::span<const mcpp::provider::InstalledPackage> registered_packages(PrepareState& state);
void fill_xpkg_env(PrepareState& state, mcpp::build::BuildProgramEnv& e,
                   const mcpp::manifest::Manifest& owner, std::size_t consumer);
// After a run of `who`'s build program into `m`: when it asked for payloads,
// install them in one batch and refill `e`; true when the program must run
// again. Under `PrepareIntent::Describe` nothing is installed: a note is recorded and false
// is returned.
std::expected<bool, std::string>
answer_payload_requests(PrepareState& state, mcpp::manifest::Manifest& m,
                        mcpp::build::BuildProgramEnv& e, std::size_t consumer,
                        std::string_view who);
// Run a build program through `run`, answering its payload requests: when a
// run asked for payloads, install them and run it again (at most three runs).
std::expected<void, std::string>
run_answering_requests(PrepareState& state, mcpp::manifest::Manifest& m,
                       mcpp::build::BuildProgramEnv& e, std::size_t consumer,
                       std::string_view who,
                       const std::function<std::expected<void, std::string>()>& run);
// The `mcpp:decision=` lines every program of this build stated, as decisions.
void record_tool_decisions(PrepareState& state);
// The toolchain's own decision, the plugins' tool decisions, `--managed-only`,
// and `ctx.sources`: the last step of the record, before `resolution.json`.
std::expected<void, std::string> step13_sources(PrepareState& state, BuildContext& ctx);
// A toolchain named by path, and the toolchain phase (local_toolchain.cpp).
std::expected<void, std::string> step1_local_toolchain(PrepareState& state);
std::expected<void, std::string>
step2_use_local_toolchain(PrepareState& state, const mcpp::toolchain::ToolchainSpec& spec);
std::expected<void, std::string> step2_apply_local_toolchain(PrepareState& state);
std::expected<void, std::string> step6_toolchain_phase(PrepareState& state);
// capabilities.cpp: the capabilities, the machine's floors and the ABI the packages require.
std::expected<void, std::string> step6_capability_binding(PrepareState& state);
// Which instances each package has, by index (features.cpp): a target instance
// where ordinary edges reach it from the root, a build-program instance where
// a `[build-dependencies]` edge reaches it.
struct PackageInstances {
    std::vector<bool> target;
    std::vector<bool> host;
};
PackageInstances package_instances(const PrepareState& state);
// What the build program of package `i` is told of the kernel-abi layer (E13;
// `observes`, 2026.12.13.1): nothing unless the package requires or observes the
// layer. `implementation` is the name the layer resolved to (`openkal`, `linux`),
// `provider` the package that supplies it (`<name>@<version>`, empty when the
// system or a loader does), `interfaces` its stated `provides-interfaces`,
// ';'-joined (empty: not stated).
struct KernelAbiFacts {
    std::string implementation;
    std::string provider;
    std::string interfaces;
};
KernelAbiFacts kernel_abi_for(const PrepareState& state, std::size_t i);
// The `interfaces` of kernel_abi_for.
std::string kernel_abi_interfaces_for(const PrepareState& state, std::size_t i);
// Whether the dependency graph supplies the target's system: a C library on
// any target, a kernel interface where the target has no system of its own.
bool graph_supplies_system(const PrepareState& state);
// The platform's fields a package's build program stated (protocol 17), at the
// build-program tier of the build's platform statement, named after `who`.
void merge_program_platform(PrepareState& state, mcpp::manifest::platform::Statement stated,
                            std::string_view who);
// P9's build programs (prepare/build_programs.cpp): the root's, then each
// member's, once the target side is resolved.
std::expected<void, std::string> step9_root_build_program(PrepareState& state);
std::expected<void, std::string> step9_member_build_programs(PrepareState& state);
// The platform through the phases (prepare/platform.cpp).
mcpp::build::cfgpred::Ctx platform_cfg_context(const PrepareState& state);
std::expected<void, std::string> step1_select_platform(PrepareState& state);
// The provider a configuration chose by name, from the explicit platform choices
// (SPEC-013 §3.1 steps 1-4): `builtin:<name>`, or the provider a chosen platform
// package implements; "none" for `--platform none`; empty when nothing chose.
// Registers a platform package's rows and providers (SPEC-016 §2, §3).
void define_platform(const mcpp::manifest::platform::Statement& s, std::string_view shortName,
                     std::string_view ref);
// Before the request is parsed: the definitions of a platform chosen for it whose
// manifest is on this machine (a directory, or the second pass's root); and a
// provisional row for a request only a chosen platform can define.
void define_early_platform(PrepareState& state);
// The provider chosen by name for `t` (`builtin:<name>`, or the platform package
// a built-in provider names); `none` for `--platform none`. A platform package no
// built-in provider names leaves it empty and is reported in `platform` (its
// short name).
// `platform`: the short name of a chosen platform the engine's providers do not
// name. `chosen`: the short name of any platform chosen for the request (the
// flag, the environment or a table; not the built-in column), whichever
// providers serve it.
std::string named_provider(const PrepareState& state, const mcpp::toolchain::triple::Triple& t,
                           std::span<const mcpp::manifest::platform::Override> config,
                           std::string* platform = nullptr, std::string* chosen = nullptr);
// The short name of the package a reference names (`path:<dir>` reads its manifest).
std::string platform_short_name(std::string_view ref);
// THE PLATFORM COLUMN FROM THE INDEX (design 2026-11-16 §6.2; SPEC-013 §3.1
// step 5): the platform package whose index entry lists `triple` among its
// `platform_rows`, as `<namespace>.<name>@*` (the series of §14), when the
// built-in table has no answer for it. Empty when no entry claims the row.
// `refreshOnMiss`: the caller refuses the row without an answer, so a miss goes
// through the index refresh policy as a dependency's does (mcpp#967).
std::string index_platform_for(const PrepareState& state, std::string_view triple, bool refreshOnMiss = false);
// What a refusal of `triple` adds about the index after a miss of its column:
// whether the index was refreshed, and why not. Empty when nothing missed.
std::string index_platform_miss_note(std::string_view triple);
// A TOOLCHAIN NAMED FOR THE BUILD: by the request's `[target.<row>]` section
// (`section`, or null), by `--toolchain` (MCPP_TOOLCHAIN), or by the consumer
// of a sub-build. A `planned` row with one is not refused.
inline bool toolchain_named(const PrepareState& state, const mcpp::manifest::TargetEntry* section) {
    return (section && !section->toolchain.empty()) || state.tcFromCommandLine || state.tcFromConsumer;
}
// WHETHER THE REQUEST IS REFUSED WITHOUT A PLATFORM (SPEC-013 §14 item 6): a row
// the engine does not know, that no `[target.<triple>]` section and no platform
// defines; or a `planned` row no toolchain is named for. Only a miss of the
// index's platform column for such a request refreshes the index (mcpp#996).
// It reads what the refusal gates read (`find_request_entry`, `toolchain_named`).
bool refused_without_platform(const PrepareState& state, std::string_view request);

void step4b_seed_platform(PrepareState& state);
std::expected<bool, std::string> step4b_apply_platform(PrepareState& state);
// Whether a layer entry names a prebuilt supplier (a payload, or a directory
// that is no package) rather than a package of the graph.
bool prebuilt_layer(const mcpp::manifest::platform::LayerEntry& e);
// The capabilities packages require and nothing provides: each takes the
// default its package states for the target (mcpp#911 G7). True when one was
// added to the walk.
std::expected<bool, std::string> step4b_capability_defaults(PrepareState& state);
// The platform selected for `t` by this machine, the project and the target
// table; `commanded` where `t` is the command's own target, whose `--platform`
// names it.
std::expected<mcpp::platform::Selection, std::string>
selection_for(const mcpp::toolchain::triple::Triple& t, const BuildOverrides& overrides, bool commanded);
// The request of the walk for the package a reference names, by the main consumer.
WorkItem work_item_of(const mcpp::manifest::platform::PackageRef& ref);
// graph_edges.cpp: how high each package stands over the packages it links, above every one of them; and
// whether `spec`, as a manifest writes it, asks for the package `m` is.
std::vector<std::size_t> link_heights(const PrepareState& state);
bool asks_for(const mcpp::pm::DependencySpec& spec, const mcpp::manifest::Manifest& m);
// package_root.cpp: `manifest` and `root` in the place of package `i`, whose link
// statements leave the root's link line. What the package states of its place in the
// graph (its features, what it provides and requires) stays; what its code asks of the
// target and the machine stays where that code is linked into this build, and not where
// it runs in images, which are of a target of their own.
enum class PackageCode { Linked, InImages };
std::expected<void, std::string> replace_package(PrepareState& state, std::size_t i,
                                                 const std::filesystem::path& root,
                                                 mcpp::manifest::Manifest manifest, PackageCode code);
// image_interface.cpp: a library package used by the interface of its images
// (SPEC-014 §6.1). The round of the walk that puts it in its place, with what it
// needs; why package `i` cannot be used this way (empty: it can); this build's
// compiler against the interfaces used (P13, where it is known in every build);
// and the images in the program, or beside it.
std::expected<bool, std::string> step4b_image_interfaces(PrepareState& state);
std::string why_no_interface(const PrepareState& state, std::size_t i);
// prebuilt.cpp: `try-prebuilt`. In the round loop: fetch and check what each covered package's
// index entry names. After the toolchain is known: take the library of this target that serves.
std::expected<void, std::string> step4b_prebuilt(PrepareState& state);
std::expected<void, std::string> phase5b_prebuilt(PrepareState& state);
// What this build has of each name a range of `[distribution]` can ask.
std::map<std::string, std::string> present_values(PrepareState& state);
std::expected<void, std::string> step13_image_compilers(const PrepareState& state);
std::expected<void, std::string> step13_carried_images(PrepareState& state, BuildContext& ctx);
// runtime_form.cpp: `source` beside what `lu` writes, in the files of its member.
void place_beside(BuildPlan& plan, const LinkUnit& lu, const std::filesystem::path& source);
std::expected<void, std::string> step4b_check_platform_versions(PrepareState& state);
// A host tool of a package the version group names is built under the group.
bool tool_of_group_member(const PrepareState& state, const std::string& depShort);
void inherit_version_group(const PrepareState& state, BuildOverrides& sub);
// graph_requests.cpp: what a request is bound by (the range as written and the
// platform's version group), the requests a resolution record answers, and
// the requests each side of the build makes of a package's dependency tables
// (SPEC-013 §7.5, SPEC-004 §4.8).
enum : unsigned char { kTargetSide = 1, kHostSide = 2 };
using DependencyTable = std::map<std::string, mcpp::manifest::DependencySpec>;
struct SideRequests {
    DependencyTable dependencies, buildDependencies;
    std::set<std::string> ofThisMachineAlone, ofTheTargetAlone;
};
std::string request_constraint(const WorkItem& item);
void note_request(const PrepareState& state, ResolvedRecord& r, const WorkItem& item);
// A record's package as a requester names it: `<ns>.<name>@<version>`, or the
// source kind for a path or git package.
std::string record_label(const ResolvedKey& key, const ResolvedRecord& r);
// Whether a request is one a version made in a resolution that has left it.
bool request_superseded(const PrepareState& state, std::string_view scope, std::string_view requester);
// The constraints a record is bound by (the requests still in its resolution),
// and each with its requester, for a refusal.
std::string effective_constraint(const PrepareState& state, const ResolvedKey& key, const ResolvedRecord& r);
std::string requests_of(const PrepareState& state, const ResolvedKey& key, const ResolvedRecord& r);
// A version a resolution leaves: the requests it made there are withdrawn.
void supersede_version(PrepareState& state, const ResolvedKey& key, const ResolvedRecord& r);
void resume_version(PrepareState& state, const ResolvedKey& key, const std::string& version);
// The build program of a version no slot holds any longer: its queued
// requests leave the walk.
void withdraw_program(PrepareState& state, const std::string& scope);
// The wave a scope resolves in, and a program scope opened by a consumer's.
int scope_wave(const PrepareState& state, std::string_view scope);
void open_program_scope(PrepareState& state, const std::string& scope, std::string_view consumerScope);
std::expected<SideRequests, std::string> side_requests(PrepareState& state,
                                                       const mcpp::manifest::Manifest& dm, bool hostSide);
WorkItem side_item(const SideRequests& side, const std::string& childName,
                   mcpp::manifest::DependencySpec childReq, const std::string& label,
                   std::size_t consumer, const std::filesystem::path& root, const WorkItem& item);
// The scope of a package's build program (ResolvedKey::scope, design 2026-11-19
// §21 A1): `build:<label>`, the label naming the package as the resolution does
// (`<namespace>.<name>@<version>`, or the source kind for a path or git one).
std::string program_scope(std::string_view label);
// The root's build program: `build:<qualified name>@<version>`.
std::string root_program_scope(const PrepareState& state);
// The program a scope names, for a message: `the build program of <label>`.
std::string scope_display(std::string_view scope);
// A record of `identity` whichever resolution holds it: the target's first.
const ResolvedRecord* any_record_of(const PrepareState& state, const ResolvedKey& identity);
// The version a program's request takes (§21 A1): the one the program holds
// when the request admits it, else the newest another resolution holds that
// the request and the program's other requests of the package admit.
std::optional<std::string> held_version_for(const PrepareState& state, const WorkItem& item,
                                            const mcpp::manifest::DependencySpec& spec,
                                            const std::string& name);
// Whether a slot serves a resolution other than `key`'s program, and whether
// another resolution holds `key`'s package at `version`.
bool slot_held_elsewhere(const PrepareState& state, std::size_t depIndex, const ResolvedKey& key);
bool version_held_elsewhere(const PrepareState& state, const ResolvedKey& key, std::string_view version);
// A program's record resolved again after a move: its edges and requests follow.
void finish_scope_move(PrepareState& state, const ResolvedKey& key, std::size_t newPackageIndex);
// A program's edges from a package of the target to one only programs hold.
void step4b_drop_program_edges_from_target(PrepareState& state);
// What `mcpp pack` of a library asks of the package's own targets.
void take_library_package_form(mcpp::manifest::Manifest& m, const BuildOverrides& overrides);
// graph_edges.cpp. The packages that a library packed for programs of the systems too takes as libraries of their own (SPEC-014 §1.4),
// so that a process has one of each: the dependencies its package names, which every graph that uses it holds, and all
// below them. One it cannot name is nowhere for a consumer to find, and is linked into the library. A shared library
// that the project itself states holds what it links, as a build of it does: it is used where nothing resolves a graph.
std::set<std::size_t> libraries_apart(const PrepareState& state);
// What a consumer of package `index` is given by the package itself, and the dependencies it names or cannot name.
PublishedUsage published_usage(const PrepareState& state, std::size_t index);
// graph_stage.cpp: what the multi-version rename (Level 1) writes.
std::expected<void, std::string> stage_with_rewrite(const std::filesystem::path& srcRoot,
                                                    const std::filesystem::path& dstRoot,
                                                    const mcpp::manifest::Manifest& depManifest,
                                                    const std::map<std::string, std::string>& rename);
std::expected<std::vector<std::string>, std::string> declared_modules_for(
    const std::filesystem::path& srcRoot, const mcpp::manifest::Manifest& depManifest);
// graph_provisioning.cpp: the closures a build program's environment is filled
// by, and the root package.
std::expected<void, std::string> step4b_define_provisioning_closures(PrepareState& state);
std::optional<std::string> step4b_group_version(const PrepareState& state, const WorkItem& item,
                                                const std::string& name,
                                                const mcpp::manifest::DependencySpec& spec);
std::expected<void, std::string> step4b_pin_to_platform_group(PrepareState& state, WorkItem& item,
                                                              const std::string& name,
                                                              mcpp::manifest::DependencySpec& spec);
void step4b_read_platform_group(PrepareState& state, const std::string& resolvedShortName);
std::expected<void, std::string> step4b_platform_within_engine(PrepareState& state);
void step4b_platform_member_edges(PrepareState& state);
void step5_platform_toolchain(PrepareState& state);
// The package at `root` is the platform's program (SPEC-013 §12), and whether
// this preparation is of a phase the platform states it runs in (§12.1).
bool is_platform_plugin(const PrepareState& state, const std::filesystem::path& root);
bool platform_plugin_runs(const PrepareState& state);
void step13_platform_statement(PrepareState& state);
// A library a link without a system's libraries names must have a source, or
// the build is refused before it links (SPEC-013 §9.2, link_names.cpp).
std::expected<void, std::string>
check_named_libraries(PrepareState& state, BuildContext& ctx, bool linksSomething);
// Whether the programs of `plan` get a starter beside their image (SPEC-013 §4.3).
bool starts_through_starters(const PrepareState& state, const BuildPlan& plan);
// The platform's statement and the compile words it states for a unit of C++,
// as they stand now (the std module's are asked for before step 13).
mcpp::manifest::platform::Statement platform_statement(const PrepareState& state,
                                                       std::vector<std::string>* conflicts = nullptr);
std::vector<std::string> platform_unit_cxxflags(const PrepareState& state);
std::expected<void, std::string> step13_finish_platform(PrepareState& state, BuildContext& ctx);
// The published programs of the platform's tools on a host that starts images itself, as (address, who states it)
// claims of the graph's tool payloads (SPEC-013 §4.3); empty on every other host.
std::vector<std::pair<std::string, std::string>> published_tool_claims(const PrepareState& state);
// The run-time a package of the graph supplies built, and the form of it each
// role of this plan takes (runtime_form.cpp, SPEC-002 §2.5).
std::expected<void, std::string> step13_built_runtime(PrepareState& state, BuildContext& ctx);
// retarget.cpp: a retargetable driver told its target, sysroot and multilib.
std::expected<void, std::string> step2_retarget_for_retargetable_driver(PrepareState& state);
// The std module source asked of a clang driver with the build's words, held to
// the build's roots (design 2026-11-27 §3.1.3).
void step2_ask_std_module_with_words(PrepareState& state);
// local_toolchain.cpp: what a clang tree named by path links with and whether
// it compiles modules; and a toolchain package [xlings.workspace] names at
// another version (design 2026-11-27 §3.1.2, D8).
std::expected<void, std::string> step2_tree_capabilities(PrepareState& state);
void step2_toolchain_in_workspace(PrepareState& state);
// The system a paired provider supplies to the declared compiler (SPEC-016 §6).
std::expected<void, std::string> step2_paired_system(PrepareState& state);
// The platform root a first pass asks the second to read in P1, once.
std::optional<std::filesystem::path> take_platform_restart();
// The release of a platform series this pass took and its version group
// refused, with the request that refused it (design 2026-11-19 §21 A5): the
// next pass takes the series below it.
std::optional<std::pair<std::string, std::string>> take_platform_series_restart();
// The identity a first pass found the C library names (SPEC-016 §5), taken once.
std::optional<std::string> take_target_restart();
std::expected<void, std::string> load_host_platform(PrepareState& state);
// A platform that is no package of the graph: its directory and its manifest. `role` is what the messages call it.
std::expected<std::pair<std::filesystem::path, mcpp::manifest::Manifest>, std::string>
load_platform_package(PrepareState& state, const mcpp::platform::Selection& sel, std::string_view role);
std::string host_platform_choice(const PrepareState& state);
// The statement and bootstrap spec of a toolchain phase that asked prepare to
// start again, taken once.
std::optional<std::pair<std::vector<std::string>, std::string>> take_toolchain_restart();
// `--managed-only`: a refusal naming every source that is not the ecosystem's.
std::optional<std::string> managed_only_refusal(const PrepareState& state);
// The `Finished`-line summary of the non-default sources, empty when none.
std::string sources_summary(const std::vector<SourceDecision>& sources);

} // namespace mcpp::build
