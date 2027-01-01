// mcpp.build.prepare — BuildContext + prepare_build: the build-orchestration
// core (workspace -> toolchain -> dependency resolution -> features ->
// modgraph -> fingerprint -> plan -> lockfile).
//
// LAYOUT. This file is the primary interface: the exported types, the exported
// inline functions, and the declarations of every other exported function,
// default arguments included (they belong on the declaration, not the
// definition). Nothing else is defined here. The implementation lives under
// src/build/prepare/:
//   state.cppm         implementation partition `:state`: PrepareState (the
//                      working state every phase reads and writes, by
//                      reference, in place of prepare_build's former ~180
//                      locals), the phase functions' declarations, and the
//                      declarations of the helpers the phases share.
//   driver.cpp         prepare_build: construct PrepareState, run the phases
//                      in order, return what the last one builds.
//   manifest.cpp       P0 -- the manifest and its workspace.
//   toolchain.cpp      P1 -- the toolchain specification and target axis, and
//                      the run-wide keys a plan's root states.
//   toolchain_resolver.cpp  P2 -- the toolchain resolver's definition.
//   xlings.cpp         P3 -- xlings payloads before the graph.
//   graph_load.cpp     P4a -- loading one git, path or version dependency.
//   graph.cpp          P4b -- the worklist, the graph, the cycle check.
//   graph_closures.cpp P4b -- the lookups the later phases ask of the graph.
//   package_root.cpp   P4b -- a package's root: the build inputs the graph records.
//   overrides.cpp      P4b -- the root's overrides, and the pins of shared packages.
//   host_graph.cpp     the build programs' graph: its workspace, its sub-build,
//                      the programs' identities and the build-plugin checks.
//   toolchain_decision.cpp  P5 -- the toolchain, decided once the graph exists.
//   features.cpp       P6-P8 -- features, host tools, and the dependencies' build
//                      programs.
//   capabilities.cpp   P6 -- the capabilities bound, the machine and ABI requirements.
//   target_side.cpp    P9, P10 -- the target side and each dependency's link form.
//   scan.cpp           P11, P12 -- the module scan, validation, fingerprint.
//   plan.cpp           P13 -- the BuildContext.
//   records.cpp        P13 -- mcpp.lock and resolution.json.
//   defines.cpp       assignable macros: bound patches and the closure's merge.
//   config.cpp, options.cpp, toolchain_env.cpp, fetch.cpp
//                      the helpers the phases share: manifest merges and
//                      feature requests; invocation options; target rows,
//                      sysroots and build-program environments; git remotes
//                      and xlings provisioning.
// Every file stays at or below 2,500 lines (.github/tools/check_file_lengths.sh).
//
// A GCC 16.1 CONSTRAINT SHAPES ALL OF THIS. Measured locally and recorded in
// mcpp-community/mcpp#721 (the archived attempt is branch wip/prepare-split):
// inserting a new INTERFACE unit into
// mcpp.build.prepare's import chain — a separately named module, or an
// interface partition (`export module mcpp.build.prepare:x;`) — makes GCC
// 16.1 segfault in add_imported_namespace while reading `import mcpp.cli;`
// in src/main.cpp, regardless of that unit's content. Implementation units,
// and an implementation partition imported only by implementation units, do
// not trigger it. Therefore: this file imports no partition and defines
// nothing beyond the declarations above; `:state` is an implementation
// partition, never an interface partition, and only driver.cpp and the
// phaseN files import it. Anyone adding a new interface partition or a new
// named module to this chain should build with GCC 16.1 first — the failure
// is immediate and unambiguous.
//
// Bodies moved verbatim from the CLI layer, then from one file into many.
// Zero behavior change either time.

export module mcpp.build.prepare;

export import mcpp.build.prepare_inputs;

import std;
import mcpp.build.version_floor;
import mcpp.home.files;
import mcpp.manifest;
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
import mcpp.build.plan;
import mcpp.platform;
import mcpp.build.flags;          // compute_flags — the per-role contracts (#418)
import mcpp.build.graph_shape;  // #407: the graph says which mode wrote it
import mcpp.build.build_program;
import mcpp.build.backend;      // BuildOptions for the tool sub-build
import mcpp.build.ninja;        // make_ninja_backend — driving that sub-build
import mcpp.build.reproducibility;
import mcpp.provider;
import mcpp.provider.select;
import mcpp.provider.runtime_selection;
import mcpp.runtime.binding;
import mcpp.toolchain.post_install;
import mcpp.wire;               // Severity, for PlanNote (#699 item 2, E3)
import mcpp.bmi_cache;

namespace mcpp::build {

// L1 cfg merge for ONE package's manifest (root or ANY dependency — path,
// git, or version/registry): append the matching conditional
// cflags/cxxflags/ldflags and sources (G1b) to its buildConfig. Sources also
// update the legacy modules.sources mirror — the scanner walks that.
//
// #229: this is the SINGLE funnel for cfg-conditional sources/flags — every
// package's manifest passes through exactly one call to this function,
// always immediately BEFORE that manifest is captured into `packages[]` via
// makePackageRoot()/propagateLinkFlags() (which snapshot buildConfig into
// privateBuild/linkUsage and into the root's propagated ldflags — merging
// any later than that point is silently lost for flags, though not for
// sources, which the modgraph scan re-reads live). Three call sites, one per
// loading branch, together cover every package exactly once: the root
// (before its own makePackageRoot), the path/git-dep branch, and
// loadVersionDep() (shared by the main per-dependency loop, the
// multi-version mangling secondary, and the SemVer-merge re-fetch — all three
// of ITS callers get the merge for free from the one call inside it).
// The dependency MAPS ride the same funnel (#359). They used to be merged by
// a hand-written loop at the root call site only, with a comment declaring a
// dependency's own conditional deps "out of scope". That was the #229 shape
// one level up: three call sites merged build inputs, ONE of them also merged
// deps, and nothing said why. A package's `[target.windows.dependencies]` is
// its own statement about itself and means the same thing whether the package
// is the root or someone's dependency.
// The resolved triple travels INSIDE `ctx` (cfgpred::Ctx::triple). It used to
// be a third parameter here too, which is how a bare-triple predicate came to
// disagree with a cfg() one about the same native build — see the note on Ctx.
// `[target.<sel>.xlings…]` — the TARGET axis of the tool plane (SPEC-004 §4).
//
// Folded into `m.xlings` exactly as the conditional build inputs fold into
// `m.buildConfig`, so every downstream reader — the two provisioning passes,
// `fillXpkgDirs`, the materialised `.xlings.json` — stays on one flat list and
// none of them has to learn that a second axis exists.
//
// THE HOST AXIS IS NOT TOUCHED. Top-level `[xlings]` has already resolved its
// platform-keyed values against the host by the time this runs; folding here
// puts the target's entries beside them.
//
// DEDUP IS BY PACKAGE, NOT BY ADDRESS. `xim:glibc` and `xim:glibc@2.40` are two
// addresses for ONE install, and keeping both asks xlings for the same package
// twice at two versions — which is not a build that fails, it is a build whose
// environment depends on iteration order. Where both axes name a package, the
// conditional entry wins, because it is the more specific statement; that is
// the rule the flag half of this merge follows by appending after the base
// entries. A disagreement is reported, because it is the one case where the
// author wrote two things and only one of them can happen.
export void merge_conditional_xlings(mcpp::manifest::Manifest& m,
                                     const mcpp::manifest::ConditionalConfig& cc);

// A `[target.<selector>.xlings…]` selector MUST NOT name a RESOLVED layer.
//
// Not a style rule, a schedule one. The five resolved layer keys (`c-abi`,
// `compiler`, …) are answered by dependency RESOLUTION, so a predicate naming
// one is held back to the second merge pass further down — which runs after
// every package's build.mcpp has already run and after the root's tool
// provisioning. An entry admitted there would be declared and never installed,
// and the failure it produces is the worst-shaped one there is: the build
// succeeds and the tool is simply absent.
//
// `accelerator` IS ADMITTED, and used to be refused here with the rest. It is
// not resolved from anything: it is `--accel`, or `[build] accel`, read before
// the first package is looked up, so a payload predicated on it is merged in
// the FIRST pass and installed like any other. Refusing it had a cost paid on
// every build of every project with a device island — the vendor toolkit is
// declared unconditionally or not at all, so a CPU-only build downloaded
// gigabytes for a device it was not compiling for.
//
// Refused rather than deferred, and refused at the earliest point that can
// see the predicate. The gate plane answers the case this shape is reached
// for: `[feature-xlings.<f>]` selects a tool by what the project asked for,
// and a feature is known before anything is provisioned.
export std::optional<std::string>
layer_predicated_xlings_refusal(const mcpp::manifest::Manifest& m);

export void merge_conditional_config(mcpp::manifest::Manifest& m,
                                    const cfgpred::Ctx& ctx);

// Desugar `[build].defines` into `-D<x>` on both C and C++ flag channels.
//
// ORDER (both halves are load-bearing): this must run AFTER every merge that
// contributes `defines` (workspace inheritance, then the package's own table,
// then a matching `[target.'cfg(...)'.build]`), and BEFORE the manifest is
// snapshotted into packages[] / fingerprinted, because that snapshot (not the
// manifest) is what the P1689 scan, the compile edges and compute_fingerprint
// actually read. `makePackageRoot` refuses a manifest whose `defines` are
// still unfolded.
//
// `defines` IS A SET KEYED BY MACRO NAME (SPEC-004 §8). A later entry for a
// name replaces the earlier one in place, so a member that restates an
// inherited `NAME=value` produces one `-DNAME=value` word instead of two
// words and a redefinition diagnostic; an entry `!NAME` removes the name.
// A list is not enough for this, because the compiler resolves a repeated
// `-D` by warning (an error under `-Werror`) and a `-U` written in `cxxflags`
// precedes every folded `-D` and so cannot remove one.
//
// The key covers every `-D<NAME>` word already in the flag lists as well:
// those written in `cflags`/`cxxflags` of the same tables, and those folded
// by an earlier call (the layer-conditional pass calls this again with only
// its own entries). A name this call defines or removes supersedes them, so
// the package's compile lines carry at most one definition per name.
//
// Idempotent: clearing the vector after folding makes repeated calls harmless.
// Both `cflags` and `cxxflags` get the macro; assembly units pick it up for
// free via the -D/-U/-I subset the ninja backend filters out of packageCflags.
// A define is a value, so it enters the flag list as one word
// (`flag_element`): `N="x"` reaches the compiler as `-DN="x"` on every host.
export void fold_build_defines_into_flags(mcpp::manifest::BuildConfig& bc);

// The post-condition of the normalisation pipeline, as the snapshot checks it:
// every `defines` entry has been folded into the flag lists. A non-empty list
// here means a merge ran after the fold, and the entries would otherwise be
// dropped without a diagnostic (#690). Returns the internal-error text, or
// nothing when the manifest may be captured.
export std::optional<std::string>
unfolded_defines_error(const mcpp::manifest::Manifest& m);

// How this invocation may use the global dependency cache.
//
//   Global  read + write  (default)
//   Local   neither — every dependency is compiled inside this project's
//           target/, which is what every build did before the cache worked
//   Off     neither, and this build's target/<triple>/<fp>/ directory is
//           cleared first (a full cold rebuild). Sibling build dirs — other
//           profiles, other targets — are left alone.
//
// `--no-cache` used to be the only switch and it meant "clear the build dir",
// which says nothing about a cache (and its help text claimed all of target/);
// it stays as a deprecated alias for Off.
// Where the resolved toolchain spec came from.
//
// This exists so mcpp can tell its own guesses apart from the user's
// instructions. When a resolved toolchain turns out to be unusable on this
// machine (the motivating case: a Windows default that targets the MSVC ABI
// on a box with no Visual Studio), mcpp may quietly revise a default it
// picked itself — but a spec the user wrote into mcpp.toml must produce an
// error instead. A project that needs the MSVC ABI to link vcpkg-built .lib
// files is worse off with a silent ABI swap than with a failed build.
//
// Deliberately derived from the two config layers that already exist rather
// than persisted: no new field, nothing to keep in sync on disk.
export enum class TcOrigin {
    None,               // nothing resolved yet
    ManifestToolchain,  // mcpp.toml [toolchain]           — user explicit
    TargetSection,      // mcpp.toml [target.X].toolchain  — user explicit
    GlobalDefault,      // `mcpp toolchain default`        — user explicit
    TargetPin,          // triple.cppm vocabulary convention
    GraphRequirement,   // `requires = ["mcpp:compiler=…"]` in the graph
    FirstRun,           // chosen and persisted by this very invocation
    BuildProgram,       // the root build program's toolchain phase (mcpp#755) — user explicit
};

// `GlobalDefault` IS DELIBERATELY NOT LISTED, AND THE REASON IS A MEASURED
// REGRESSION RATHER THAN A JUDGEMENT ABOUT WHOSE OPINION COUNTS.
//
// A target row's pin does not name a preferred compiler. It names the payload
// that supplies THAT TARGET'S C library — the mingw payload for
// `x86_64-windows-gnu`, the musl-gcc payload for `*-linux-musl`. Whether the
// user's own default can serve the target instead depends on whether something
// ELSE supplies the target side, and that is knowable only after the dependency
// graph is resolved, which is after this line.
//
// Making the global default outrank the pin was tried and measured: a project
// with no dependencies, a global default of `llvm@22.1.8` and
// `--target x86_64-windows-gnu` stopped building, because clang alone carries no
// C runtime for that target while the payload the row names does. That is a
// working build turned into a failing one by an upgrade.
//
// What the user actually loses is ergonomics, and that is addressed where it is
// visible: when the pin replaces a default the user wrote down, the status line
// SAYS SO and names the one-line override. The structural fix is to defer the
// pin the way the target side itself was deferred — resolve it after the graph,
// where the question it answers has an answer.
export inline bool tc_origin_is_user_explicit(TcOrigin o) {
    return o == TcOrigin::ManifestToolchain || o == TcOrigin::TargetSection
        || o == TcOrigin::BuildProgram;
}

// IS THIS A PAIR THE CONFIGURATION STATES FOR THE MACHINE'S OWN TARGET?
//
// `[toolchain] default` with a `default_target` that is the host's triple
// names the compiler that serves this machine (a Luban system's
// /etc/mcpp/config.toml: its own gcc on aarch64-linux-gnu). A row's
// convention pin does not replace it: on aarch64 it replaced the system's gcc
// with a download of llvm. A cross target keeps the rule above (the
// windows-gnu regression), and a capability pin always applies.
export inline bool configured_native_pair(bool targetFromGlobalDefault, TcOrigin origin,
                                          const mcpp::toolchain::triple::Triple& target,
                                          const mcpp::toolchain::triple::Triple& host) {
    return targetFromGlobalDefault && origin == TcOrigin::GlobalDefault
        && !target.pin_is_capability() && target.str() == host.str();
}

// MAY A BUILD THAT RESOLVED THIS WAY WRITE THE MACHINE'S DEFAULT?
//
// `GraphRequirement` is the one origin that must not: it is a property of a
// package this project depends on, not of this machine. Two branches persist a
// default — the Windows first-run diversion, whose condition is
// `tcSpec.has_value()`, and the MSVC repair, whose gate is "mcpp chose this
// itself" — and a compiler chosen by `requires = ["mcpp:compiler=…"]` satisfies
// both. Measured against the design rather than a run, because it needs a
// Windows box with no toolchain: a bare machine building ONE llvm-requiring
// project would have handed llvm to every later project that asked for nothing.
//
// NAMED RATHER THAN SPELLED INLINE AT EACH SITE. There are two today; the
// third would be written by someone who never read this note, and a predicate
// with a name is something they can find.
export inline bool tc_origin_may_persist(TcOrigin o) {
    return o != TcOrigin::GraphRequirement;
}

// How a resolution came about, for the status line. A convention that replaced
// nothing needs no explanation; one that replaced a user's stated preference is
// a decision the user did not make and must be told about.
export constexpr std::string_view tc_origin_name(TcOrigin o) {
    switch (o) {
        case TcOrigin::ManifestToolchain: return "[toolchain] in mcpp.toml";
        case TcOrigin::TargetSection:     return "[target.<triple>] in mcpp.toml";
        case TcOrigin::GlobalDefault:     return "your default";
        case TcOrigin::TargetPin:         return "target default";
        case TcOrigin::GraphRequirement:  return "required by the dependency graph";
        case TcOrigin::FirstRun:          return "first-run default";
        case TcOrigin::BuildProgram:      return "the build program's toolchain phase";
        case TcOrigin::None:              break;
    }
    return {};
}

// What to tell a user whose build targets the MSVC ABI on a machine that
// cannot serve it. Two shapes, because the two states need different fixes:
//
//   • cl.exe was found but the Windows SDK was not — a half-installed VS.
//     Point at the missing SDK component; switching toolchains would be an
//     over-correction for someone who clearly wants MSVC.
//   • nothing usable at all — the bare-Windows case. Lead with the MinGW-w64
//     route, which needs no Visual Studio and is already a verified target,
//     and keep the "install the C++ workload" option second.
export std::string msvc_unavailable_guidance(const mcpp::toolchain::Toolchain& tc);

export enum class CacheMode { Global, Local, Off };

export std::optional<CacheMode> parse_cache_mode(std::string_view v);

export std::string_view cache_mode_name(CacheMode m);

// ── Sources (mcpp#755) ─────────────────────────────────────────────────────
//
// WHERE EACH THING THIS BUILD USES CAME FROM: the build toolchain, the
// toolchain that runs build programs, every xlings payload, and every tool a
// plugin runs. One record per subject, decided once and read by everything
// that reports it -- the status lines, the `Finished` summary, `mcpp why`,
// `resolution.json` and `--managed-only` -- so no two of them can disagree.
//
// THE CLASS IS A CLOSED VOCABULARY, and the line it draws is the one a reader
// needs: whether the ecosystem chose (managed, pinned) or a person or a
// machine did (custom, program, host). A build whose every source is managed
// or pinned prints exactly what it printed before this record existed.
export enum class SourceClass {
    Managed,   // the ecosystem's default: nothing was written
    Pinned,    // a managed payload or toolchain at a version a manifest chose
    Custom,    // a path stated in mcpp.toml, an environment variable or config.toml
    Program,   // decided by a build program
    Host,      // found on PATH or on the host, its version stated by nobody
};

export constexpr std::string_view source_class_name(SourceClass c) {
    switch (c) {
        case SourceClass::Managed: return "managed";
        case SourceClass::Pinned:  return "pinned";
        case SourceClass::Custom:  return "custom";
        case SourceClass::Program: return "program";
        case SourceClass::Host:    return "host";
    }
    return "managed";
}

export constexpr bool source_class_is_default(SourceClass c) {
    return c == SourceClass::Managed || c == SourceClass::Pinned;
}

export struct SourceDecision {
    // `toolchain.build`, `toolchain.bootstrap`, `payload:<ns>:<name>`,
    // `tool:<module>:<name>`.
    std::string subject;
    // What was used: a spec, a directory, a program.
    std::string value;
    // What it is, when the value is only where it is: `clang 22.1.8` for a
    // toolchain named by path. Shown before the value on a `Using` line.
    std::string detail;
    SourceClass cls = SourceClass::Managed;
    // Who said so: `default`, `manifest`, `env`, `config`, `build-program`,
    // `graph`; with the file and line, or the variable, that said it.
    std::string originKind = "default";
    std::string originFile;
    int         originLine = 0;
    std::string originKey;
    // The package whose declaration this answers, when it answers one.
    std::string decidedFor;
    // The candidates in priority order and what became of each, for `mcpp why`.
    std::vector<std::string> considered;
    // A tool that stands for a payload (`<ns>:<name>`): the statement that
    // chose it is the payload's own when it took an override or the payload,
    // and then the payload's line is the one reported.
    std::string payload;
    bool announce = true;
};

// `custom · mcpp.toml:22`, `program · build.mcpp:9`, `host · PATH`: the tag a
// status line and `mcpp why` print after a non-default source.
export std::string source_tag(const SourceDecision& d,
                              const std::filesystem::path& relativeTo = {});

// A condition a planning pass reports instead of acting on (PrepareIntent::Describe): the
// code is stable and the message is for people. Emitted as diagnostics by the
// command that asked for the plan, at the severity carried here — most notes
// are warnings the document is still complete despite (a lock that would
// change, a generated file left unmaterialized); a build program whose run
// failed under `PrepareIntent::Describe` (#699 item 2, E3) is an error, because the sets it
// would have shaped are described without its directives.
export struct PlanNote {
    std::string code;
    std::string message;
    mcpp::wire::Severity severity = mcpp::wire::Severity::Warning;
    // The absolute, native path of the file the condition is about (a
    // package's `build.mcpp`), empty when the note names no file.
    // `mcpp.build.build_database::render` rewrites it to the workspace-
    // relative form every other `path` in the document uses.
    std::string path;
};

// A source tree outside the project that a build read, with the classification
// of its own package.
//
// WHICH FILES OF A TREE CAN CHANGE THE GRAPH IS A PROPERTY OF THE PACKAGE THAT
// OWNS THEM. `.ixx` is a module interface only where a package declares it in
// `[build] module_extensions` (the built-in table is `.cppm`), and a provider
// declares it for its own sources without the consumer having a `.ixx` file at
// all. The freshness sweep used the consumer's table for every tree and so
// classified a provider's `.ixx` as a file of no interest (#756). The tables
// are recorded with the root, from the package's effective manifest, so the
// sweep asks each tree the question its owner answers.
export struct DepSourceRoot {
    std::filesystem::path    root;
    std::vector<std::string> moduleExtensions;
    std::vector<std::string> deviceExtensions;
    bool operator==(const DepSourceRoot&) const = default;
};

// WHAT A PREPARATION IS FOR. One answer, from which each phase reads what it may
// do: whether it compiles, whether it runs the package's programs, whether it
// writes the project. Three switches that grew one per caller had answered it
// before, each phase asking the ones it knew of (2026-11-14).
export enum class PrepareIntent {
    // Plan, then build.
    Build,
    // PLANNING TO DESCRIBE, NOT TO BUILD (`mcpp emit build-database`, publish,
    // the doctor). With `work_dir` pointed outside the project, three things
    // still reached it or ran a compiler, and this intent settles each: the std
    // module is described (mcpp::toolchain::describe_std_module) instead of
    // compiled; the root package's `[build] generated_files`, which are sources
    // and live in the source tree, are compared instead of written, and a
    // missing or stale one is recorded in BuildContext::planNotes; and mcpp.lock
    // is READ from the project root, as the resolution input it is, while the
    // lock this planning produces is written under `work_dir`. Build programs
    // still run.
    Describe,
    // THE CONFIGURATION, NOT THE SOURCES (`prepare_configuration`, SPEC-013
    // §9): what the project's sources would be refused for -- `import std`
    // with no C++ run-time in the graph -- is a note of the report, and the
    // configuration is still reported.
    Configure,
    // THE CONFIGURATION TESTS BUILT ELSEWHERE RUN IN (`mcpp test --archive`,
    // SPEC-015 §4): a configuration that compiles nothing. A toolchain this
    // machine cannot compile with -- the MSVC ABI with no Visual Studio -- is
    // no refusal, and no build program or host tool is compiled or run: their
    // directives and outputs shape compiles, and the tests' programs and
    // files are the archive's.
    RunBuilt,
};

export struct BuildContext;

// A BUILD PROGRAMS' GRAPH a prepare planned (mcpp#797), for the readers that
// describe it: `mcpp emit build-database` lists its units (SPEC-005 v1.8).
// `programOf` maps each member of the graph to the package whose build program
// it is.
export struct BuildProgramGraph {
    std::shared_ptr<const BuildContext>   ctx;
    std::filesystem::path                 dir;
    std::map<std::string, std::string>    programOf;
};

// One candidate of a request's selection, and the selection (SPEC-016 §4), for
// `mcpp why target` and the machine output. `request` empty: the build is the
// host's own, which no selection decides.
export struct TargetCandidate {
    std::string identity, provider, why;
    int         priority = 0;
    bool        available = false;
    std::string tier;   // of the arrangement: the provider entry's, else the row's
};

export struct TargetSelection {
    std::string                  request, identity, provider, why;
    int                          priority = 0;
    bool                         fallback = false;
    std::vector<TargetCandidate> candidates;
};

// What a consumer of one package is given, which `mcpp pack` states in a
// library package (design 2026-12-25 §7.1): its published include
// directories, expanded and with its features', its link words, its interface
// macros with the value this build gave each as the default, and its active
// features.
// A version dependency of a library being packaged: the prebuilt package its
// index entry names (empty: none), and whether it compiles C++, whose layouts a
// consumer of this library's binary has to have from the same version.
export struct PublishedDependency {
    std::string name;   // `<namespace>.<name>`
    std::string version;
    std::string prebuilt;
    bool        cxx = false;
    bool        isPrivate = false;
    bool        apart = false;    // linked as a library of its own
};

// One a package cannot name: reached by a path or a revision that states no version.
export struct UnnamedDependency {
    std::string name;             // `<namespace>.<name>`
    std::string key;              // as the project writes it
    bool        apart = false;    // linked as a library of its own
};

export struct PublishedUsage {
    std::vector<std::filesystem::path> includeDirs;
    std::vector<std::filesystem::path> includeDirsAfter;
    std::vector<std::string>           linkWords;
    std::vector<std::pair<std::string, mcpp::manifest::Manifest::AssignableDefine>> defines;
    std::vector<std::string>           features;
    std::vector<PublishedDependency>   dependencies;
    std::vector<UnnamedDependency>     unnamed;
    // The package each dependency of the manifest is, by its key there: a key
    // names a package of the default namespace without it.
    std::map<std::string, std::string> packageOf;
};

// The dependency `BuildOverrides::subject_name` names, as the graph resolved
// it: where it is, its manifest before feature activation, its version, and the
// digest its index entry states.
export struct SubjectDependency {
    std::filesystem::path root;
    std::shared_ptr<const mcpp::manifest::Manifest> manifest;
    std::string version;
    std::string sha256;
};

// One assignable macro of one package, after the closure's merge
// (design 2026-12-08). `source` is `default`, `request` or `decision`.
export struct DefineResolution {
    std::string package;
    std::string macro;
    std::string value;
    std::string source;
};

// Role of a vote targeting a member of a feature mutex group (mcpp#1071).
export enum class MutexGroupRequestRole {
    Decision,
    Request,
};

export constexpr std::string_view mutex_group_role_name(MutexGroupRequestRole r) {
    switch (r) {
        case MutexGroupRequestRole::Decision: return "decision";
        case MutexGroupRequestRole::Request:  return "request";
    }
    return "request";
}

// Which package instance a mutex-group resolution belongs to.
export enum class MutexGroupInstance {
    Build,
    Target,
};

export constexpr std::string_view mutex_group_instance_name(MutexGroupInstance i) {
    switch (i) {
        case MutexGroupInstance::Build:  return "build";
        case MutexGroupInstance::Target: return "target";
    }
    return "target";
}

// How the winning member (or absence of one) of a mutex group was determined.
export enum class MutexGroupSource {
    None,
    Decision,
    Request,
    Default,
    Dormant,
};

export constexpr std::string_view mutex_group_source_name(MutexGroupSource s) {
    switch (s) {
        case MutexGroupSource::None:     return "none";
        case MutexGroupSource::Decision: return "decision";
        case MutexGroupSource::Request:  return "request";
        case MutexGroupSource::Default:  return "default";
        case MutexGroupSource::Dormant:  return "dormant";
    }
    return "none";
}

// Resolution or refusal status of a feature mutex group.
export enum class MutexGroupStatus {
    Ok,
    Dormant,
    Conflict,
    Decision,
    Unset,
    Gate,
    Owner,
};

export constexpr std::string_view mutex_group_status_name(MutexGroupStatus s) {
    switch (s) {
        case MutexGroupStatus::Ok:       return "ok";
        case MutexGroupStatus::Dormant:  return "dormant";
        case MutexGroupStatus::Conflict: return "conflict";
        case MutexGroupStatus::Decision: return "decision";
        case MutexGroupStatus::Unset:    return "unset";
        case MutexGroupStatus::Gate:     return "gate";
        case MutexGroupStatus::Owner:    return "owner";
    }
    return "ok";
}

// One request or decision targeting a member of a feature mutex group (mcpp#1071).
export struct MutexGroupRequestRecord {
    std::string           member;
    std::string           requester;
    std::string           table;
    MutexGroupRequestRole role = MutexGroupRequestRole::Request;
};

// Resolved (or refused) state of one feature mutex group on one package instance.
export struct MutexGroupResolution {
    std::string                          package;
    std::string                          group;        // canonical id (<group> or <gate>.<group>)
    std::string                          name;         // short group name
    std::string                          gate;         // empty if ungated
    bool                                 gateActive = true;
    MutexGroupInstance                   instance = MutexGroupInstance::Target;
    std::vector<std::string>             members;
    std::string                          defaultMember;
    bool                                 hasDefault = false;
    bool                                 required = false;
    std::string                          decision;     // winning decision member, if any
    std::string                          active;       // winning active member, or empty
    MutexGroupSource                     source = MutexGroupSource::None;
    MutexGroupStatus                     status = MutexGroupStatus::Ok;
    std::vector<MutexGroupRequestRecord> requests;
    std::string                          fix;
    std::vector<std::string>             alternatives;
};

// Returns and clears the structured mutex-group report recorded by the last
// `prepare_build` call (populated on both success and mutex-group refusal).
export std::vector<MutexGroupResolution> take_mutex_group_report();

export struct BuildContext {
    // The build programs' graphs this prepare planned to describe them
    // (`PrepareIntent::Describe`; empty otherwise).
    std::vector<BuildProgramGraph>  buildProgramGraphs;
    // The root is a build plugin, planned in the build-program configuration
    // (mcpp#797, SPEC-007 P3). `mcpp pack` refuses it (P5).
    bool                            buildPluginRoot = false;
    // THE PER-MACHINE JOB DEFAULT, carried so it is read once.
    //
    // `[build] default_jobs` in `$MCPP_HOME/config.toml` is the machine's
    // answer to "how many at once". `prepare_build` resolves it into the build
    // schedule itself; this field exists for the SECOND reader --
    // `mcpp test`'s runner concurrency (execute.cppm) -- which calls
    // `resolve_jobs` again after this function has returned. Recorded rather
    // than re-read, because a second `load_or_init` there would be a second
    // parser of one file, and because the two readers must not be able to
    // disagree about the machine.
    int                             globalDefaultJobs = 0;
    // What the preparation was for: a preparation that compiles nothing
    // (`PrepareIntent::RunBuilt`) provisioned no tool, and its readers find
    // the programs it would have built another way.
    PrepareIntent                   intent = PrepareIntent::Build;
    // The root's exact pins of packages every consumer shares (T3): what
    // `mcpp publish` refuses in a library, one line each.
    std::vector<std::string>        sharedExactPins;
    // The files the root's build program's compile read that no package
    // identity covers (design 2026-11-21, build programs' inputs §3.2): what
    // `mcpp publish` compares with what the package's archive carries.
    std::vector<std::filesystem::path> rootProgramReads;
    // --strict: degradations reported through mcpp::diag become errors.
    // Carried on the context because the build's degradations are discovered
    // during backend emission, i.e. after prepare_build has returned — the
    // single place that settles the policy is run_build_plan (execute.cppm).
    bool                            strict = false;
    mcpp::manifest::Manifest        manifest;
    // Assignable macros resolved for this build. Empty when no package
    // declares one. `mcpp why defines` prints them.
    std::vector<DefineResolution>   defineResolutions;
    // Feature mutex groups resolved for this build. `mcpp why features` prints them.
    std::vector<MutexGroupResolution> mutexGroupResolutions;
    mcpp::toolchain::Toolchain      tc;
    mcpp::toolchain::Fingerprint    fp;
    mcpp::provider::runtime::RuntimeSelection runtimeSelection;
    mcpp::runtime::RuntimeBinding runtimeBinding;
    std::filesystem::path           projectRoot;
    // THE SOURCE TREES THIS BUILD READ THAT ARE NOT UNDER `projectRoot`.
    //
    // A `path` dependency — which is what every workspace member is to its
    // siblings — contributes translation units from a directory the fast path
    // has no way to name. `sources_newer_than` sweeps the project being built,
    // so a NEW FILE appearing in such a tree is invisible to it: ninja cannot
    // report an edge that was never emitted, and the fast path replays a
    // build.ninja that predates the file. Measured before this field existed:
    // `mcpp build` printed `Finished dev in 0.00s` and the module was never
    // compiled.
    //
    // Recorded rather than re-derived, because the authoritative answer is
    // which packages this build ACTUALLY read from source — the fast path
    // cannot resolve dependencies without becoming prepare_build, and a second
    // derivation would drift from the first exactly when a resolution rule
    // changes. Written into `.build_cache`; see BuildCacheEntry::depSourceRoots.
    std::vector<DepSourceRoot> depSourceRoots;
    // `<payload>/bin` and then `<payload>` of every installed `[xlings] deps`
    // payload of the runtime-owner manifest, in declaration order (#544); the
    // pair comes from runner_lookup::payload_search_dirs. Read by
    // choose_runner's lookup (mcpp.build.runner_lookup) so a runner may name
    // a program the project declared without writing the payload's
    // home-and-version path into the manifest. Computed by the same
    // resolution `fillXpkgDirs` uses for build programs; a payload that is
    // declared but not installed contributes nothing, and the lookup then
    // continues to PATH.
    std::vector<std::filesystem::path> xlingsDepBinDirs;
    // The `bin` of the environment the project states (`[xlings] subos`);
    // empty when it states none. The second segment of a child's PATH
    // (launch_env::child_path, design 2026-11-27 §4.2).
    std::filesystem::path statedEnvironmentBin;
    // What selects that environment for its programs, beside PATH: the project and its variant of a
    // project file of xlings whose state is the machine's xlings' (`XLINGS_PROJECT_DIR`,
    // `XLINGS_PROJECT_SUBOS`, design 2026-12-18 §5.7), whose programs dispatch by them. Empty otherwise.
    std::vector<std::pair<std::string, std::string>> statedEnvironmentVars;
    // THE EXECUTION HOST'S WRAPPER (`run_under`, design 2026-10-23 §3.7):
    // decided once by prepare from the override, the project and this
    // machine's defaults, and composed in front of the runner by every verb
    // that executes an artifact. Empty = this machine. `runUnderOrigin` says
    // where it was stated, for the line that announces it.
    std::vector<std::string> runUnder;
    std::string              runUnderOrigin;
    // THE HOST GRAPH'S PLATFORM (SPEC-013 §6): what the build programs and the
    // tools of this build are built for. Inactive = the host conventions.
    // The target's is `plan.platform`.
    mcpp::platform::Resolved hostPlatform;
    // The host graph's triple and compiler, prepared for `mcpp self env --host`
    // only: under a host platform, the platform's target of this machine's
    // architecture and the platform's toolchain; else the toolchain the build
    // programs are compiled with.
    std::string hostTriple;
    std::string hostCompiler;
    std::string hostCompilerOrigin;
    // The payload directory of every `[xlings]` address resolved above, for
    // the fast path's presence check (#716). See BuildCacheEntry::xlingsPayloads.
    std::vector<std::filesystem::path> xlingsPayloads;
    // True when the graph declared a `when = "run"` tool that THIS invocation
    // did not provision, because it was not going to execute anything. The
    // build cache records it so `mcpp run`'s fast path declines an entry a
    // plain `mcpp build` wrote — see BuildCacheEntry::runTierPending.
    bool runTierPending = false;
    // What `--features` asked for, verbatim. Carried so the build cache entry
    // can record the set its artefacts were built with — the output directory
    // is keyed on a fingerprint that includes the features and the entry was
    // not, which let a plain build serve a featured artefact.
    std::string activeFeatureRequest;
    std::filesystem::path           outputDir;
    // THE BUILD DIRECTORY'S LOCK (mcpp.build.dirlock, mcpp#839): taken when
    // the finish phase starts writing `outputDir`, held through ninja, and
    // dropped (`reset()`) before a program or a test runs. Shared because a
    // context is copied; the last copy releases it. Null for a planning pass
    // that describes (PrepareIntent::Describe), which works in its own directory.
    std::shared_ptr<mcpp::home::FileLock> buildLock;
    // THE PLAN'S LOCK (design 2026-11-27 §3.7.1, SPEC-019 `plan-locks`): held
    // with `buildLock` shared when the plan has a directory of its own
    // (`planStateDir`, relative to `outputDir`), so commands that select
    // different members build at once. `planLocks` says which holding this
    // build took, `selection` or `configuration`, and `planLocksWhy` why.
    std::shared_ptr<mcpp::home::FileLock> planLock;
    std::filesystem::path           planStateDir;
    std::string                     planLocks = "configuration";
    std::string                     planLocksWhy;
    std::filesystem::path           stdBmi;
    std::filesystem::path           stdObject;
    // PrepareIntent::Describe: what the std module build WOULD be (sources are on the
    // toolchain), set when the graph imports std. A build compiles it instead
    // and leaves this empty.
    std::optional<mcpp::toolchain::StdModuleDescription> stdModule;
    // The packages this build read from an editable source tree: the root, and
    // every package whose root is neither in a store nor in a hash-addressed git
    // checkout (the same test depSourceRoots applies). `sources` are the
    // package's source globs, relative to `root`. Read by the build database for
    // the inputs it lists.
    struct SourcePackage {
        std::string                 name;
        std::filesystem::path       root;
        std::vector<std::string>    sources;
    };
    std::vector<SourcePackage>      sourcePackages;
    std::vector<PlanNote>           planNotes;
    mcpp::build::BuildPlan          plan;
    // The scanned module graph. Only `mcpp pack` reads it — see the note at
    // the assignment for why the plan cannot answer its question.
    mcpp::modgraph::Graph           graph;
    // The level the build was planned under (`[build] reproducibility`).
    mcpp::build::reproducibility::Level reproducibility = mcpp::build::reproducibility::Level::Default;
    // Resolved profile name (resolve_profile_name). Carried so run_build_plan
    // can record it in .build_cache — without it the fast path cannot tell
    // whether a cached build.ninja was generated for the profile being asked
    // for — and so `Finished <profile>` stops being a hardcoded "release".
    std::string                     profile;
    // WHY THIS COMPILER — carried so the QUERY can answer it too.
    //
    // A build says so on its status line. `mcpp why toolchain --format json`
    // exists precisely to answer "what would this resolve to, and why", and a
    // consumer that had to parse the prose to learn that a dependency chose the
    // compiler would be doing the substring matching the machine interface was
    // introduced to remove.
    struct CompilerChoice {
        std::string origin;      // tc_origin_name(): who decided
        std::string requiredBy;  // the package, when the graph decided
        std::string replaced;    // the spec displaced, when one was
    };
    CompilerChoice                  compilerChoice;
    // WHICH ROW AND WHICH PROVIDER THE REQUEST WAS GIVEN (SPEC-016 §4).
    TargetSelection                 targetSelection;
    // THE SOURCES THIS BUILD USED (mcpp#755), one entry per subject. See
    // SourceDecision.
    std::vector<SourceDecision>     sources;
    // Resolved global-cache mode. Read side is honored in prepare_build; write
    // side in run_build_plan.
    CacheMode                       cacheMode = CacheMode::Global;

    // M3.2 BMI cache: deps that did NOT hit cache and therefore need
    // populate_from(...) AFTER backend.build succeeds.
    struct CacheTask {
        mcpp::bmi_cache::CacheKey       key;
        mcpp::bmi_cache::DepArtifacts   artifacts;
        // A `path` dependency's tree, the file of its stat rows, what its
        // manifest names beside it and the digest its key holds (mcpp#974):
        // read again before the entry is written.
        std::filesystem::path           treeRoot, treeRows;
        std::vector<std::filesystem::path> treeNamed;
        std::string                     treeDigest;
        // Its units in the plan, and what the key names of files that can change in place: the directory of
        // each `path` package, and the directories of headers their manifests name, whose links are followed.
        std::vector<std::size_t>        treeUnits;
        std::vector<std::filesystem::path> knownTrees, knownHeaders;
        // The entries of the module interfaces it imports, read after they
        // are filled: `key.imports` records each one's digest (SPEC-001 §10.4
        // item 7).
        std::vector<mcpp::bmi_cache::CacheKey> interfaces;
    };
    std::vector<CacheTask>          depsToPopulate;

    // Deps that DID hit the global cache, and how many compile units each one
    // spared. run_build_plan reports the count so the "Cached" line cannot be
    // true-looking and empty at the same time.
    struct CachedDep {
        std::string name;
        std::string version;
        std::size_t units = 0;
    };
    std::vector<CachedDep>          cachedDeps;
    // Each package the global cache did not serve, and why, as a token
    // (design 2026-11-20 §5.4): `no-identity`, `unnamed-sources`,
    // `unnamed-upstream`, `outside-store`, `unaddressable-unit`, or `miss`
    // when the entry is filled after the build. `--verbose` prints them and
    // the build record keeps them; a refusal that says nothing cannot be
    // told from a cache that does not work.
    struct CacheDecision {
        std::string name;
        std::string version;
        std::string reason;
    };
    std::vector<CacheDecision>      cacheDecisions;

    // What the dependency walk actually RESOLVED, keyed by the root manifest's
    // dependency map key. The "Compiling <dep> v<version>" banner used to read
    // `manifest.dependencies[...].version` — the constraint as authored — so a
    // caret dep announced itself as `v^1.92.8` (mcpp#363). The resolution result
    // already existed inside prepare_build; the banner and mcpp.lock were simply
    // reading the input instead of the output. Both now read this.
    std::map<std::string, std::string> resolvedVersions;
    // What a consumer of the package being built is given: of the root, or of
    // the selected member `focus_on_member` and `with_member` answer for.
    PublishedUsage                  published;
    // The dependency `BuildOverrides::subject_name` named.
    std::optional<SubjectDependency> subject;
    // The sonames of the shared libraries the graph's packages supply, those
    // of a supplier of a target-side layer excepted: their version nodes are
    // of a dependency's release, not of the platform (SPEC-014 §4.9).
    std::vector<std::string>        suppliedLibraries;
    // The selected members of a workspace plan (workspace design 2026-09-29
    // §15), in selection order: each member's manifest (its hooks, its
    // `[pack]`, its identity), its root, and the directory below `bin/` its
    // products are in. Empty outside a workspace plan, whose subject is
    // `manifest` itself.
    struct WorkspaceMember {
        std::string                 name;        // qualified package name
        std::string                 memberPath;  // as `[workspace] members` writes it
        std::filesystem::path       root;
        std::string                 productDir;  // empty: `bin/` itself
        mcpp::manifest::Manifest    manifest;
        PublishedUsage              published;
    };
    std::vector<WorkspaceMember>    workspaceMembers;
    // The command's selection and this plan's group, each the member paths
    // joined by a unit separator; empty outside a workspace. A fast-path
    // record is written, and matched, per selection and group (§15).
    std::string                     workspaceRequest;
    std::string                     workspaceGroup;
    // Which packed member each package acts for, in a plan of several
    // selected members (member selection design 2026-09-30, K1): for every
    // package of the plan, the selected members whose dependency closure
    // reaches it, in discovery order, a member reaching itself. Empty for a
    // plan of one member or none, where the plan's one subject is what every
    // package acts for. Read through `pack_owner`.
    std::map<std::string, std::vector<std::string>> packReach;
    // The packages that declared each pack format with
    // `mcpp::provides_pack_format`, by format, as qualified package names.
    // Collected on every pass, with `plan.providedPackFormats`, which it
    // refines: the plan knows the set of formats and this knows who provides
    // each.
    std::map<std::string, std::vector<std::string>> packFormatProviders;
    // By provider (a package in `packFormatProviders`): the programs it stated
    // with `mcpp::pack_program`, and the warnings it stated in this pass, which
    // a pack whose provider submitted nothing gives as the provider's reasons
    // (design 2026-11-15 N30).
    std::map<std::string, std::vector<std::string>> packPrograms;
    std::map<std::string, std::vector<std::string>> packReasons;
};

// The selected member a package acts for in a packaging pass: the package
// itself when it is one of the members, the one member that reaches it when
// exactly one does, and none (empty) when several do. `reach` is the package's
// entry of `BuildContext::packReach`. Written once and read by prepare, which
// hands each program the stage of the member it acts for, and by `mcpp pack`,
// which attributes each action a program submitted to a member.
export inline std::string pack_owner(std::string_view package,
                                     const std::vector<std::string>& reach) {
    if (std::ranges::find(reach, package) != reach.end()) return std::string(package);
    return reach.size() == 1 ? reach.front() : std::string{};
}

// The ONE cache-mode resolver, for the same reason resolve_profile_name exists:
// execute.cppm's fast paths deliberately skip prepare_build, so they need to
// settle the mode from the same rule. Pure in (manifest, override, environment).
//
// `--cache` on the command line already bypasses the fast path, so the override
// argument is empty there; it is threaded anyway so there is exactly one place
// where precedence is written down.
//
// Precedence: --cache > MCPP_BUILD_CACHE > [build] cache > global. An
// unparseable value falls through to the next source rather than silently
// meaning "global" — see prepare_build, which also reports it.
// A plan of one workspace member, read as that member (workspace design
// 2026-09-29 §15): the member's manifest and root become the context's, and
// its link group's runtime fields become the plan's, so a reader that asks
// "the package being built" -- `mcpp pack`, the runtime closure it stages --
// is answered about the member rather than about the virtual root. Called
// after the plan's graph is written; the plan's own fields are exchanged, not
// lost. A context of any other shape is left as it is.
export void focus_on_member(BuildContext& ctx);

// The target a plan's files are for, by its canonical name.
export std::string target_name(const BuildContext& ctx);

// Reads `fn` with the plan describing one workspace member (workspace design
// 2026-09-29 §15): the member's link group is exchanged into the plan's own
// fields for the call, so what a member's tests run against, or what its
// package is made of -- its runtime directories, the files its runtime needs --
// is its closure's, and no other member's; and the member's manifest and root
// become the context's, so a reader that asks "the package being built" is
// answered about the member. `owner` is the member's qualified package name.
// Outside a workspace plan, for an empty `owner` and for a name the plan does
// not hold, the plan is read as it is.
//
// Every exchange is undone before the call returns, also when `fn` throws: a
// drive emits the plan and must see its own fields, and the next member is
// read from the plan as the group left it. The exchange is of fields, not of
// copies, so a member's view costs no more than a swap. This is
// `focus_on_member` for a plan of several members, and scoped.
export template <class F>
void with_member(BuildContext& ctx, std::string_view owner, F&& fn) {
    BuildPlan::LinkGroup* group = nullptr;
    BuildContext::WorkspaceMember* member = nullptr;
    if (!owner.empty()) {
        for (auto& g : ctx.plan.linkGroups)
            if (!g.linkOnly && g.member == owner) { group = &g; break; }
        for (auto& m : ctx.workspaceMembers)
            if (m.name == owner) { member = &m; break; }
    }
    if (!group && !member) { fn(); return; }
    struct Exchange {
        BuildContext& ctx;
        BuildPlan::LinkGroup* group;
        BuildContext::WorkspaceMember* member;
        void flip() {
            if (group) swap_link_group(ctx.plan, *group);
            if (member) {
                std::swap(ctx.manifest, member->manifest);
                std::swap(ctx.projectRoot, member->root);
                std::swap(ctx.published, member->published);
            }
        }
        Exchange(BuildContext& c, BuildPlan::LinkGroup* g, BuildContext::WorkspaceMember* m)
            : ctx(c), group(g), member(m) { flip(); }
        ~Exchange() { flip(); }
    } exchange{ctx, group, member};
    fn();
}

// WHERE THE PROJECT'S COMPILE DATABASE IS PUBLISHED (design 2026-10-26 D14),
// relative to the project root; empty when it is not. MCPP_COMPILE_COMMANDS
// ("off" or "none" for no copy), then `[build] compile_commands` of the
// manifest ("" for no copy), then the machine's default from config.toml.
// The configuration's own database is in its build directory either way.
export std::string resolve_compile_commands(const mcpp::manifest::Manifest& m,
                                            std::string_view machineDefault);

export CacheMode resolve_cache_mode(const mcpp::manifest::Manifest& m,
                                    std::string_view override_mode);

// The ONE profile-name resolver. Shared with execute.cppm's fast paths:
// they deliberately skip prepare_build, so before this existed they had no
// idea which profile the request meant — and `.build_cache` keyed entries by
// target triple alone. Net effect: `mcpp build --release` followed by a bare
// `mcpp build` reported success in 0.00s and left the RELEASE artifacts in
// place. The rule is pure (manifest + one override string), so both sides can
// evaluate it without resolving a toolchain or scanning the module graph.
//
// Precedence: --profile/--release/--dev > [build].default-profile > `fallback`.
// The global default is "dev" (-O0 -g) per the dominant convention
// (Cargo/Meson/CMake/Zig/Bazel/MSBuild all default to debug).
//
// `fallback` exists for ONE caller: `mcpp pack`, where the artifact leaves this
// machine and an unoptimized build with the publisher's absolute source paths
// in it is never what was meant. It changes the LAST step only, so a manifest
// that states `[build] default-profile` still decides — packaging an artifact
// with different flags than `mcpp build` produces would be its own surprise.
// Adding a parameter here rather than a second resolver keeps the precedence
// rule in one function, which is why this function exists at all.
export std::string resolve_profile_name(const mcpp::manifest::Manifest& m,
                                        std::string_view override_name,
                                        std::string_view fallback = "dev");
// Why `name`, as `resolve_profile_name` answers it, names no profile of the
// project: neither a built-in one nor a `[profile.<name>]`, or a name no
// directory can have. A misspelt `--profile relase` built with the settings of
// `release` and said it had built `relase` (measured on 2026.12.27.2).
export std::optional<std::string> profile_name_error(const mcpp::manifest::Manifest& m, std::string_view name);

// THE OVERRIDE NAME THE COMMAND LINE STATES, OR "" FOR NONE (#649 E9).
//
// `--profile NAME` > `--release` > `--dev`, and one function for every verb
// that takes the spellings (`build`, `run`, `test`, `emit build-database`,
// `pack`). The rule used to be written twice and the copies disagreed:
// `mcpp build --profile dev --release` built `dev` while `mcpp run` given the
// same line built `release`. Its result is `resolve_profile_name`'s
// `override_name`.
export std::string profile_override_from_flags(std::string_view profileOption,
                                               bool release, bool dev);

// Command-level overrides (--target / --static).
// Empty defaults preserve pre-existing behaviour exactly.
// THE ROOT OF A PACKAGE A STATEMENT NAMES (`xim:<name>@<version>`), for the
// readers outside prepare (a runner's packages, SPEC-016 §6): where the payload
// stands, installed first when `install` and it does not stand.
export std::expected<std::filesystem::path, std::string>
package_root(const std::string& ref, bool install);


export struct BuildOverrides {
    // Where the package being built LIVES (its mcpp.toml). Empty = walk up from
    // the process cwd, which is what every user-facing invocation does. Set by
    // the tool-provisioning pass, which builds a package that lives in the
    // registry rather than under the cwd.
    std::filesystem::path project_root;
    // Where mcpp WRITES. Empty = the project root, which is the historical
    // (and for a normal build, correct) behaviour.
    //
    // The two are separate because a registry package root is shared across
    // projects and may be read-only — build_program.cppm has said so in a
    // comment since G2, and until now nothing could honour it for anything
    // bigger than build.mcpp's own scratch dir. Splitting "source" from "work"
    // is what lets mcpp build such a package at all.
    //
    // EVERYTHING derived from it moves together: target/, mcpp.lock,
    // compile_commands.json, .mcpp/, and build.mcpp's artifact dir. Moving
    // only some would be worse than moving none — a half-redirected build
    // writes into the shared root anyway, just less visibly.
    std::filesystem::path work_dir;
    // What this preparation is for (PrepareIntent), and what each phase reads
    // of it.
    PrepareIntent intent = PrepareIntent::Build;
    bool describes()  const { return intent == PrepareIntent::Describe; }
    bool configures() const { return intent == PrepareIntent::Configure || intent == PrepareIntent::RunBuilt; }
    bool compiles()   const { return intent != PrepareIntent::RunBuilt; }
    // `mcpp fetch --to`: the machine a bundle is for has an empty tool store and builds each tool, so the graph of a
    // tool this machine's store holds is resolved too, and what it takes is recorded (effects::packages_used).
    bool        for_bundle = false;
    // #355 tool provisioning re-enters prepare_build for the tool package. A
    // tool package's own build.mcpp may legitimately want another tool (gRPC's
    // wants protoc), so the depth cannot be 1 — but an unbounded chain is a
    // bug, and hanging is a worse diagnostic than a named cycle.
    int         tool_depth = 0;
    // The request chain, for that diagnostic. "root → grpc:grpc_cpp_plugin → …"
    std::string tool_chain;
    // The (package source, tool) pairs being built by the enclosing sub-builds,
    // outermost first. A request for one of them is the tool's own build asking
    // for itself, refused at its first repetition (#649 E6).
    std::vector<std::string> tool_chain_sources;
    // The project trees of the builds above this one (mcpp#974): a package
    // below one of them is that project's own and is built in place, as one
    // below this build's root is, rather than shared through the global cache.
    // Each sub-build is given its parent's, and its parent's root.
    std::vector<std::filesystem::path> own_roots;
    // The toolchain spec a host-tool sub-build uses, decided by the build that
    // requested the tool and recorded in the tool's store key (#710). Beats
    // every other source, `--toolchain` included, because the requesting build
    // already took `--toolchain` into account when it decided. Empty for every
    // user-facing invocation.
    std::string toolchain;
    // Use THIS manifest instead of reading `<project_root>/mcpp.toml`.
    //
    // Required for a `compat`-style registry package (Form B), which ships no
    // mcpp.toml at all — its manifest is synthesized from the `.lua`
    // descriptor during resolution. Without this the tool sub-build could only
    // ever handle packages that carry their own manifest (Form A), which
    // excludes most of the index, protobuf among them.
    //
    // Must be the PRISTINE manifest, before feature activation: the sub-build
    // activates its own feature set, and starting from an already-activated
    // copy would fold the same feature sources in twice.
    // A shared_ptr rather than an optional<Manifest>: BuildOverrides is an
    // EXPORTED struct, and embedding a large value type in the module
    // interface made GCC fail to write the cluster at all
    // ('failed to read compiled module cluster ...: Bad file data' when
    // mcpp.build.execute imported it). A pointer keeps the exported layout
    // trivial, and it also avoids copying the manifest per tool build.
    std::shared_ptr<const mcpp::manifest::Manifest> preloaded_manifest;
    // `mcpp pack` of a library: what the platform's `interface` names is built
    // too, to write the interface for programs of a system (SPEC-014 §6.1).
    bool library_package = false;
    // The package is one of an index (`mcpp pack --from`): its shared libraries
    // are named as a graph that depends on it names them (SPEC-014 §4.8).
    bool index_package = false;
    // `mcpp pack --from`: the dependency of the root the plan reports as
    // `BuildContext::subject`, by its namespace and name.
    std::string subject_namespace;
    std::string subject_name;
    // THE BUILD PROGRAMS' GRAPH (mcpp#797). Set on the sub-build that compiles
    // a build's programs (prepare/host_graph.cpp). Every package it shares
    // with the build that asked is taken at the version that build resolved
    // (`<namespace>.<name>` -> version): one package has one version across
    // the two graphs, as the lock records. `build_program_graph` marks the
    // sub-build as that graph: its members' `[dependencies]` are the build
    // programs' libraries, so the reading `host-module-in-dependencies` does
    // not apply to them.
    std::map<std::string, std::string> resolution_pins;
    bool build_program_graph = false;
    // THE VERSION GROUP OF THE BUILD THAT ASKED (SPEC-013 §7.5). Set on the
    // sub-build of a host tool whose package the platform's group names
    // (prepare/features.cpp): the group binds the tool's requests as it binds
    // the target's. `version_group_from` names it (`openkal-platform 0.32.4`)
    // and `version_group_ns` is the platform's namespace, empty for any.
    std::map<std::string, std::string> version_group;
    std::string version_group_from;
    std::string version_group_ns;
    // Where the build programs of this chain live: the host directory of the
    // build that started it. Empty = this build's own. A build programs' graph
    // whose libraries have build programs of their own builds them beside its
    // own group there, and not in a copy of the host workspace under its own
    // `target/` (mcpp#874).
    std::filesystem::path host_programs_root;
    // The build targets the machine doing it: a sub-build of build programs
    // or of a host tool. Neither `[build] target` nor the configured default
    // target applies, since both name the target of the build that asked.
    bool host_target = false;
    // The project whose `.mcpp/` holds the packages of its custom indices.
    // Empty = the project being built. The build programs' graph names the
    // build that asked, whose indices it shares and whose store already holds
    // what they installed.
    std::filesystem::path project_index_root;
    // The lock of the build that asked. A sub-build plans in a directory of its own (under
    // `target/.build-mcpp/host/`, or under the cache when the plan is described), whose lock
    // may not exist yet; the asking build's lock answers which commit a git branch was at, so
    // an offline plan of the build programs resolves what the project already resolved. Its
    // own lock, where it has one, wins.
    std::filesystem::path inherited_lock;
    // Nested source/tool builds inherit the consumer root's local development
    // OS. A dependency's own [xlings].subos is never consulted or propagated.
    std::shared_ptr<const mcpp::provider::runtime::RuntimeSelection>
        inherited_runtime_selection;
    std::shared_ptr<const mcpp::runtime::RuntimeBinding>
        inherited_runtime_binding;
    std::string target_triple;       // empty = host triple, fall through to [toolchain]
    // THE REQUEST, WHEN THE IDENTITY WAS GIVEN BY THE C LIBRARY (SPEC-016 §5): a
    // first pass found that the graph or the platform supplies a C library the
    // selected row does not name, and prepared again for the row that names it.
    // The report and the lock name this request; `target_triple` is the identity.
    std::optional<std::string> target_request;
    // --accel: the device backends and architectures this build targets, in
    // the wire form mcpp.pack.abi_tag reads. Overrides `[build] accel`, the
    // same relationship --target has with [toolchain].
    std::string accel;
    bool        force_static = false; // --static (or implied by musl target)
    // `mcpp pack --linkage` (SPEC-014 §1): the whole graph's dependency
    // linkage for this build, over `[build] dependency_linkage` and the
    // profile's. Empty: as the project states it.
    std::string dependency_linkage;
    // `mcpp pack --linkage` of a library (SPEC-014 §1.4): the root's (or the
    // selected member's) library target of this name is built in its shared
    // form. Empty: the kind the manifest states.
    std::string shared_target;
    std::string package_filter;      // -p <name>: only build this workspace member
    // The workspace members this plan builds, as written in `[workspace]
    // members` ("." is a rooted workspace's own package), all of one
    // configuration group (workspace design 2026-09-29 §15). Empty: the member
    // is selected from `package_filter` or the command's directory.
    std::vector<std::string> workspace_members;
    // Every member the COMMAND selected, across its configuration groups: the
    // request a fast-path record names. Empty: `workspace_members`.
    std::vector<std::string> workspace_request;
    // The test targets each member of `workspace_members` receives, by member
    // path: what `extraTargets` is for a plan of one member, for a plan of
    // several (`--configure-only`, `mcpp emit build-database`).
    std::map<std::string, std::vector<mcpp::manifest::Target>> member_targets;
    // --profile <name>. Empty = fall through to `[build] default-profile`, then
    // to `profile_fallback` below, whose own default is "dev". The comment here
    // said "release" for as long as `mcpp build --help` did, and neither had
    // been true since the global default moved (see resolve_profile_name and
    // tests/e2e/87_build_default_profile.sh).
    std::string profile;
    // What `resolve_profile_name` falls back to when neither the command line
    // nor `[build] default-profile` says. Empty = "dev", which is every
    // interactive command. `mcpp pack` sets "release": see resolve_profile_name.
    std::string profile_fallback;
    // The products leave this machine (`mcpp pack`): where they carry debug
    // information, a BMI is compared exactly, so that the lines an object
    // names are those of its sources (`bmi_cutoff`, SPEC-018).
    bool        distributes = false;
    std::string features;            // --features a,b,c (root package activation)
    bool        strict = false;      // --strict: schema warnings become errors
    std::string capabilities;        // --cap blas=openblas,lapack=mkl (provider pins)
    std::string cache_mode;          // --cache global|local|off ("" = unset)
    // Whether the caller intends to EXECUTE what it builds, which is what
    // decides the `when = "run"` tool tier. `mcpp run` and `mcpp test` set it;
    // `mcpp build`, `mcpp pack` and every internal sub-build do not.
    //
    // A SEPARATE FLAG FROM `includeDevDeps`, THOUGH `mcpp test` SETS BOTH.
    // One says which PACKAGES enter the graph, the other which TOOLS are
    // installed, and `mcpp run` needs the second without the first.
    bool        will_run = false;
    // ── The packaging pass, when this prepare is one (mcpp 2026.9.11.1+) ────
    //
    // `mcpp pack --format <name>` prepares TWICE, and these two fields are the
    // whole difference between the passes. The first sets neither: build
    // programs run, declare the formats they provide, and submit no dist
    // action because none was asked for. The second sets both, after the link
    // and after staging, so the claiming member submits an action whose input
    // is a directory that by then exists.
    //
    // NEITHER VALUE IS DERIVED HERE, AND THAT IS THE POINT. A member's stage
    // directory is a function of the package name, the version, the resolved
    // triple and the mode, and the resolved triple is not known until a
    // prepare has run. Computing it a second time before prepare -- from the
    // host triple, say -- is the shape where two derivations of one value agree
    // on every machine the author has. Both are read out of what the first pass
    // and `make_plan` already answered.
    std::string           pack_format;
    // `mcpp pack` of a library: the static libraries this build produces are
    // shipped, so no object of theirs carries LTO intermediate code, which is
    // tied to the exact compiler that wrote it (2026.10.5.2).
    bool                  no_lto_in_archives = false;
    // What a packaging pass knows of one packed member: where its tree is
    // staged, and what the staging resolved for the programs that act for it.
    struct PackStage {
        // The staged tree, absolute. Empty when staging was refused, which is
        // what makes `${mcpp.stage_dir}` refuse with `reason` attached rather
        // than expand to a directory that does not exist.
        std::filesystem::path dir;
        // WHY THERE IS NO STAGED TREE, when there is none and a format was
        // still requested. Empty otherwise.
        //
        // A dispatched format does not require the built-in bundling to have
        // succeeded -- see the note in `mcpp.pack.pipeline`. When it did not,
        // the reason travels here so `${mcpp.stage_dir}`'s refusal can name it
        // instead of saying only that the placeholder is unavailable. A member
        // author reading "this build is not packaging" for a build that
        // plainly is would be sent looking in the wrong place.
        std::string           reason;
        // #649 E5: the strip decision and the debug-symbol directory that
        // member's staging resolved, "1" or "0" and absolute. A member that
        // stages libraries of its own reads them through `mcpp::pack_strip()`
        // and `mcpp::pack_debug_symbols_dir()`, so `--no-strip` reaches its
        // files as it reaches the engine's.
        std::string           strip;
        std::filesystem::path debugSymbolsDir;
        // The compression the command or `[pack] compress` STATED, as
        // `--compress` spells it (`gzip`, `zstd:19`, `none`); empty when
        // nothing was stated. A format a package provides decides what its
        // container does with it (an okb compresses its images under `gzip`).
        std::string           compress;
    };
    // The packed members' stages, by qualified package name. One entry is what a
    // pack of one member sets, and then every program of the plan receives it,
    // as the plan's only package being packed. With several entries (`mcpp
    // pack` over several members, member selection design 2026-09-30, K1) a
    // program receives the stage of the member it acts for: its own when it is
    // a packed member, and otherwise the one packed member whose dependency
    // closure reaches it. A package that several packed members reach acts for
    // none of them, and receives no stage at all, which is what lets one run of
    // its program serve every member.
    std::map<std::string, PackStage> pack_stages;
    // ── Sources (mcpp#755) ──────────────────────────────────────────────────
    // `--managed-only` / `MCPP_MANAGED_ONLY=1`: refuse a build any of whose
    // sources is not the ecosystem's (custom, program or host), naming each.
    bool        managed_only = false;
    // THE TOOLCHAIN THE ROOT BUILD PROGRAM STATED, when this prepare is the
    // second pass of a project whose `[toolchain]` says `configure =
    // "build.mcpp"`: the `<key>=<value>` lines of its toolchain phase, and the
    // spec of the toolchain that ran it. Empty on every other prepare. Set by
    // `prepare_build` itself, never by a caller.
    std::vector<std::string> toolchain_statement;
    std::string              bootstrap_spec;
    // THE PLATFORM PACKAGE'S DIRECTORY, when this prepare is the second pass
    // of a build whose platform states a target base (`[platform] sysroot`):
    // the base is read before the graph exists, so the first pass fetched the
    // package and the second reads its `[platform]` from here at once
    // (SPEC-013 §7). Set by `prepare_build` itself, never by a caller.
    std::filesystem::path    platform_root;
    // THE RELEASES OF A PLATFORM SERIES THIS BUILD CANNOT USE (design
    // 2026-11-19 §21 A5, SPEC-013 §14): each release an earlier pass took and
    // the platform's version group refused, with the request that refused it.
    // The series is taken below them. Set by `prepare_build` itself, never by
    // a caller.
    std::vector<std::pair<std::string, std::string>> platform_series_skipped;
    // THE PLATFORM THIS PREPARE'S TARGET USES, stated by the caller: the
    // host graph's platform, given to the build programs' sub-build (SPEC-013
    // §6). Read as the flag tier; empty on every other prepare.
    std::string              platform_choice;
    // THE GRAPH OF A BUILD PROGRAM BUILDS ITS OWN PROGRAMS UNDER THE SAME
    // HOST PLATFORM (SPEC-013 §4.2, B1), where that platform states its C
    // library and C++ run-time in a prebuilt form. From sources, every level
    // would need the programs of the level above it. A tool on a system that
    // starts images itself is built so too (§6.1). Stated by the caller of
    // the sub-build and recorded in the graph's marker.
    bool                     programs_under_platform = false;
};

// ── git dependency helpers ──────────────────────────────────────────────────

// ── Tool tiers: which of a manifest's declared packages this verb needs ─────
//
// THE AXIS PACKAGE DEPENDENCIES HAVE HAD SINCE THE BEGINNING, AND TOOLS
// DID NOT.
//
// A board-support package names an emulator (needed to run) and a debug probe
// (needed to reach real hardware). Before this, declaring either installed
// both, for everyone, on every `mcpp build` — including a consumer who only
// wanted the library to compile. Packages have `[dependencies]`,
// `[build-dependencies]` and `[dev-dependencies]`; tools had one list.
//
// The tier is written on the ENTRY (`when = "run"`), not as a second table:
// `[xlings.workspace]` was made the one table on purpose, and the entry-level
// spelling is the one `[dependencies]` already uses for the same kind of
// refinement.
//
// `Dev` IS THE ONLY TIER THAT DOES NOT PROPAGATE. It means "when the package
// that declared it is itself being developed", so `isRoot` decides it. Every
// other tier reaches a consumer, which is the whole point of a board package
// knowing its own machine.
// Exported (unlike most of this file's helpers) because PrepareState, in the
// implementation partition `:state`, holds one and needs the type visible
// through `import mcpp.build.prepare;` -- a partition sees only what its
// imports export, module-linkage is not enough across that boundary.
export enum class ToolPurpose { Build, Run };

// The toolchain a host tool's package chose for itself, read the way its own
// build reads it (#710): the package's manifest with the root-position keys of
// the workspace that lists it (`inherit_workspace_root_position`), then its
// host row's `[target.<host>] toolchain`, then `[toolchain]`. nullopt when none
// names one. Exported for its unit test
// (tests/unit/test_workspace_inheritance.cpp).
export std::optional<std::string>
host_tool_declared_toolchain(const mcpp::manifest::Manifest& tool,
                             const std::filesystem::path& toolRoot,
                             std::string_view platform);

// The pure helpers the phases share, exported for tests/unit/test_prepare_helpers.cpp;
// their definitions and design notes are in src/build/prepare/config.cpp.
export std::vector<std::string> previous_release_words(std::string element, bool define);
export std::string_view define_name(std::string_view entry);
export std::vector<std::string> feature_request_tokens(std::string_view s);
export std::vector<std::string> parse_feature_request(std::string_view s);
export std::vector<std::string> feature_forward_request_tokens(std::string_view s);


// PrepareState (the state every phase reads and writes) and the phase
// declarations live in the implementation partition `:state` — see the
// file-header comment above for why this file imports no partition at all,
// interface or implementation, and therefore cannot name PrepareState here.
// prepare_build's own definition is driver.cpp; this is only its declaration,
// carrying the default arguments (they belong on exactly one declaration,
// and this is the one every caller sees).
export std::expected<BuildContext, std::string>
prepare_build(bool print_fingerprint, bool includeDevDeps = false,
              std::vector<mcpp::manifest::Target> extraTargets = {},
              BuildOverrides overrides = {});

// THE RESOLVED GRAPH, AND NOTHING AFTER IT (#932): the packages `prepare_build`
// reads -- the manifest and its workspace, the toolchain request, the graph's
// resolution -- with the same phases, and no toolchain resolved after the
// graph, no build program, no scan and no plan. For a question the declared
// data answers (`mcpp test --guide`), which a plan would answer minutes later.
export std::expected<std::vector<mcpp::modgraph::PackageRoot>, std::string>
resolve_graph(bool includeDevDeps, BuildOverrides overrides);

// ONE CONFIGURATION, PREPARED WITHOUT A BUILD (SPEC-013 §9): what `mcpp self
// env --target` reports and what `mcpp toolchain install --target` fetches --
// the toolchain, the platform package, the packages it adds and the tools it
// builds for this machine -- so a later build of that target works offline.
// Inside a project the project's own configuration is prepared (its
// `[target.<selector>]` tables apply); elsewhere an empty program in the
// home's cache stands for one. Nothing is compiled but the tools.
export std::expected<BuildContext, std::string>
prepare_configuration(std::string_view targetTriple, PrepareIntent intent = PrepareIntent::Configure);

// THE PLATFORM A TARGET SELECTS, ASKED WITHOUT PREPARING IT (SPEC-015 §1): the
// selection the first phase makes -- `--platform`, the target's environment
// variable, the project's `[target.<selector>]` tables, this machine's
// configuration, the target table's column -- put to one target, so the
// members of a target set can be checked to select one platform before any
// of them is planned. "" when no platform is selected.
export std::expected<std::string, std::string>
platform_selection_for(const mcpp::toolchain::triple::Triple& target,
                       const BuildOverrides& overrides);

// The PlanNotes a failed call recorded before the phase that failed it.
//
// On success, `prepare_build` copies `PrepareState::planNotes` into
// `BuildContext::planNotes` (phase13_finish) — but on failure it returns only
// `r.error()`, a plain string, and the `PrepareState` that held the notes is a
// local of `prepare_build` and is gone the moment it returns. A note recorded
// by an earlier phase (`MCPP_BUILD_DATABASE_PROGRAM_FAILED`, say) was
// therefore lost on every failure of a later phase, not only the one that
// motivated this (design 2026-09-27 §4.2, mcpp#724 side finding A, fix item
// 2): under `emit build-database`'s `PrepareIntent::Describe`, a member the caller could
// otherwise describe the ordinary way (R5.2) instead reported nothing but the
// later phase's own message.
//
// Same per-run-sink discipline as `mcpp::build::refusal` (refusal.cppm), and
// for the same reason: widening `prepare_build`'s return type would touch
// every caller of `.error()` to carry something only the failure path of one
// caller (`emit`) reads. Written immediately before prepare_build's own
// failing return, from the state that failure saw; read by the caller that
// turns that failure into diagnostics. `take` reads and clears, so neither a
// later failure of the SAME call nor a later, unrelated call inherits a stale
// set of notes.
export std::vector<PlanNote> take_notes_on_failure();

// After a drive of `ctx`'s plan succeeded: the global cache receives the
// dependencies that the drive compiled because no entry served them. Called by
// every command that builds a plan (`build`, `test`, `pack`); a pack once left
// the cache unfilled, so the next build of another configuration compiled the
// same dependencies again (pack drive and selection design 2026-10-01, A4).
// prepare_build records no such dependency under `--cache=local|off`; the mode
// is checked here as well, so the write side states its own condition.
export void populate_dependency_cache(BuildContext& ctx);
// Places the products of a build that succeeded (mcpp.build.products) and says
// why when it cannot: for a build another command drives (`mcpp pack`), which
// writes no record of its own.
export bool place_products(const BuildContext& ctx);

} // namespace mcpp::build

// THE LEGS OF ONE COMMAND, PLANNED AND BUILT (SPEC-015 §3; legs.cpp).
//
// A command over several targets acts once per target; each is a LEG. The
// legs of a command are planned one after another and then built at the same
// time, as the configuration groups of a workspace are (workspace design
// 2026-09-29 §15), and by the same machinery:
//
//   PLANNING IS SERIAL. `prepare_build` resolves dependencies, may write
//   `mcpp.lock` (SPEC-011 §4 writes it optimistically and refuses a second
//   writer), runs build programs and narrates what it resolves. One leg at a
//   time keeps the lock file one writer's, the narration readable, and the
//   build directories' locks taken in one order -- the legs' order, which is
//   the target table's -- so two commands over overlapping legs cannot each
//   hold the lock the other waits for.
//
//   BUILDING IS CONCURRENT ACROSS BUILD DIRECTORIES. Each leg's plan names its
//   own directory (`target/<triple>/<fingerprint>`); the builds run on one
//   thread per directory, each with a static share of the jobs one build
//   would use, and one `Finished` follows them all. Two legs that resolve to
//   one directory (one target spelled two ways) are built one after the other
//   in it, since one ninja owns a directory.
//
// A LEG THAT CAME FROM A SET MAY BE LEFT OUT. A target set names the target
// table's rows of a system; whether the platform those rows select serves each
// of them is a fact of the platform package, which is read when the leg is
// planned. A member the platform does not serve is left out and reported; a
// target named on its own is refused, as it always was.
export namespace mcpp::build::legs {

// One leg to plan: the overrides `prepare_build` takes for it
// (`target_triple` is the leg), and what the command plans besides the
// package's own targets.
struct Spec {
    BuildOverrides                       overrides;
    bool                                 includeDevDeps = false;
    std::vector<mcpp::manifest::Target>  extraTargets;
    // The set the leg is a member of; empty for a target named on its own.
    std::string                          fromSet;
};

struct Planned {
    std::string  triple;    // as the leg was requested
    std::string  fromSet;
    BuildContext ctx;
};

struct Plan {
    std::vector<Planned>     legs;
    // Members of a set the selected platform does not serve: "<triple>: <why>".
    std::vector<std::string> leftOut;
};

// Plans every leg, in order; the first leg that cannot be planned ends it,
// its error naming the leg (a leg of the host, unnamed, is not prefixed).
std::expected<Plan, std::string> plan(std::vector<Spec> specs, bool printFingerprint = false);

// Builds the contexts concurrently across their build directories, each with
// `buildOne`, which returns the exit status of its build. One context is
// built on the calling thread with nothing changed. Returns each context's
// status, in order; the deferred `Finished` is stated when every one is 0.
std::vector<int> build(std::span<BuildContext* const> contexts,
                       const std::function<int(BuildContext&)>& buildOne);

// Runs `work(i)` for every index, concurrently across distinct directories
// and one after another within a directory; returns each status, in order.
// The primitive `build` is made of, for a command whose leg is more than one
// build (`mcpp test`: the package's programs, then its tests).
std::vector<int> run_by_directory(std::span<const std::filesystem::path> directories,
                                  const std::function<int(std::size_t)>& work);

// Gives each build plan a static share of the jobs one build would use, for
// `n` directories built at the same time.
void share_jobs(BuildContext& ctx, std::size_t n);

// The first non-zero status, or 0.
int first_failure(std::span<const int> statuses);

// The legs' order: native architecture first, the rest as they were.
std::vector<std::string> native_first(std::span<const std::string> triples);

} // namespace mcpp::build::legs
