// mcpp.build.directives — the ONE definition of what a `build.mcpp` directive is.
//
// WHY THIS MODULE EXISTS
//
// A directive used to be defined in nine places: the Directives struct field,
// parse_line's dispatch, write_cache's emit, read_cache's parse, apply's fold
// into the manifest, cache_fresh's declared-output check, prepare.cppm's
// DirectiveMark field, markDirectiveTail, and foldDirectiveTailIntoPrivateBuild
// — plus the bundled `mcpp` module's typed wrapper. prepare.cppm's own comment
// admitted the split was still incomplete ("Link/source/fingerprint residues
// stay at the call sites"). That is the "same decision derived in N places"
// shape this codebase has paid for repeatedly (#233/#240/#242/#344): it does
// not fail when you add the directive, it fails later, somewhere else.
//
// Here a directive is ONE row in kTable. Parsing, cache serialization, cache
// deserialization, application to the manifest, the declared-output contract,
// and the private-scope fold are all driven off that row.
//
// WHY IT IS A SEPARATE MODULE RATHER THAN MORE OF build_program.cppm
//
// Not taste — a miscompile. build_program.cppm's anonymous namespace corrupts
// its own neighbours under clang 22 + C++20 modules + -O2: PR#332 established
// that an UNUSED helper added there was enough to break `contract_env`, and
// PR#334 reproduced it. mcpp.build.hostprogram was split out for exactly this
// reason and says so in its header. The rule is "stop growing that namespace",
// so the table lives here.
//
// SCOPE IS A REQUIRED FIELD, ON PURPOSE
//
// Every row must state its Scope. `include-dir` being PackagePrivate is not a
// style choice — it is the supply-chain rule that a build-time program must
// not silently widen a package's public interface (Cargo discipline). Making
// Scope a field means the next directive cannot be added without someone
// answering that question.
//
// See .agents/docs/2026-08-30-build-mcpp-extensibility-architecture.md §4 (S5).

export module mcpp.build.directives;

import std;
import mcpp.build.program_protocol;
import mcpp.manifest;
import mcpp.source_kind;
import mcpp.toolchain.dialect;

export namespace mcpp::build::directives {

// ── Protocol terms ─────────────────────────────────────────────────────────
//
// The protocol version, the cache epoch and the run bound have moved to
// `mcpp.build.program_protocol`. They are the terms both sides agree on BEFORE
// any directive is exchanged, they have consumers that need nothing else from
// this file (hostprogram stamps the version; build_program applies the bound),
// and keeping them here meant importing the whole directive table to ask one
// number.
//
// Re-exported under the old names so existing readers (`dirs::kCacheEpoch` in
// build_program.cppm, `dirs::kProtocolVersion` in the tests) keep working —
// this is one contract seen through two namespaces, not two contracts.
using mcpp::build::program_protocol::kProtocolVersion;
using mcpp::build::program_protocol::kCacheEpoch;
using mcpp::build::program_protocol::kDefaultRunTimeoutSecs;
using mcpp::build::program_protocol::env_timeout_override;
using mcpp::build::program_protocol::run_timeout;
using mcpp::build::program_protocol::run_timeout_for;

// ── The table ──────────────────────────────────────────────────────────────

// Where a directive's value accumulates. One slot may be fed by several wire
// names (link-lib and link-search both produce link flags).
enum class Slot : std::size_t {
    // How to EXECUTE the artifact. Its own slot, not a corner of LdFlags: it
    // is neither a compile input nor a link input, and putting it in LdFlags
    // would put an emulator's argv on the linker command line.
    Runner,
    // A NAMED WAY OF REACHING THE ARTEFACT. ONE SLOT, ANY NUMBER OF NAMES.
    //
    // `Runner` above is the default — how the artefact is EXECUTED. Writing it
    // to a device, watching what it prints, starting a debug server, deploying
    // it, serving it: all the same shape, an argv the PACKAGE supplies, and the
    // only thing that distinguishes them is a name.
    //
    // THE NAME IS DATA. An earlier version gave `flash`, `monitor` and
    // `debug` their own slots — which put EMBEDDED vocabulary in the engine,
    // so a web package could not add `serve` nor a cluster package `submit`
    // without an engine release. The value here is `<name>:<token>`, one token
    // per line as argv requires, and the engine never learns a name.
    NamedRunner,
    // Marks a named runner as having no natural end (`<name>`). Declared rather
    // than derived: `openocd -c "program … exit"` terminates and
    // `openocd -c "init"` does not, spelled alike up to the argument the
    // package chose, and deriving it from a name would work only for names the
    // engine knows.
    RunnerLongLived,
    // Not an argv: a package stating that this target's device admits one user
    // at a time. See `BuildConfig::runExclusive`.
    RunExclusive,
    CxxFlags,
    CFlags,
    LdFlags,
    Defines,
    Generated,
    Sources,
    IncludeDirs,
    IncludeDirsAfter,
    RerunFiles,
    RerunEnv,
    // #359: an input that is a SET of files rather than one file. The
    // fingerprint is the sorted list of matching relative paths — never their
    // contents, sizes or timestamps. A program that globs (`proto/**/*.proto`)
    // otherwise cannot express "re-run me when a file appears", because no
    // declared file's hash changes and the new file is silently never built.
    RerunGlobs,
    // Build-graph nodes (`mcpp:action=`). The value is a JSON payload rather
    // than a scalar: an action has six fields, and a flat `key=value` line
    // cannot carry them. The bundled `mcpp` module owns the encoding, which
    // is exactly why the typed API is the only surface that grows (S4).
    Actions,
    // A sentence for the USER. Not a build input at all — see Scope::Advisory
    // for why this could not be folded into any existing slot.
    Warnings,
    // A CLAIM ABOUT THE MACHINE, OR ABOUT WHAT THIS PACKAGE NEEDS OF IT.
    //
    // `fact` carries `<name>=<version>`: something the program established
    // about the machine, by whatever means the package owns (a driver's
    // version, read from the driver's own library). `floor` carries
    // `<name> >= <version>`: what the package needs of that quantity. The
    // engine compares the two before anything is compiled and refuses with
    // both values when the floor is unmet (`version-floor-unmet`); a floor
    // nobody stated a fact for is silent. Neither string means anything to
    // this file -- the name is data flowing through -- which is what keeps
    // vendor knowledge in the package that has it and out of the engine.
    Facts,
    Floors,
    // A DISTRIBUTION FORMAT THIS PACKAGE PROVIDES (`mcpp:pack-format=`).
    //
    // `mcpp pack --format <name>` resolves `<name>` through the graph the same
    // way `--target` reaches a triple: the engine holds the DISPATCH and no
    // format. The value is a bare name and means nothing to this file, which is
    // what keeps dpkg's control fields, WiX's schema and Apple's notarisation
    // out of an engine whose release would otherwise be coupled to theirs.
    //
    // COLLECTED FROM A BUILD THAT ASKED FOR NOTHING, which is why it is a slot
    // and not a side effect of the request. `mcpp pack --format bogus` names
    // what is available and `--help` says "plus any format the resolved graph
    // provides"; both read this set on a pass where `MCPP_PACK_FORMAT` is
    // empty. See `mcpp::provides_pack_format` for the author-facing half of the
    // same rule -- declare unconditionally, submit conditionally.
    PackFormats,
    // A NAMED EXECUTABLE'S PE SUBSYSTEM AND ENTRY (#618), as `<target>:<value>`.
    // Two slots rather than one parsed pair, because each is a field of
    // `manifest::Target` with its own set of accepted values.
    WindowsSubsystem,
    WindowsEntry,
    // A FILE THIS PROGRAM PRODUCED OR SELECTED, PLACED BESIDE THE ARTIFACT
    // (#622 A4), as `<from>\t<to>`. The build-program form of `[runtime]
    // deploy` (#615): `from` may be an action's own absolute declared output,
    // which the manifest key can never name because it refuses an absolute
    // path. One slot, not two, because `Transform::PathThenText` resolves `from`
    // against the package root at parse time and stores the pair together --
    // splitting it into two slots would let a build with N deploy directives
    // pair them up wrong the moment N > 1.
    Deploy,
    // A LAUNCH-TIME SEARCH DIRECTORY, THE BUILD-PROGRAM FORM OF
    // `runtime_search_dirs` (docs/04 §2.11). A dependency that brings a
    // prebuilt shared library (a vcpkg prefix's `bin/`, a Qt SDK's `bin/`, a
    // directory a `prepare` action populates) knows where it lives only at
    // build-program time, and the manifest key is a fixed TOML array.
    // `Transform::AbsPath`: relative resolves against the package root, like
    // `include-dir`. Feeds `LinkIntent::runtimeSearchDirs` DIRECTLY --
    // `runtime_search_dirs`' own field, not the retiring `[runtime]
    // library_dirs` / `RuntimeConfig::libraryDirs` (docs/04 §2.11 keeps that
    // one "for one compatibility train" and gains no directive of its own) --
    // so every reader of `runtimeSearchDirs` (the plan merge, RUNPATH/rpath on
    // ELF and Mach-O, `mcpp run`'s loader path, `mcpp pack`'s closure search)
    // sees a directive-declared directory through the one merge that already
    // exists for the manifest key (`resolve_runtime_contract`, plan.cppm), no
    // second path to keep in sync. The directory need not exist when the
    // program runs: a `prepare` action may populate it later, at build time.
    RuntimeSearchDir,
    // A STRUCTURED DIAGNOSTIC (#734 E11), as `<severity>\t<message>\t<impact>\t<hint>`.
    // The engine renders it through its own diagnostics model, so a plugin's
    // message has the engine's form (impact and hint lines, the JSON record,
    // `--strict` for a degradation) and is replayed on a cache hit as a
    // warning is.
    Diagnostics,
    // mcpp#755, protocol 15: SOURCES. A plugin's tool decision
    // (`<subject>\t<from>\t<value>\t<file>\t<line>`), a payload a build
    // program asks to have installed (`<ns>:<name>`), and the root build
    // program's statement of the build toolchain (`<key>=<value>`, one line
    // per key, read only in the toolchain phase). None reaches a compile or
    // link line; prepare reads each after the run.
    ToolDecisions,
    XpkgRequests,
    ToolchainStatement,
    // Protocol 16 (design 2026-10-26 §24.3): the symbol an image of this
    // board is entered at, stated by the package that faces the image's
    // starter. Not an ldflag: the engine renders it per linker and refuses
    // two statements that disagree, which a flag would make two `-e` words.
    LinkStart,
    LinkDriver,
    LinkInputs,
    ArtifactNames,
    Seal,
    RunHost,
    // Protocol 19 (design 2026-11-15 N30): the program of the package being
    // packed that a provider of a pack format assembles its distributable
    // from. `mcpp pack --pkg-format <format>` with no program named packs the
    // one the format's provider stated. A name, carried and compared with the
    // packed member's programs at pack time: the provider is a dependency and
    // names a program of the package that depends on it.
    PackPrograms,
    // Protocol 19 (design 2026-11-15 R2): one runner, default or named, as the
    // table it is in data -- `cmd`, `host`, `hosts`, `requires`, `enabled`,
    // `longlived`, `exclusive`, `not_run_exit` -- in one JSON payload (`mcpp::runner_spec`).
    RunnerSpecs,
    // Protocol 20 (design 2026-11-19 §8.4): `<package>\t<tool>` for each tool
    // `mcpp::dep_bin` was asked for that no edge and no feature declares. The
    // program received "" and goes on; the engine says which line declares it.
    UndeclaredTools,
    // Protocol 21 (design 2026-11-21, build programs' inputs §3.7):
    // `<id>\t<question>\t<spellings>` for each deprecated reading a typed
    // reader applied -- a name whose variable several dependencies answer,
    // answered by the first (`ambiguous-contract-name`). The engine warns by
    // the registry's row, on a replay too.
    DeprecatedReadings,
    // Protocol 22 (design 2026-11-27 §3.12.2 two): a package another build
    // system installed, declared by its CPS description (`mcpp::cps_package`),
    // one JSON payload. The engine reads it into the slots above before
    // anything is applied (mcpp.build.cps_package), and the record holds what
    // it was read into, never the declaration.
    CpsPackages,
    // Protocol 23 (design 2026-12-28 §2.9): one more directory the package's
    // products are placed in when a build has succeeded.
    ProductPlaces,
    // Protocol 24 (design 2026-12-30, CPS and modules): a module unit of a
    // prebuilt library, and one word of one source's own C++ command,
    // as `<path>\t<word>` -- the build-program form of an entry of `[build]
    // flags`, for a file whose path only the program knows.
    PrebuiltInterfaces,
    SourceCxxFlags,
    Count
};
inline constexpr std::size_t kSlotCount = static_cast<std::size_t>(Slot::Count);

// THERE IS DELIBERATELY NO LIST OF ACTION NAMES HERE.
//
// An earlier version carried `kDeviceSlots`, `device_slot_name()` and a
// `Semantics` function switching on four hardcoded values. Every one of them
// was a place the engine decided which domains were expressible. What replaced
// them is a map keyed by whatever a package wrote, and a `longLived` flag the
// package sets — so `flash`, `serve`, `submit` and `logcat` are the same kind
// of thing to this file, which is to say: nothing it knows about.

// Who sees the value. The field that must be answered for every new directive.
enum class Scope {
    PackagePrivate,  // only this package's own TUs — never propagated to consumers
    LinkGlobal,      // reaches the final link of whatever consumes this package
    // Reaches how the consumer RUNS the artifact. Parallel to LinkGlobal in
    // propagation and deliberately NOT the same value: the two have different
    // conflict rules. Link flags from two dependencies concatenate and that is
    // correct; two runners cannot, so this scope carries an exactly-one-
    // provider check that LinkGlobal must not inherit.
    RunGlobal,
    SourceSet,       // joins the compile set
    RerunKey,        // not a build input at all; only feeds the re-run key
    GraphNode,       // declares an edge in the build graph; see manifest::BuildAction
    // REACHES THE USER RATHER THAN THE BUILD, AND THAT IS WHY IT IS A
    // SEVENTH VALUE RATHER THAN A REUSED ONE.
    //
    // Every other scope answers "which part of the build sees this". An
    // advisory is seen by nobody in the build: it changes no compile line, no
    // link line and no source set, and `apply` therefore does not read its
    // slot. Spelling it `PackagePrivate` would have been the cheap move and
    // would have said something false — that it reaches this package's own
    // translation units.
    //
    // `RerunKey` is the closest existing value (also "not a build input"), and
    // it is still wrong: a re-run key feeds a MACHINE decision, an advisory
    // feeds a person.
    Advisory,
    // A statement the engine COMPARES at prepare time. It reaches no compile
    // line, no link line, no source set and no person directly; the verdict
    // of the comparison does. Persisted, so a cached run replays the claim --
    // right for a floor, and the reason a program stating a FACT about the
    // machine must also declare what would change it (`rerun_if_changed` on
    // the file the fact was read from), or the fact outlives the machine.
    Claim,
    // REACHES THE LINK OF ONE TARGET OF THIS PACKAGE, NAMED IN THE VALUE.
    //
    // Not `LinkGlobal`, which reaches every consumer's link, and not
    // `PackagePrivate`, which reaches this package's translation units and no
    // link at all. A subsystem is a property of one executable: applied to a
    // consumer, a test binary or a second executable of the same package, it is
    // the defect #618 reports against `[build] ldflags`.
    TargetLink,
    // EXPANDED, NEVER APPLIED. A declaration the engine reads into the
    // directives of the other scopes before anything is applied, so it reaches
    // the build exactly as those directives do; its slot is empty by the time
    // `apply` and the record see the program's output.
    Declaration,
};

// How the raw wire value is normalized before it is stored. Applied ONCE, at
// parse time, so the cache holds the already-spelled form (safe: the cache key
// hashes the compiler identity, so a dialect switch invalidates the entry
// before any old spelling could be replayed under a new dialect).
enum class Transform {
    Verbatim,
    LibFlag,        // dialect lib_flag_for  (-lfoo | foo.lib)
    LibSearchPath,  // dialect libSearchPrefix + absolute path
    DefinePrefix,   // dialect definePrefix + value
    AbsPath,        // absolute, lexically normal
    LinkerScript,   // "-T <absolute path>" — freestanding link layout
    // `<path>\t<text>`: a deploy's `<from>\t<to>` (#622 A4), one source's flag.
    // The path, `from`, is resolved against the package root
    // exactly as AbsPath does -- absolute stays absolute, relative resolves --
    // and `to` is left verbatim, because it is relative to an executable this
    // package has not seen and `deploy_path_problem` (not this table) is what
    // checks its shape. TAB rather than `:` (the `windows-subsystem` pair
    // separator): an absolute `from` is a Windows path on that platform, and
    // `C:\...` contains a colon.
    PathThenText,
};

struct Def {
    std::string_view wire;       // the `mcpp:<wire>=` name
    std::string_view tag;        // cache-record tag; empty = not persisted as a directive
    Slot             slot;
    Scope            scope;
    Transform        transform;
    // Declared-output contract: the value names a file that MUST exist after
    // the program ran, and whose disappearance invalidates the cache.
    bool             mustExistAfterRun;
    // The diagnostic when it does not, as "build.mcpp <prefix> '<path>'
    // <suffix>". Two fields rather than one generic sentence because the two
    // output-shaped directives mean genuinely different things — `generated=`
    // says "I WROTE this", `source=` says "I SELECTED this pre-existing file"
    // — and a user debugging one needs to be told which contract they broke.
    // Required (non-empty) whenever mustExistAfterRun is set.
    std::string_view missingPrefix;
    std::string_view missingSuffix;
    int              sinceProtocol;
};

inline constexpr std::array<Def, 45> kTable{{
    //  wire                    tag                  slot                    scope                  transform                must   missingPrefix                 missingSuffix                                    since
    {"cxxflag",             "cxxflag",           Slot::CxxFlags,         Scope::PackagePrivate, Transform::Verbatim,      false, "",                           "",                                              1},
    {"cflag",               "cflag",             Slot::CFlags,           Scope::PackagePrivate, Transform::Verbatim,      false, "",                           "",                                              1},
    {"link-lib",            "ldflag",            Slot::LdFlags,          Scope::LinkGlobal,     Transform::LibFlag,       false, "",                           "",                                              1},
    {"link-search",         "ldflag",            Slot::LdFlags,          Scope::LinkGlobal,     Transform::LibSearchPath, false, "",                           "",                                              1},
    {"cfg",                 "define",            Slot::Defines,          Scope::PackagePrivate, Transform::DefinePrefix,  false, "",                           "",                                              1},
    {"generated",           "generated",         Slot::Generated,        Scope::SourceSet,      Transform::Verbatim,      true,  "declared generated source",  "but it does not exist after the run",           1},
    {"source",              "source",            Slot::Sources,          Scope::SourceSet,      Transform::Verbatim,      true,  "selected source",            "(mcpp:source=) but no such file exists",         1},
    // LinkGlobal, and that is the whole reason this row exists.
    //
    // A board-support package is the one thing that knows a board's memory
    // layout, and a linker script is how that layout is expressed. Every other
    // way of getting one onto the link line is package-private (`cxxflag`) or
    // cannot express the flag at all (`link-lib` emits `-l`, `link-search`
    // emits `-L`), so before this row a BSP could supply the C library and the
    // startup code and still not supply the layout — leaving the one thing a
    // user cannot write for themselves as the one thing they had to.
    //
    // The supply-chain rule the PackagePrivate rows enforce is not weakened:
    // this widens the LINK, which `link-lib`/`link-search` already do, and not
    // the public compile interface.
    //
    // Single-valued in practice — two scripts on one line is an lld error, and
    // that error names both, which is a better diagnostic than anything a
    // conflict check here would produce.
    // `mustExistAfterRun` is FALSE, and not by oversight. That contract
    // assumes the directive's value IS a path (`generated=`, `source=`), and
    // this one's transformed value is `-T <path>` — so the check would test
    // the wrong string and reject a script that is right there. Special-casing
    // the contract for one row would cost more than it buys: lld's own error
    // is already exact ("cannot find linker script <path>"), which is the
    // condition the contract exists to make legible.
    // One argv TOKEN per line, in emission order.
    //
    // argv is an ordered list and a directive is one line = one value, so the
    // list is built by repetition. The alternative — a JSON array, as `action`
    // uses — would introduce an escaping contract for a payload that never
    // nests, and `action` pays that cost only because it has six fields.
    //
    // Verbatim: a runner token is not a path to normalize (it may be `-bios`),
    // and the producer already resolved the emulator absolutely, because a
    // bare name resolves through PATH to a shim that dispatches against its
    // OWNER home — measured in CI as `xlings: '…' is not installed` from a job
    // where the same name had answered `--version` two steps earlier.
    {"runner",              "runner",            Slot::Runner,           Scope::RunGlobal,      Transform::Verbatim,      false, "",                           "",                                              4},
    {"runner-named",        "runner-named",      Slot::NamedRunner,      Scope::RunGlobal,      Transform::Verbatim,      false, "",                           "",                                              6},
    {"runner-longlived",    "runner-longlived",  Slot::RunnerLongLived,  Scope::RunGlobal,      Transform::Verbatim,      false, "",                           "",                                              6},
    {"run-exclusive",    "run-exclusive",  Slot::RunExclusive,  Scope::RunGlobal,      Transform::Verbatim,      false, "",                           "",                                              6},
    {"link-script",         "ldflag",            Slot::LdFlags,          Scope::LinkGlobal,     Transform::LinkerScript,  false, "",                           "",                                              3},
    // THE OUTLET THE LINK FAMILY WAS MISSING (v8).
    //
    // `link-lib`, `link-search` and `link-script` each name one KIND of thing.
    // A flag the program COMPUTED belongs to none of them: a generated version
    // script (`-Wl,--version-script=`), `-Wl,--wrap=malloc` for a runtime that
    // takes over a C-library symbol, `-Wl,--exclude-libs,ALL` so a statically
    // absorbed third party does not become part of this package's ABI.
    //
    // Scope::LinkGlobal, AND THAT IS THE CORRECTION OF AN EARLIER DESIGN.
    // The design doc first ruled it PackagePrivate by analogy with
    // `include-dir`. The analogy is false. `include-dir` is private because a
    // compile interface has a declarative public counterpart
    // (`[build] include_dirs`) and a build-time program must not widen it
    // behind the manifest's back. Link flags have no such split: the
    // declarative `[build] ldflags` ALREADY propagates to consumers, and
    // `linkUsage.ldflags` is a copy of `buildConfig.ldflags`. A private link
    // flag is not a policy this engine can express today, and making the
    // computed form behave differently from its declarative twin would be the
    // inconsistency, not the safeguard.
    //
    // The consequence is stated rather than hidden: a dependency emitting
    // `-Wl,--version-script=` puts it on the consumer's link too. That hazard
    // is not new -- a dependency writing the same flag in `[build] ldflags`
    // has always done this -- so this row widens who can compute the value,
    // not what the value can reach.
    //
    // Verbatim: the engine does not parse linker flags. `-Wl,` forms, `-z`
    // pairs and vendor spellings are the linker's vocabulary, not this table's.
    {"link-flag",           "ldflag",            Slot::LdFlags,          Scope::LinkGlobal,     Transform::Verbatim,      false, "",                           "",                                              8},
    {"include-dir",         "include-dir",       Slot::IncludeDirs,      Scope::PackagePrivate, Transform::AbsPath,       false, "",                           "",                                              1},
    {"include-dir-after",   "include-dir-after", Slot::IncludeDirsAfter, Scope::PackagePrivate, Transform::AbsPath,       false, "",                           "",                                              1},
    {"rerun-if-changed",    "",                  Slot::RerunFiles,       Scope::RerunKey,       Transform::Verbatim,      false, "",                           "",                                              1},
    {"rerun-if-env-changed","",                  Slot::RerunEnv,         Scope::RerunKey,       Transform::Verbatim,      false, "",                           "",                                              1},
    {"rerun-if-changed-glob","",                 Slot::RerunGlobs,       Scope::RerunKey,       Transform::Verbatim,      false, "",                           "",                                              2},
    // THE ONE THING A BUILD PROGRAM COULD NOT DO BEFORE: SUCCEED AND STILL
    // SAY SOMETHING.
    //
    // mcpp captures a build program and prints what it captured only on a
    // NON-ZERO exit. So a program that finished its job but found something
    // the user needs to know had no channel: a `std::cerr` note printed
    // nothing on exactly the builds that needed it, which is worse than no
    // note at all because it looks like a fix. Failing instead is not an
    // option either — the build succeeded.
    //
    // The motivating case: a manifest's `[xlings] deps` is a DECLARATION, not
    // an install trigger, so on a machine that has not installed the emulator
    // `xpkg_dir` returns empty and the program configures no runner. Correct,
    // silent, and indistinguishable to the user from a package that forgot.
    //
    // `tag` IS NON-EMPTY, AND THAT IS LOAD-BEARING. A build program's
    // result is cached and a hit does not re-run it, so an advisory that lived
    // only on the run path would appear once and never again — the same
    // failure shape as the note that was deleted, arrived at from the other
    // side. A non-empty tag puts it in the cache record, and `serialize` /
    // `accept_cache_record` are table-driven, so the replay costs nothing.
    //
    // kCacheEpoch is deliberately NOT bumped for this row. Entries written
    // before it carry no `d warning` line, and the programs that wrote them
    // could not emit one — so replaying them yields exactly what the program
    // said, and the entry is still correct. Bumping would re-run every build
    // program in every project on upgrade and buy nothing. The reverse
    // direction is already safe: an older engine reading a newer entry hits
    // the unknown-tag path and discards the whole record.
    {"warning",             "warning",           Slot::Warnings,         Scope::Advisory,       Transform::Verbatim,      false, "", "", 5},
    {"diagnostic",          "diagnostic",        Slot::Diagnostics,      Scope::Advisory,       Transform::Verbatim,      false, "", "", 14},
    {"undeclared-tool",     "undeclared-tool",   Slot::UndeclaredTools,  Scope::Advisory,       Transform::Verbatim,      false, "", "", 20},
    {"deprecated",          "deprecated",        Slot::DeprecatedReadings, Scope::Advisory,     Transform::Verbatim,      false, "", "", 21},
    // A package installed by another build system, by its CPS description
    // (protocol 22, design 2026-11-27 §3.12.2 two). No tag: it is expanded
    // into `include-dir`, `cflag`, `cxxflag`, `link-flag`,
    // `runtime-search-dir` and `rerun-if-changed` lines before the record is
    // written, and those are what a replay applies.
    {"cps-package",         "",                  Slot::CpsPackages,      Scope::Declaration,    Transform::Verbatim,      false, "", "", 22},
    {"action",              "action",            Slot::Actions,          Scope::GraphNode,      Transform::Verbatim,      false, "",                           "",                                              1},
    // The probe channel: a rule package measures, the engine compares. See
    // Slot::Facts for the shape of each value.
    {"fact",                "fact",              Slot::Facts,            Scope::Claim,          Transform::Verbatim,      false, "",                           "",                                              7},
    {"floor",               "floor",             Slot::Floors,           Scope::Claim,          Transform::Verbatim,      false, "",                           "",                                              7},
    // `tag` IS NON-EMPTY FOR THE REASON `warning`'S IS, AND IT MATTERS MORE
    // HERE. A build program's result is cached and a hit does not re-run it, so
    // a declaration that lived only on the run path would be present on the
    // first build of a project and absent on every later one -- and the pass
    // that reads it is `mcpp pack`, which is never the first build. The set
    // would then be empty exactly when a user asks for a format, and the
    // refusal would name nothing.
    //
    // kCacheEpoch is NOT bumped. An entry written before this row carries no
    // `d pack-format` line, and the program that wrote it could not emit one,
    // so replaying it yields what that program said. An older engine reading a
    // newer entry already discards the whole record through the unknown-tag
    // path.
    {"pack-format",         "pack-format",       Slot::PackFormats,      Scope::Claim,          Transform::Verbatim,      false, "",                           "",                                              9},
    // v19 (N30). Collected on every pass, as `pack-format` is and for its
    // reason: program selection reads it from the build that precedes the
    // packaging pass.
    {"pack-program",        "pack-program",      Slot::PackPrograms,     Scope::Claim,          Transform::Verbatim,      false, "",                           "",                                              19},
    {"runner-spec",         "runner-spec",       Slot::RunnerSpecs,      Scope::RunGlobal,      Transform::Verbatim,      false, "",                           "",                                              19},
    // v10 (#618). The value names a target, and `target_directive_error`
    // refuses a name this package does not declare as an executable before
    // anything is applied. Persisted like every row but the re-run keys, so a
    // cached run applies what the program said.
    {"windows-subsystem",   "windows-subsystem", Slot::WindowsSubsystem, Scope::TargetLink,     Transform::Verbatim,      false, "",                           "",                                              10},
    {"windows-entry",       "windows-entry",     Slot::WindowsEntry,     Scope::TargetLink,     Transform::Verbatim,      false, "",                           "",                                              10},
    // v11 (#622 A4). Scope::LinkGlobal because this joins `LinkIntent`, the
    // same struct `link-lib`/`link-search`/`link-script`/`link-flag` feed, and
    // is merged into a CONSUMER's `bin/` by `resolve_runtime_contract` exactly
    // as the manifest key `[runtime] deploy` already is -- it is that field,
    // reached from a build program instead of TOML. `mustExistAfterRun` is
    // FALSE: `from` routinely names an action's output, and the action has not
    // run yet when build.mcpp exits -- it is a ninja edge scheduled after this
    // process, not a side effect of it. `deploy_directive_error` is the `to`
    // check the manifest reader also runs (`deploy_path_problem`), checked
    // before `apply` on both the run path and the cache-hit path, so a cached
    // replay refuses exactly what a fresh run would.
    {"deploy",              "deploy",            Slot::Deploy,           Scope::LinkGlobal,     Transform::PathThenText,      false, "",                           "",                                              11},
    // v12 (mcpp#701/#702, design §5.4 R1'). The build-program form of
    // `runtime_search_dirs` (docs/04 §2.11): a launch-time search directory,
    // for a dependency (a vcpkg prefix's `bin/`, a Qt SDK's `bin/`, a
    // directory a `prepare` action populates) whose location a build.mcpp
    // learns rather than one an author can write into TOML. Scope::LinkGlobal,
    // exactly as `deploy` above, because `apply` folds it DIRECTLY into
    // `LinkIntent::runtimeSearchDirs` -- NOT `RuntimeConfig::libraryDirs`,
    // which docs/04 §2.11 keeps readable "for one compatibility train" and
    // which gains no directive -- so `resolve_runtime_contract`'s per-package
    // merge (plan.cppm) carries it into a consumer's `linkIntent
    // .runtimeSearchDirs` through the one path that already exists for the
    // manifest key, rather than a second one this table would have to keep in
    // sync. `mustExistAfterRun` is FALSE: a directory is not the
    // declared-output contract's shape (`generated=`/`source=` name a file),
    // and the directory need not even exist when this program runs -- a
    // `prepare` action (§3) may populate it later, at build time, which is
    // the reason this directive exists at all rather than a plain manifest
    // array.
    //
    // kCacheEpoch is NOT bumped, the same reasoning `warning`/`pack-format`
    // state explicitly: an entry written before this row carries no
    // `d runtime-search-dir` line, and the program that wrote it could not
    // emit one -- so replaying it yields exactly what that program said, and
    // the entry is still correct. An older engine reading a newer entry
    // already discards the whole record through the unknown-tag path.
    {"runtime-search-dir",  "runtime-search-dir", Slot::RuntimeSearchDir, Scope::LinkGlobal, Transform::AbsPath,       false, "",                           "",                                              12},
    // v15 (mcpp#755): sources. `decision` is ADVISORY -- it changes no build
    // input and reaches the user through the decision record -- and is
    // persisted so a cached run reports the same sources a fresh one did.
    // `xpkg-request` and `toolchain` are CLAIMS prepare acts on after the run.
    // A request is never replayed in practice: a run that asked for a payload
    // returns before its result is cached, and the run after the installation
    // receives the directory instead of asking. kCacheEpoch is not bumped, for
    // the reason `runtime-search-dir` states above.
    {"decision",            "decision",          Slot::ToolDecisions,    Scope::Advisory,       Transform::Verbatim,      false, "",                           "",                                              15},
    {"xpkg-request",        "xpkg-request",      Slot::XpkgRequests,     Scope::Claim,          Transform::Verbatim,      false, "",                           "",                                              15},
    {"toolchain",           "toolchain",         Slot::ToolchainStatement, Scope::Claim,        Transform::Verbatim,      false, "",                           "",                                              15},
    // v16 (design 2026-10-26 §24.3): a board's image entry symbol. LinkGlobal,
    // as `link-script` is: it is a fact of every image linked over the board.
    // kCacheEpoch is not bumped, for the reason `runtime-search-dir` states.
    {"link-start",          "link-start",        Slot::LinkStart,        Scope::LinkGlobal,     Transform::Verbatim,      false, "",                           "",                                              16},
    // v17 (SPEC-013 §4.1): the platform's link and runner fields, stated by a
    // program -- a board's or a platform's plugin. LinkGlobal and RunGlobal as
    // `link-script` and `runner` are; they become the build's platform
    // statement at the build-program tier. kCacheEpoch is not bumped, for the
    // reason `runtime-search-dir` states.
    {"link-driver",         "link-driver",       Slot::LinkDriver,       Scope::LinkGlobal,     Transform::Verbatim,      false, "",                           "",                                              17},
    {"link-input",          "link-input",        Slot::LinkInputs,       Scope::LinkGlobal,     Transform::Verbatim,      false, "",                           "",                                              17},
    {"artifact-name",       "artifact-name",     Slot::ArtifactNames,    Scope::LinkGlobal,     Transform::Verbatim,      false, "",                           "",                                              17},
    {"seal",                "seal",              Slot::Seal,             Scope::LinkGlobal,     Transform::Verbatim,      false, "",                           "",                                              17},
    {"run-host",            "run-host",          Slot::RunHost,          Scope::RunGlobal,      Transform::Verbatim,      false, "",                           "",                                              17},
    // v23 (design 2026-12-28 §2.9). A CLAIM: it is no input of a compile or a
    // link, and the engine acts on it after the build. The path is checked by
    // `place_products_error` before `apply`, on both paths. kCacheEpoch is not
    // bumped, for the reason `runtime-search-dir` states.
    {"place-products",      "place-products",    Slot::ProductPlaces,    Scope::Claim,          Transform::Verbatim,      false, "",                           "",                                              23},
    // v24 (design 2026-12-30, CPS and modules). SourceSet, as `source` is: the
    // unit is compiled with this package's others and imported as a module of
    // this package's own. Its object is in the library the program links
    // (`link-flag`, `link-lib`), so no image takes it from here; a unit whose
    // object no library holds is a `source`. kCacheEpoch is not bumped, for
    // the reason `runtime-search-dir` states.
    {"prebuilt-interface",  "prebuilt-interface", Slot::PrebuiltInterfaces, Scope::SourceSet,  Transform::AbsPath,       true,  "named a prebuilt interface", "(mcpp:prebuilt-interface=) but no such file exists",                             24},
    {"source-cxxflag",      "source-cxxflag",    Slot::SourceCxxFlags,   Scope::PackagePrivate, Transform::PathThenText,   false, "",                           "",                                              24},
}};

// ── Collected output of one run ────────────────────────────────────────────

struct Directives {
    std::array<std::vector<std::string>, kSlotCount> slots{};
    // The protocol the program announced. 0 = it never announced one, which
    // means a hand-written `printf("mcpp:...")` program (the frozen surface).
    int protocol = 0;
    // `mcpp:` keys this engine does not know. Whether that is fatal depends on
    // `protocol` — see unknown_directive_error().
    std::vector<std::string> unknownKeys;
    // Directive lines whose text is not UTF-8, as the `mcpp:<key>` each one
    // began with (#693). Every path and flag mcpp holds is UTF-8, and the
    // value of such a line would reach build.ninja as bytes Ninja reads in
    // another encoding, naming a different file.
    std::vector<std::string> nonUtf8Keys;

    std::vector<std::string>&       at(Slot s)       { return slots[static_cast<std::size_t>(s)]; }
    const std::vector<std::string>& at(Slot s) const { return slots[static_cast<std::size_t>(s)]; }
};

// ── Lookups ────────────────────────────────────────────────────────────────

const Def* find_by_wire(std::string_view wire);
const Def* find_by_tag(std::string_view tag);

// ── Path helper (shared with the caller's existence checks) ────────────────

std::string abs_against(const std::filesystem::path& base, std::string_view p);

// ── Parse ──────────────────────────────────────────────────────────────────

enum class LineResult {
    NotADirective,  // ordinary program chatter
    Accepted,
    Protocol,       // `mcpp:protocol=<N>`
    Unknown,        // a `mcpp:` key this engine does not know
    NotUtf8,        // a directive whose text is not UTF-8
};

// Parse ONE stdout line into `d`. `root` resolves relative paths for the
// path-shaped transforms; `dial` spells the link/define flags.
LineResult accept_line(Directives& d, const mcpp::toolchain::CommandDialect& dial,
                       const std::filesystem::path& root, std::string_view raw);

void accept_output(Directives& d, const mcpp::toolchain::CommandDialect& dial,
                   const std::filesystem::path& root, std::string_view out);

// Non-empty when the run must be rejected: either the program speaks a newer
// protocol than this engine, or it declared a protocol and still emitted a
// directive this engine does not know (inside a version both sides agree on,
// an unknown key is a bug, not a forward-compat situation).
//
// A program that never announced a protocol keeps the historical
// warn-and-ignore behaviour: it is a hand-written printf program, frozen at
// protocol 1, and its unknown keys are typos rather than future syntax.
std::optional<std::string> protocol_error(const Directives& d);

// Non-empty when the program printed a directive whose text is not UTF-8.
// Always an error: a value in another encoding is a different path, whatever
// protocol the program speaks.
std::optional<std::string> encoding_error(const Directives& d);

// ── Advisories ─────────────────────────────────────────────────────────────
//
// The `mcpp:warning=` lines a program emitted, each already prefixed with the
// package it came from.
//
// THE FORMATTING LIVES HERE AND THE PRINTING DOES NOT, for two reasons that
// pull the same way. This module deliberately imports no UI — a directive
// table that knew how to draw would be a different kind of thing. And there
// are TWO call sites, a run and a cache hit, which is exactly the shape that
// drifts: one source for the wording means they cannot disagree about what
// they say, and a test covers whether they both say it.
//
// The package name comes from the caller because a build program cannot spell
// it reliably — in a workspace it would have to know which member it is.
std::vector<std::string> advisories(std::string_view packageName, const Directives& d);

// #734 E11: the structured diagnostics a build program stated, parsed from
// their `<severity>\t<message>\t<impact>\t<hint>` wire form. The severity is
// one of "note", "warning", "degraded"; anything else reads as "warning".
struct StatedDiagnostic {
    std::string severity;
    std::string message;
    std::string impact;
    std::string hint;
};
std::vector<StatedDiagnostic> stated_diagnostics(const Directives& d);

// ── Cache serialization ────────────────────────────────────────────────────

// `d <tag> <value>` lines, in table order.
void serialize(std::ostream& os, const Directives& d);

// One `d <tag> <value>` record. Returns false for an unknown tag (a cache
// written by a newer mcpp) — the caller treats that as a stale entry.
bool accept_cache_record(Directives& d, std::string_view tag, std::string_view value);

// ── Glob inputs (#359) ─────────────────────────────────────────────────────
//
// The fingerprint of `rerun-if-changed-glob=<pattern>`: the SORTED SET of
// relative paths matching the pattern under `root`, and nothing else.
//
// Deliberately not contents, size or mtime:
//   * contents are already covered — a file whose bytes matter is declared as
//     an ordinary `rerun-if-changed` input, and size is a strictly weaker
//     signal than the hash that entry already carries;
//   * mtime is unstable across git checkout, container builds and rsync, and
//     this project has already paid for treating a timestamp as identity
//     (the file_time_type epoch in the dependency cache).
// The question a glob input asks is "which files are here", so the answer is
// the path set, exactly.
//
// `root`-relative, generic_string, byte-ordered — otherwise the same tree
// fingerprints differently depending on the platform's directory-iteration
// order and separator.
//
// `outputDirName` (typically "target") and ".git" are never walked. A build
// program writes its outputs INSIDE the project, so a pattern like `**` would
// otherwise include what the previous run produced and the set would change on
// every build — a permanent re-run loop, and the classic Cargo footgun. This
// is enforced here rather than left to the author's pattern.
std::string glob_fingerprint(const std::filesystem::path& root,
                             std::string_view pattern,
                             std::string_view outputDirName);

// Why `pattern` can never match, or nullopt: its literal prefix passes through
// a directory no glob walk enters, or it is absolute with no literal directory.
// The fingerprint of such a pattern is the empty set, so a build program that
// declares it is never re-run by it; the run reports the reason (#766).
std::optional<std::string> glob_unwatchable(const std::filesystem::path& root,
                                            std::string_view pattern,
                                            std::string_view outputDirName);

// Whether `pattern` names files outside its package: absolute, or leading
// with `..` once normalized. Honoured for the root, a path dependency and a
// workspace member, whose surroundings are the user's tree; refused for a
// registry or git dependency, whose surroundings are the package store.
bool glob_leaves_package(std::string_view pattern);

// ── Apply ──────────────────────────────────────────────────────────────────

// Fold the collected directives into the manifest's buildConfig. The single
// place that knows which manifest channel each slot feeds.
void apply(mcpp::manifest::Manifest& m, const Directives& d);

// The platform's fields a program stated (protocol 17: `link-driver`,
// `link-input`, `artifact-name`, `seal`, `run-host`), as a platform statement
// at the build-program tier (SPEC-013 §4.1). `apply` calls it; the platform
// phase reads it for the platform's own program.
void apply_platform(mcpp::manifest::platform::Statement& s, const Directives& d,
                    const std::filesystem::path& root = {});

// Decode one `mcpp:action=` JSON payload. nullopt = malformed.
std::optional<mcpp::manifest::BuildAction> decode_action(std::string_view payload);

// Non-empty when any declared action is malformed. A separate pass so the
// caller can refuse BEFORE applying anything — a half-applied action set is
// worse than none.
std::string action_error(const Directives& d);
// The role an `mcpp:action=` payload names ("source" when absent), or nothing
// for a payload that is not JSON.
std::optional<std::string> action_role_of(std::string_view payload);

// Non-empty when a `windows-subsystem` or `windows-entry` directive names
// something `apply` cannot honour: a value that is not `<target>:<value>`, a
// value outside the accepted set, a target this package does not declare, a
// target that is not an executable, or a value that contradicts mcpp.toml or an
// earlier directive of the same program. Checked before `apply` on both the run
// path and the cache-hit path, so the two apply one rule.
std::string target_directive_error(const mcpp::manifest::Manifest& m, const Directives& d);

// Non-empty when a `deploy` directive names something `apply` cannot honour
// (#622 A4): a wire value that is not `<from>\t<to>`, or a `to` that fails the
// same rule `deploy_path_problem` enforces for the manifest key. `from` is
// never checked here — it was already resolved to an absolute path by
// `Transform::PathThenText`, and a directive-sourced `from` is allowed to be one (an
// action's own declared output), unlike the manifest key's. Checked before
// `apply` on both the run path and the cache-hit path, and the message names
// both the directive and the declaring package, like `target_directive_error`.
std::string deploy_directive_error(const mcpp::manifest::Manifest& m, const Directives& d);
// Non-empty when a `place-products` directory is not a path below the project's
// root, by the rule `deploy_path_problem` states. Checked where the one above is.
std::string place_products_error(const mcpp::manifest::Manifest& m, const Directives& d);
// A `runner-spec` payload that is not a runner (R2): not JSON, cut short, no
// command, an unknown `host`, a name with a colon, a name stated twice, or a
// name the token calls (`runner`, `runner-named`) state as well. Checked
// before anything is applied.
std::string runner_spec_error(const Directives& d);

// Resolve an action's paths against `pkgRoot`.
//
// It writes nothing. A Source action's outputs are written by the action and
// by nothing else (D6, design 2026-10-10 §4): the placeholder this used to
// write for the scan was newer than the action's inputs, so a ninja log that
// had recorded the action took the placeholder for its output (#778), and an
// output directory shared by two configurations held one file that both of
// their logs believed current (R2). The units the action generates enter the
// scan from its declaration instead (`Modules::declaredUnits`): what it says
// it provides and imports, checked against the compiler's own P1689 output at
// build time, the trade `[modules].scan_overrides` makes.
void prepare_actions(std::vector<mcpp::manifest::BuildAction>& actions,
                     const std::filesystem::path& pkgRoot);

// Does this action output belong in the COMPILE set?
//
// A `source` action routinely emits companion files that must exist but must
// not be compiled — protoc writes `foo.pb.cc` AND `foo.pb.h`, and the header
// is an include, not a translation unit. Adopting everything gave both the
// same object path and tripped the uniqueness assertion
// ("object path collision after uniqueness pass").
//
// The non-source outputs are still declared to ninja, so the edge still
// produces them and anything that includes them still waits for the generator.
bool is_compilable_output(const std::filesystem::path& p,
                          const mcpp::ExtensionTable& t);

// ── Private-scope fold (was prepare.cppm's DirectiveMark / fold pair) ──────
//
// Lives here because "which compile-visible channels a PackagePrivate
// directive lands in" is a property of the table, not of the call site. The
// caller records a Mark before running the program and folds the tail after.

struct Mark {
    std::size_t cflags = 0, cxxflags = 0, includeDirs = 0, includeDirsAfter = 0;
};

Mark mark(const mcpp::manifest::Manifest& m);

// Fold the PackagePrivate tail into a UsageRequirements-shaped destination.
// Templated so this module does not have to import the scanner (which would
// close a module cycle) — the destination only needs the four vectors.
template <class Usage>
void fold_private_tail(Usage& dst, const mcpp::manifest::Manifest& ran, const Mark& t) {
    auto const& bc = ran.buildConfig;
    dst.cflags.insert(dst.cflags.end(),
                      bc.cflags.begin() + static_cast<std::ptrdiff_t>(t.cflags),
                      bc.cflags.end());
    dst.cxxflags.insert(dst.cxxflags.end(),
                        bc.cxxflags.begin() + static_cast<std::ptrdiff_t>(t.cxxflags),
                        bc.cxxflags.end());
    auto append_unique = [](auto& v, const std::filesystem::path& p) {
        if (std::find(v.begin(), v.end(), p) == v.end()) v.push_back(p);
    };
    for (auto it = bc.includeDirs.begin() + static_cast<std::ptrdiff_t>(t.includeDirs);
         it != bc.includeDirs.end(); ++it)
        append_unique(dst.includeDirs, *it);
    for (auto it = bc.includeDirsAfter.begin() + static_cast<std::ptrdiff_t>(t.includeDirsAfter);
         it != bc.includeDirsAfter.end(); ++it)
        append_unique(dst.includeDirsAfter, *it);
}

} // namespace mcpp::build::directives

module :private;

import nlohmann.json;
import mcpp.toolchain.fingerprint;   // hash_string for the glob fingerprint
import mcpp.modgraph.glob;           // the one path-glob matcher
import mcpp.upgrade;                 // the update command every diagnostic names

namespace mcpp::build::directives {

namespace fs = std::filesystem;

const Def* find_by_wire(std::string_view wire) {
    for (auto const& d : kTable)
        if (d.wire == wire) return &d;
    return nullptr;
}

const Def* find_by_tag(std::string_view tag) {
    if (tag.empty()) return nullptr;
    for (auto const& d : kTable)
        if (d.tag == tag) return &d;   // first row wins; rows sharing a tag share a slot
    return nullptr;
}

std::string abs_against(const fs::path& base, std::string_view p) {
    // Native spelling (see mcpp::modgraph::native_path_from_generic): a
    // directive path like `generated/modules/x` would otherwise stay mixed
    // on MSVC and leak into include flags / the CDB.
    fs::path pp = mcpp::modgraph::native_path_from_generic(p);
    if (pp.is_relative()) pp = base / pp;
    return pp.lexically_normal().string();
}

namespace {

std::string trim(std::string_view s) {
    std::size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r')) --e;
    return std::string(s.substr(b, e - b));
}

std::string transformed(const Def& def, std::string_view raw,
                        const mcpp::toolchain::CommandDialect& dial,
                        const fs::path& root) {
    switch (def.transform) {
        case Transform::Verbatim:      return std::string(raw);
        // A link-flag element is read into words (SPEC-004 §8, #703), so a
        // value the engine builds from a name or a path is spelled to read
        // back as one word: a library or a directory with a space in its path
        // stays one argument.
        case Transform::LibFlag:
            return mcpp::manifest::flag_element(mcpp::toolchain::lib_flag_for(dial, raw));
        case Transform::LibSearchPath:
            return mcpp::manifest::flag_element(std::string(dial.libSearchPrefix)
                                                + abs_against(root, raw));
        // A define is one word of a compile-flag list, whatever it contains.
        case Transform::DefinePrefix:
            return mcpp::manifest::flag_element(std::string(dial.definePrefix) + std::string(raw));
        case Transform::AbsPath:       return abs_against(root, raw);
        // Absolute on purpose: the link runs in the build directory, so a
        // relative script path resolves against the wrong root and lld
        // answers "cannot find linker script link.ld" — measured.
        // Two words, `-T` and the path, the second spelled as one word.
        case Transform::LinkerScript:
            return "-T " + mcpp::manifest::flag_element(abs_against(root, raw));
        // Resolve `from` NOW, while `root` (this build.mcpp's package root) is
        // still in hand -- `apply` is never given it. `to` is left untouched:
        // it is a destination relative to an executable this package has not
        // seen, and its shape is `deploy_directive_error`'s question, not
        // this transform's.
        case Transform::PathThenText: {
            const auto tab = raw.find('\t');
            if (tab == std::string_view::npos) return std::string(raw);
            return abs_against(root, raw.substr(0, tab)) + '\t'
                 + std::string(raw.substr(tab + 1));
        }
    }
    return std::string(raw);
}

}  // namespace

LineResult accept_line(Directives& d, const mcpp::toolchain::CommandDialect& dial,
                       const fs::path& root, std::string_view raw) {
    std::string line = trim(raw);
    constexpr std::string_view kPfx = "mcpp:";
    if (!line.starts_with(kPfx)) return LineResult::NotADirective;
    std::string_view body = std::string_view(line).substr(kPfx.size());
    auto eq = body.find('=');
    std::string key = std::string(body.substr(0, eq));

    // Before the key is looked up: a line in another encoding is refused as
    // such, whether or not its key is known.
    if (!mcpp::modgraph::is_valid_utf8(line)) {
        auto shown = "mcpp:" + key;
        if (!mcpp::modgraph::is_valid_utf8(shown)) shown = "mcpp:<a key that is not UTF-8>";
        if (std::find(d.nonUtf8Keys.begin(), d.nonUtf8Keys.end(), shown)
            == d.nonUtf8Keys.end())
            d.nonUtf8Keys.push_back(std::move(shown));
        return LineResult::NotUtf8;
    }
    std::string val = eq == std::string_view::npos ? std::string()
                                                   : std::string(body.substr(eq + 1));

    if (key == "protocol") {
        int n = 0;
        auto* first = val.data();
        auto* last  = val.data() + val.size();
        if (std::from_chars(first, last, n).ec == std::errc{}) d.protocol = n;
        return LineResult::Protocol;
    }

    const Def* def = find_by_wire(key);
    if (!def) {
        if (std::find(d.unknownKeys.begin(), d.unknownKeys.end(), key)
            == d.unknownKeys.end())
            d.unknownKeys.push_back(key);
        return LineResult::Unknown;
    }
    d.at(def->slot).push_back(transformed(*def, val, dial, root));
    return LineResult::Accepted;
}

void accept_output(Directives& d, const mcpp::toolchain::CommandDialect& dial,
                   const fs::path& root, std::string_view out) {
    std::size_t pos = 0;
    while (pos <= out.size()) {
        std::size_t nl = out.find('\n', pos);
        std::string_view ln = out.substr(
            pos, nl == std::string_view::npos ? std::string_view::npos : nl - pos);
        accept_line(d, dial, root, ln);
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
}

std::optional<std::string> protocol_error(const Directives& d) {
    if (d.protocol > kProtocolVersion) {
        return std::format(
            "build.mcpp speaks directive protocol {}, but this mcpp understands "
            "at most {}.\n"
            "       The package was written for a newer mcpp — upgrade with "
            "`{}`.\n"
            "       (Continuing would silently drop directives this build "
            "depends on.)",
            d.protocol, kProtocolVersion, mcpp::upgrade::command());
    }
    if (d.protocol > 0 && !d.unknownKeys.empty()) {
        std::string list;
        for (auto const& k : d.unknownKeys)
            list += (list.empty() ? "" : ", ") + ("mcpp:" + k);
        // NOT "so it must be a typo".
        //
        // That is what this said, and adding `link-script` in protocol 3
        // proved it wrong: a package written against a newer mcpp reaches an
        // older one with the OLDER engine's protocol number stamped on it —
        // the announcement is substituted at build.mcpp compile time by
        // whichever engine is running, not carried by the package. So the two
        // numbers agreeing says nothing about whether the KEY is from the
        // future, and an old mcpp cannot tell the two cases apart. Naming both
        // is the only honest thing it can do, and the upgrade is the cheaper
        // one to try first.
        return std::format(
            "build.mcpp emitted directive(s) this mcpp does not know: {}.\n"
            "       Either the package was written for a newer mcpp (try "
            "`{}`),\n"
            "       or the directive is misspelled. This mcpp speaks protocol "
            "{}; the protocol number\n"
            "       cannot distinguish the two, because it is stamped by "
            "whichever mcpp compiled\n"
            "       the program, not by the package.",
            list, mcpp::upgrade::command(), kProtocolVersion);
    }
    return std::nullopt;
}

std::optional<std::string> encoding_error(const Directives& d) {
    if (d.nonUtf8Keys.empty()) return std::nullopt;
    std::string list;
    for (auto const& k : d.nonUtf8Keys) list += (list.empty() ? "" : ", ") + k;
    return std::format(
        "build.mcpp printed directive(s) whose text is not UTF-8: {}.\n"
        "       mcpp reads a build program's output as UTF-8, and a path in "
        "another encoding names a different file\n"
        "       in build.ninja and compile_commands.json. Print UTF-8: on "
        "Windows, the program mcpp compiles runs in\n"
        "       the UTF-8 code page on Windows 10 version 1903 and later; on "
        "POSIX, convert the name before printing it.",
        list);
}

void serialize(std::ostream& os, const Directives& d) {
    // Table order, and one pass per row rather than per slot: rows sharing a
    // slot (link-lib / link-search) share a tag, so emitting per row would
    // duplicate them.
    std::array<bool, kSlotCount> done{};
    for (auto const& def : kTable) {
        if (def.tag.empty()) continue;
        auto idx = static_cast<std::size_t>(def.slot);
        if (done[idx]) continue;
        done[idx] = true;
        for (auto const& v : d.at(def.slot))
            os << "d " << def.tag << ' ' << v << '\n';
    }
}

bool accept_cache_record(Directives& d, std::string_view tag, std::string_view value) {
    const Def* def = find_by_tag(tag);
    if (!def) return false;
    d.at(def->slot).emplace_back(value);
    return true;
}

namespace {

bool absolute_glob(std::string_view pattern) {
    return pattern.starts_with('/')
        || (pattern.size() > 2 && std::isalpha(static_cast<unsigned char>(pattern[0]))
            && pattern[1] == ':' && pattern[2] == '/');
}

// Where a glob's walk starts: its literal directory prefix, against `root`
// unless the pattern is absolute.
std::filesystem::path glob_walk_start(const std::filesystem::path& root, std::string_view pattern) {
    const auto prefix = mcpp::modgraph::glob_literal_prefix(pattern);
    if (absolute_glob(pattern)) return prefix.lexically_normal();
    return (root / prefix).lexically_normal();
}

} // namespace

bool glob_leaves_package(std::string_view pattern) {
    if (absolute_glob(pattern)) return true;
    const auto normal = std::filesystem::path(std::string(pattern)).lexically_normal();
    return !normal.empty() && *normal.begin() == "..";
}

std::optional<std::string> glob_unwatchable(const std::filesystem::path& root,
                                            std::string_view pattern,
                                            std::string_view outputDirName) {
    namespace fs = std::filesystem;
    if (absolute_glob(pattern) && mcpp::modgraph::glob_literal_prefix(pattern).empty())
        return std::string("an absolute pattern needs a literal directory before its first wildcard");
    // Only the prefix as written is examined: the directories above the
    // package root, and the whole path an absolute pattern spells, are the
    // user's own choice and are not a walk's to exclude.
    if (absolute_glob(pattern)) return std::nullopt;
    const auto outName = mcpp::modgraph::native_path_from_generic(outputDirName);
    fs::path at = root;
    for (auto const& component : mcpp::modgraph::glob_literal_prefix(pattern)) {
        at /= component;
        if (component == ".." || component == ".") continue;
        if (mcpp::modgraph::is_excluded_walk_dir(at, root)
            || (!outputDirName.empty() && component == outName))
            return std::format("its literal prefix passes through '{}', a directory no glob "
                               "walk enters (`.git`, `.mcpp`, `target`, the output directory "
                               "or a submodule)", component.generic_string());
    }
    return std::nullopt;
}

std::string glob_fingerprint(const std::filesystem::path& root,
                             std::string_view pattern,
                             std::string_view outputDirName) {
    namespace fs = std::filesystem;
    const auto empty = mcpp::toolchain::hash_string("");
    // A glob no walk can enter is the empty set; glob_unwatchable says why,
    // and the program's run reports it.
    if (glob_unwatchable(root, pattern, outputDirName)) return empty;
    const bool absolute = absolute_glob(pattern);
    const auto start = glob_walk_start(root, pattern);
    // A missing input directory is the same empty set as an existing directory
    // containing no matches. Its first matching file will invalidate the key.
    std::error_code ec;
    if (!fs::is_directory(start, ec)) return empty;
    const auto outName = mcpp::modgraph::native_path_from_generic(outputDirName);
    std::vector<std::string> hits;
    // The walk the source globs take (mcpp.modgraph.glob): directory symlinks
    // followed with the cycle guard, the same exclusions, plus this build's
    // output directory by name, since a build program writes its outputs
    // inside the project and `**` would otherwise change on every run.
    mcpp::modgraph::walk_glob_tree(root, start,
        [&](const fs::path& d) { return outputDirName.empty() || d.filename() != outName; },
        [&](const fs::path& f) {
            // Relative patterns name the file relative to the package root; an
            // absolute pattern names it absolutely.
            auto spelled = mcpp::modgraph::try_narrow(absolute ? f.lexically_normal()
                                                               : f.lexically_relative(root));
            if (!spelled) {
                mcpp::modgraph::note_unnarrowable_path(f);
                return;
            }
            if (mcpp::modgraph::relative_path_matches_glob(*spelled, pattern))
                hits.push_back(std::move(*spelled));
        });
    std::ranges::sort(hits);
    hits.erase(std::ranges::unique(hits).begin(), hits.end());
    std::string joined;
    for (auto const& h : hits) { joined += h; joined.push_back('\n'); }
    return mcpp::toolchain::hash_string(joined);
}

std::vector<StatedDiagnostic> stated_diagnostics(const Directives& d) {
    std::vector<StatedDiagnostic> out;
    for (auto const& raw : d.at(Slot::Diagnostics)) {
        std::array<std::string, 4> f;
        std::size_t i = 0, start = 0;
        for (std::size_t k = 0; k <= raw.size() && i < f.size(); ++k) {
            if (k == raw.size() || (raw[k] == '\t' && i + 1 < f.size())) {
                f[i++] = raw.substr(start, k - start);
                start = k + 1;
            }
        }
        StatedDiagnostic sd{f[0], f[1], f[2], f[3]};
        if (sd.severity != "note" && sd.severity != "degraded") sd.severity = "warning";
        out.push_back(std::move(sd));
    }
    return out;
}

std::vector<std::string> advisories(std::string_view packageName, const Directives& d) {
    std::vector<std::string> out;
    for (auto const& w : d.at(Slot::Warnings)) {
        // Unnamed rather than "<unnamed package>": a workspace member always
        // has a name, and an unnamed root is a single-package build where the
        // prefix would be noise.
        out.push_back(packageName.empty()
                          ? std::string(w)
                          : std::format("{}: {}", packageName, w));
    }
    return out;
}

void apply(mcpp::manifest::Manifest& m, const Directives& d) {
    auto& bc = m.buildConfig;
    auto const& cxx      = d.at(Slot::CxxFlags);
    auto const& c        = d.at(Slot::CFlags);
    auto const& ld       = d.at(Slot::LdFlags);
    auto const& runner   = d.at(Slot::Runner);
    auto const& defines  = d.at(Slot::Defines);

    bc.cxxflags.insert(bc.cxxflags.end(), cxx.begin(), cxx.end());
    bc.cflags.insert(bc.cflags.end(), c.begin(), c.end());
    bc.ldflags.insert(bc.ldflags.end(), ld.begin(), ld.end());
    // Appended in emission order — the tokens ARE the argv.
    bc.runner.insert(bc.runner.end(), runner.begin(), runner.end());
    // `<name>:<token>`, split on the FIRST colon. A token may contain colons
    // (a Windows path, a URL); a name may not, which is what makes the first
    // one unambiguous.
    for (auto const& entry : d.at(Slot::NamedRunner)) {
        auto sep = entry.find(':');
        if (sep == std::string::npos || sep == 0) continue;
        bc.namedRunners[entry.substr(0, sep)].argv.push_back(entry.substr(sep + 1));
    }
    for (auto const& name : d.at(Slot::RunnerLongLived))
        bc.namedRunners[name].longLived = true;
    // A runner as one statement (`mcpp::runner_spec`, R2), checked by
    // `runner_spec_error`. Its command is appended as the tokens are, so one
    // supplier per runner is decided by the same rule.
    for (auto const& payload : d.at(Slot::RunnerSpecs)) {
        auto j = nlohmann::json::parse(payload, nullptr, false);
        if (j.is_discarded() || !j.is_object()) continue;
        auto words = [&](const char* key) {
            std::vector<std::string> out;
            if (auto it = j.find(key); it != j.end() && it->is_array())
                for (auto const& w : *it) if (w.is_string()) out.push_back(w.get<std::string>());
            return out;
        };
        const auto name = j.value("name", std::string());
        const auto cmd = words("cmd");
        mcpp::manifest::NamedRunner fields;
        fields.requires_ = words("requires");
        fields.hosts     = words("hosts");
        fields.host      = j.value("host", std::string());
        fields.enabled   = j.value("enabled", true);
        fields.exclusive = j.value("exclusive", false);
        fields.longLived = j.value("longlived", false);
        fields.notRunExit = j.value("not_run_exit", 0);
        if (name.empty()) {
            bc.runner.insert(bc.runner.end(), cmd.begin(), cmd.end());
            if (fields.exclusive) bc.runExclusive = true;
            bc.runnerFields = std::move(fields);
        } else {
            auto& nr = bc.namedRunners[name];
            fields.argv = nr.argv;
            fields.argv.insert(fields.argv.end(), cmd.begin(), cmd.end());
            nr = std::move(fields);
        }
    }
    // ANY non-empty value sets it, and nothing can unset it. Exclusivity is a
    // claim about the DEVICE: if one package knows the target is a mutex, it is
    // one, and a later package saying nothing must not relax that.
    if (!d.at(Slot::RunExclusive).empty()) bc.runExclusive = true;
    // cfg defines colour BOTH language channels — the one slot that fans out.
    bc.cflags.insert(bc.cflags.end(), defines.begin(), defines.end());
    bc.cxxflags.insert(bc.cxxflags.end(), defines.begin(), defines.end());

    // Generated + selected sources join the source set. BOTH lists: the
    // scanner walks the legacy modules.sources mirror, so pushing only
    // bc.sources leaves a generated file outside the base globs invisible to
    // the scan (latent since L3).
    for (auto slot : {Slot::Generated, Slot::Sources}) {
        for (auto const& s : d.at(slot)) {
            bc.sources.push_back(s);
            m.modules.sources.push_back(s);
        }
    }
    for (auto const& s : d.at(Slot::Generated)) bc.generatedSources.emplace_back(s);

    // A library's module units join the source set as well, with the role that
    // keeps their objects out of every image. One another build system names
    // `.ixx` or `.mxx` is a module unit here because the program says so.
    for (auto const& s : d.at(Slot::PrebuiltInterfaces)) {
        const std::filesystem::path unit(s);
        if (std::ranges::contains(bc.prebuiltInterfaces, unit)) continue;
        bc.prebuiltInterfaces.push_back(unit);
        bc.sources.push_back(s);
        m.modules.sources.push_back(s);
        const auto kind = mcpp::classify(unit, mcpp::extension_table_for(bc.moduleExtensions));
        if (!mcpp::is_cxx_like(kind)) bc.moduleExtensions.push_back(unit.extension().string());
    }
    // One entry a file, its words in the order they were stated.
    for (auto const& entry : d.at(Slot::SourceCxxFlags)) {
        const auto tab = entry.find('\t');
        if (tab == std::string::npos) continue;
        const auto file = entry.substr(0, tab);
        auto at = std::ranges::find_if(bc.globFlags, [&](auto const& g) { return g.embedded && g.glob == file; });
        if (at == bc.globFlags.end()) {
            bc.globFlags.push_back({.glob = file, .embedded = true});
            at = std::prev(bc.globFlags.end());
        }
        at->cxxflags.push_back(entry.substr(tab + 1));
    }

    // Already absolute from the AbsPath transform. PRIVATE by design: for the
    // root these join buildConfig before the package snapshot; for a
    // dependency the caller mirrors them into privateBuild only, never into
    // publicUsage.
    for (auto const& p : d.at(Slot::IncludeDirs))
        bc.includeDirs.emplace_back(p);
    for (auto const& p : d.at(Slot::IncludeDirsAfter))
        bc.includeDirsAfter.emplace_back(p);

    // `runtime-search-dir`: already absolute from the AbsPath transform, like
    // IncludeDirs above. Joins `LinkIntent::runtimeSearchDirs` DIRECTLY, the
    // exact field `[runtime] runtime_search_dirs` populates from TOML -- not
    // the retiring `RuntimeConfig::libraryDirs` -- so a consumer sees it
    // exactly as it sees the manifest key, folded in by the SAME merge
    // (plan.cppm's `resolve_runtime_contract`), never a second one.
    for (auto const& p : d.at(Slot::RuntimeSearchDir))
        m.runtimeConfig.linkIntent.runtimeSearchDirs.emplace_back(p);

    // Claims join the runtime declarations the manifest could have carried
    // itself, so the version-floor check in prepare reads ONE list and never
    // learns which spelling a claim arrived in.
    for (auto const& f : d.at(Slot::Facts))
        m.runtimeConfig.provides.push_back(f);
    for (auto const& fl : d.at(Slot::Floors)) {
        mcpp::manifest::RuntimeRequirement req;
        req.kind  = "version-floor";
        req.value = fl;
        req.phase = "build";
        m.runtimeConfig.requirements.push_back(std::move(req));
    }

    // A NAME, CARRIED AND NOT INTERPRETED. The engine compares it against
    // `--format` and hands the request to whoever claimed it; nothing here
    // parses it, because a distribution format has less claim to a name in the
    // engine than a language does, and Slang is already supported without one.
    for (auto const& f : d.at(Slot::PackFormats))
        bc.packFormats.push_back(f);
    for (auto const& p : d.at(Slot::PackPrograms))
        bc.packPrograms.push_back(p);
    for (auto const& p : d.at(Slot::ProductPlaces))
        if (std::ranges::find(bc.productPlaces, p) == bc.productPlaces.end()) bc.productPlaces.push_back(p);
    // What the program said, kept with the declaration it explains: a pack
    // whose provider submitted nothing names these in its refusal (N30).
    for (auto const& sd : stated_diagnostics(d))
        if (sd.severity != "note")
            bc.statedReasons.push_back(sd.message);
    for (auto const& w : d.at(Slot::Warnings))
        bc.statedReasons.push_back(w);

    // Sources (mcpp#755). Carried, not interpreted: prepare turns decisions
    // into the decision record, requests into one installation, and the
    // toolchain statement into the build toolchain.
    for (auto const& v : d.at(Slot::ToolDecisions))      bc.toolDecisions.push_back(v);
    for (auto const& v : d.at(Slot::XpkgRequests))       bc.xpkgRequests.push_back(v);
    for (auto const& v : d.at(Slot::ToolchainStatement)) bc.toolchainStatement.push_back(v);

    // A named executable's subsystem and entry. `target_directive_error` has
    // refused every value that names no executable, so the conditions below
    // only keep this function total. #622 A3: `is_program()`, not `Binary`
    // alone — `windows_subsystem`/`windows_entry` accept `app` exactly as
    // they accept `bin` (PE has no Android row, so this never meets an
    // `Application` whose form is a shared object in practice).
    for (auto const& entry : d.at(Slot::WindowsSubsystem)) {
        const auto sep = entry.rfind(':');
        if (sep == std::string::npos) continue;
        const auto name = entry.substr(0, sep);
        for (auto& t : m.targets)
            if (t.name == name && t.is_program())
                t.windowsSubsystem = entry.substr(sep + 1);
    }
    for (auto const& entry : d.at(Slot::WindowsEntry)) {
        const auto sep = entry.rfind(':');
        if (sep == std::string::npos) continue;
        const auto name = entry.substr(0, sep);
        for (auto& t : m.targets)
            if (t.name == name && t.is_program())
                t.windowsEntry = entry.substr(sep + 1);
    }

    // Build-graph nodes. Decoded here rather than at parse time so the cache
    // stores the payload verbatim and a replay is byte-identical to a run.
    for (auto const& payload : d.at(Slot::Actions)) {
        if (auto a = decode_action(payload)) bc.actions.push_back(std::move(*a));
    }

    // `[runtime] deploy` from a build program (#622 A4). `from` was resolved
    // to absolute by Transform::PathThenText at parse time; `deploy_directive_error`
    // has refused every `to` this function cannot honour, so the missing-tab
    // guard below only keeps this function total.
    for (auto const& entry : d.at(Slot::Deploy)) {
        const auto tab = entry.find('\t');
        if (tab == std::string::npos) continue;
        m.runtimeConfig.linkIntent.deploy.push_back(
            {std::filesystem::path(entry.substr(0, tab)), entry.substr(tab + 1)});
    }

    // `link-start` (protocol 16). `link_start_directive_error` has refused a
    // program that states two different symbols, so the last line is the one.
    for (auto const& symbol : d.at(Slot::LinkStart))
        m.runtimeConfig.linkIntent.start = symbol;

    // The platform's fields (protocol 17), at the build-program tier;
    // `platform_directive_error` has refused a malformed line.
    apply_platform(m.buildConfig.programPlatform, d, m.sourcePath.parent_path());
}

// The five roles `mcpp::action::role` may name, in the order
// `mcpp::manifest::BuildAction::Role` declares them (mcpp#702). A build.mcpp
// SHOULD spell one of `mcpp::roles::{source, check, object, artifact,
// prepare}` (SPEC-007 R3.6): those constants exist only from protocol 12, so
// a program that misspells the role fails to COMPILE on an older engine and
// names the missing constant, instead of reaching this decoder as an
// unrecognised string. A hand-written `printf("mcpp:action=...")` program
// (the frozen surface, protocol 0) has no such guard, which is the case this
// list is for.
constexpr std::array<std::string_view, 5> kActionRoles{
    "source", "check", "object", "artifact", "prepare"};

bool is_known_action_role(std::string_view role) {
    return std::ranges::find(kActionRoles, role) != kActionRoles.end();
}

// The bare `role` an `mcpp:action=` payload named, or "source" when the key
// is absent (the same default `decode_action` uses) -- independent of
// whether the REST of the payload is well-formed, so `action_error` can name
// an unrecognised role even when the action is otherwise malformed, instead
// of folding both failures into one generic message.
std::optional<std::string> action_role_of(std::string_view payload) {
    try {
        auto j = nlohmann::json::parse(payload);
        return j.value("role", std::string{"source"});
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<mcpp::manifest::BuildAction> decode_action(std::string_view payload) {
    try {
        auto j = nlohmann::json::parse(payload);
        mcpp::manifest::BuildAction a;
        a.id = j.value("id", std::string{});
        auto role = j.value("role", std::string{"source"});
        // An unrecognised role is refused here, not read as Source: before
        // mcpp#702 this fell through to Source silently, changing an action's
        // meaning without a word (SPEC-007 R3.6). `action_error` names the
        // offending value before anything is applied; this path is also the
        // one a cache-hit replay runs through `apply` (which calls no
        // validator), so it has to refuse on its own rather than assume
        // `action_error` already ran -- `epoch` 3 (program_protocol.cppm)
        // makes sure no such entry survives from before this row existed.
        if (!is_known_action_role(role)) return std::nullopt;
        a.role = role == "check"    ? mcpp::manifest::BuildAction::Role::Check
               : role == "artifact" ? mcpp::manifest::BuildAction::Role::Artifact
               : role == "object"   ? mcpp::manifest::BuildAction::Role::Object
               : role == "prepare"  ? mcpp::manifest::BuildAction::Role::Prepare
                                    : mcpp::manifest::BuildAction::Role::Source;
        auto arr = [&](const char* k, std::vector<std::string>& dst) {
            if (auto it = j.find(k); it != j.end() && it->is_array())
                for (auto const& v : *it)
                    if (v.is_string()) dst.push_back(v.get<std::string>());
        };
        arr("inputs", a.inputs);
        arr("outputs", a.outputs);
        arr("command", a.command);
        arr("provides", a.provides);
        arr("imports", a.imports);
        arr("targets", a.targets);
        a.blocking    = j.value("blocking", false);
        a.progress    = j.value("progress", false);
        a.depfile     = j.value("depfile", std::string{});
        a.description = j.value("description", std::string{});
        // Omitted by every role but Prepare, exactly as `depfile` is omitted
        // by an action that declares none -- the decoder's default (empty)
        // is identical either way, so a cache entry written before this field
        // existed replays as one that never set it.
        a.outputDir   = j.value("output_dir", std::string{});
        // mcpp#708, protocol 13. Omitted by an action that sets neither, so a
        // payload written before the fields existed decodes as one that never
        // set them. An `env` entry is `NAME=value` with a non-empty name.
        arr("env", a.env);
        for (auto const& e : a.env)
            if (auto eq = e.find('='); eq == std::string::npos || eq == 0)
                return std::nullopt;
        a.cwd         = j.value("cwd", std::string{});
        a.origin      = j.value("origin", std::string{});
        if (a.command.empty() || a.outputs.empty()) return std::nullopt;
        // mcpp#1004: the origin is one of the inputs, of a source action.
        if (!a.origin.empty()
            && (a.role != mcpp::manifest::BuildAction::Role::Source
                || std::ranges::find(a.inputs, a.origin) == a.inputs.end()))
            return std::nullopt;
        // Prepare only: `output_dir` is the whole point of the role (R3.2,
        // R3.3) -- a `prepare` action with none declared would have a stamp
        // and nothing else, indistinguishable from a `check` that merely
        // forgot `blocking = true`.
        if (a.role == mcpp::manifest::BuildAction::Role::Prepare && a.outputDir.empty())
            return std::nullopt;
        if (a.id.empty()) a.id = a.outputs.front();
        return a;
    } catch (...) {
        return std::nullopt;
    }
}

// One of the two named-target directives; `subsystem` selects the field.
static std::string named_target_error(const mcpp::manifest::Manifest& m,
                                      const std::vector<std::string>& entries,
                                      std::string_view wire, std::string_view key,
                                      bool subsystem) {
    std::map<std::string, std::string> stated;   // target name -> value
    for (auto const& entry : entries) {
        const auto sep = entry.rfind(':');
        if (sep == std::string::npos || sep == 0 || sep + 1 == entry.size())
            return std::format(
                "build.mcpp emitted `mcpp:{}={}`, which is not `<target>:<value>`.",
                wire, entry);
        const std::string name  = entry.substr(0, sep);
        const std::string value = entry.substr(sep + 1);
        if (auto list = mcpp::manifest::windows_choice_problem(subsystem, value);
            !list.empty())
            return std::format(
                "build.mcpp emitted `mcpp:{}={}`, and \"{}\" is not one of {}.",
                wire, entry, value, list);
        const mcpp::manifest::Target* target = nullptr;
        for (auto const& t : m.targets)
            if (t.name == name) { target = &t; break; }
        if (target == nullptr) {
            std::string names;
            for (auto const& t : m.targets)
                names += (names.empty() ? "" : ", ") + t.name;
            return std::format(
                "build.mcpp emitted `mcpp:{}={}`, and package `{}` declares no "
                "target named `{}` (its targets: {}).",
                wire, entry, m.package.name, name,
                names.empty() ? std::string("none") : names);
        }
        // #622 A3: `is_program()` — a program, not literally `Binary` — so an
        // `app` accepts these exactly as a `bin` does.
        if (!target->is_program())
            return std::format(
                "build.mcpp emitted `mcpp:{}={}`, and `{}` applies to an executable "
                "(`kind = \"bin\"` or `\"app\"`); target `{}` is not one.",
                wire, entry, key, name);
        const std::string& declared =
            subsystem ? target->windowsSubsystem : target->windowsEntry;
        if (!declared.empty() && declared != value)
            return std::format(
                "build.mcpp emitted `mcpp:{}={}`, and mcpp.toml declares "
                "`[targets.{}] {} = \"{}\"`. One of the two has to change.",
                wire, entry, name, key, declared);
        auto found = stated.find(name);
        if (found == stated.end())
            stated.emplace(name, value);
        else if (found->second != value)
            return std::format(
                "build.mcpp emitted `mcpp:{}` twice for target `{}`, as \"{}\" and "
                "as \"{}\".",
                wire, name, found->second, value);
    }
    return {};
}

void apply_platform(mcpp::manifest::platform::Statement& s, const Directives& d,
                    const std::filesystem::path& root) {
    namespace mp = mcpp::manifest::platform;
    auto origin = [](std::string_view wire) {
        return mp::Origin{ mp::Tier::Program, {}, 0, std::format("mcpp:{}", wire) };
    };
    for (auto const& v : d.at(Slot::LinkDriver))
        s.link.driver = mp::Text{ v, origin("link-driver"), true };
    if (!d.at(Slot::LinkInputs).empty()) {
        std::vector<mp::LinkInput> inputs;
        for (auto const& v : d.at(Slot::LinkInputs)) {
            if (v.starts_with("file:")) {
                // A relative file is the stating package's own, as in the
                // TOML form (`[platform.link] inputs`).
                inputs.push_back({ .file = root.empty() ? v.substr(5) : abs_against(root, v.substr(5)) });
                continue;
            }
            const auto colon = v.find(':', 5);
            const auto as = v.substr(5, colon - 5);
            const auto token = v.substr(colon + 1);
            auto it = std::ranges::find_if(inputs, [&](auto const& in) { return in.as == as; });
            if (it == inputs.end()) inputs.push_back({ .from = { token }, .as = as });
            else it->from.push_back(token);
        }
        s.link.inputs = std::move(inputs);
        s.link.inputsOrigin = origin("link-input");
        s.link.inputsSet = true;
    }
    for (auto const& v : d.at(Slot::ArtifactNames)) {
        const auto colon = v.find(':');
        auto& field = v.substr(0, colon) == "exe" ? s.link.exe : s.link.shared;
        field = mp::Text{ v.substr(colon + 1), origin("artifact-name"), true };
    }
    if (!d.at(Slot::Seal).empty()) {
        std::map<int, std::vector<std::string>> steps;
        for (auto const& v : d.at(Slot::Seal)) {
            const auto colon = v.find(':');
            int index = 0;
            std::from_chars(v.data(), v.data() + colon, index);
            steps[index].push_back(v.substr(colon + 1));
        }
        s.link.seal.clear();
        for (auto& [i, step] : steps) s.link.seal.push_back(std::move(step));
        s.link.sealOrigin = origin("seal");
        s.link.sealSet = true;
    }
    for (auto const& v : d.at(Slot::RunHost)) {
        s.runner.host = v;
        s.runner.origin = origin("run-host");
    }
}

std::string target_directive_error(const mcpp::manifest::Manifest& m, const Directives& d) {
    if (auto e = named_target_error(m, d.at(Slot::WindowsSubsystem),
                                    "windows-subsystem", "windows_subsystem", true);
        !e.empty())
        return e;
    if (auto e = named_target_error(m, d.at(Slot::WindowsEntry),
                                    "windows-entry", "windows_entry", false);
        !e.empty())
        return e;
    // The platform's fields (protocol 17).
    for (auto const& v : d.at(Slot::LinkDriver))
        if (v != "lld" && v != "compiler")
            return std::format("build.mcpp emitted `mcpp:link-driver={}`; the drivers are "
                               "\"lld\" and \"compiler\"", v);
    for (auto const& v : d.at(Slot::LinkInputs)) {
        const bool file = v.starts_with("file:") && v.size() > 5;
        const auto colon = v.find(':', 5);
        const bool from = v.starts_with("from:") && colon != std::string::npos && colon > 5
                       && colon + 1 < v.size();
        if (!file && !from)
            return std::format("build.mcpp emitted `mcpp:link-input={}`; an input is "
                               "`file:<path>` or `from:<as>:<token>`", v);
        if (from && v.substr(5, colon - 5).find_first_of("/\\") != std::string::npos)
            return std::format("build.mcpp emitted `mcpp:link-input={}`; `<as>` names the file "
                               "the output is saved as, without a directory", v);
    }
    for (auto const& v : d.at(Slot::ArtifactNames)) {
        const auto colon = v.find(':');
        const auto kind = v.substr(0, colon);
        const auto pattern = colon == std::string::npos ? std::string() : v.substr(colon + 1);
        if ((kind != "exe" && kind != "shared") || pattern.empty())
            return std::format("build.mcpp emitted `mcpp:artifact-name={}`; write "
                               "`exe:<pattern>` or `shared:<pattern>`", v);
        const auto at = pattern.find("{name}");
        if (at == std::string::npos || pattern.find("{name}", at + 1) != std::string::npos
            || (kind == "exe" && at != 0))
            return std::format("build.mcpp emitted `mcpp:artifact-name={}`; the pattern names "
                               "the artifact as {{name}} once{}", v,
                               kind == "exe" ? ", at its start" : "");
        if (pattern.find_first_of("/\\") != std::string::npos)
            return std::format("build.mcpp emitted `mcpp:artifact-name={}`; the pattern is a file "
                               "name, without a directory", v);
    }
    for (auto const& v : d.at(Slot::Seal)) {
        const auto colon = v.find(':');
        const auto index = v.substr(0, colon);
        if (colon == std::string::npos || index.empty()
            || !std::ranges::all_of(index, [](char c) { return c >= '0' && c <= '9'; })
            || colon + 1 >= v.size())
            return std::format("build.mcpp emitted `mcpp:seal={}`; write `<step>:<token>`", v);
    }
    for (auto const& v : d.at(Slot::RunHost))
        if (v != "same-arch" && v != "any")
            return std::format("build.mcpp emitted `mcpp:run-host={}`; it is \"same-arch\" "
                               "or \"any\"", v);
    // `link-start` (protocol 16): a symbol, and one per program.
    auto const& starts = d.at(Slot::LinkStart);
    for (auto const& symbol : starts) {
        if (auto msg = mcpp::manifest::start_symbol_problem(symbol); !msg.empty())
            return std::format("build.mcpp emitted `mcpp:link-start={}`: {}", symbol, msg);
        if (symbol != starts.front())
            return std::format(
                "build.mcpp emitted `mcpp:link-start` twice, as \"{}\" and as \"{}\"; an "
                "image is entered at one symbol.", starts.front(), symbol);
    }
    return {};
}

std::string runner_spec_error(const Directives& d) {
    std::set<std::string> seen;
    for (auto const& payload : d.at(Slot::RunnerSpecs)) {
        auto j = nlohmann::json::parse(payload, nullptr, false);
        if (j.is_discarded() || !j.is_object())
            return std::format("build.mcpp emitted `mcpp:runner-spec={}`, which is not a runner_spec payload.", payload);
        const auto name = j.value("name", std::string());
        const auto shown = name.empty() ? std::string("the default runner") : std::format("the runner '{}'", name);
        if (j.value("overflow", false))
            return std::format("build.mcpp's runner_spec for {} was cut short: the allocator refused a list.", shown);
        if (name.find(':') != std::string::npos)
            return std::format("build.mcpp's runner_spec names '{}'; a runner's name has no colon.", name);
        if (auto it = j.find("cmd"); it == j.end() || !it->is_array() || it->empty())
            return std::format("build.mcpp's runner_spec for {} has no command: call arg() for each word.", shown);
        if (auto h = j.value("host", std::string()); !h.empty() && h != "same-arch" && h != "any")
            return std::format("build.mcpp's runner_spec for {} states host \"{}\"; it is \"same-arch\" or \"any\".",
                               shown, h);
        if (const auto status = j.value("not_run_exit", 0); status < 0 || status > 255)
            return std::format("build.mcpp's runner_spec for {} states not_run_exit {}; it is a status from 1 to 255.",
                               shown, status);
        if (!seen.insert(name).second)
            return std::format("build.mcpp submitted a runner_spec for {} twice; a runner is one statement.", shown);
        const bool tokens = name.empty()
            ? !d.at(Slot::Runner).empty()
            : std::ranges::any_of(d.at(Slot::NamedRunner), [&](std::string const& e) {
                  return e.starts_with(name + ":");
              });
        if (tokens)
            return std::format(
                "build.mcpp states {} both with runner_spec and with mcpp::runner(...); a runner is "
                "stated one way.", shown);
    }
    return {};
}

std::string deploy_directive_error(const mcpp::manifest::Manifest& m, const Directives& d) {
    for (auto const& entry : d.at(Slot::Deploy)) {
        const auto tab = entry.find('\t');
        if (tab == std::string::npos)
            return std::format(
                "build.mcpp emitted `mcpp:deploy={}`, which is not `<from>\\t<to>`.",
                entry);
        const std::string from = entry.substr(0, tab);
        const std::string to   = entry.substr(tab + 1);
        // `dotAllowed = true`: `to = "."` means the executable's own
        // directory, exactly as it does for the manifest key. `from` is
        // deliberately not run through this check — see the declaration.
        if (auto p = mcpp::manifest::deploy_path_problem("to", to, true); !p.empty())
            return std::format(
                "build.mcpp emitted `mcpp:deploy={}\\t{}` for package `{}`, and {}.",
                from, to, m.package.name, p);
    }
    return {};
}

std::string place_products_error(const mcpp::manifest::Manifest& m, const Directives& d) {
    for (auto const& dir : d.at(Slot::ProductPlaces))
        if (auto p = mcpp::manifest::deploy_path_problem("dir", dir, false); !p.empty())
            return std::format("build.mcpp of package `{}` stated mcpp::place_products(\"{}\"), and {}.",
                               m.package.name, dir, p);
    return {};
}

std::string action_error(const Directives& d) {
    for (auto const& payload : d.at(Slot::Actions)) {
        // The typed API sets this when the build program could not allocate
        // memory for one of the action's lists. Diagnosed separately because
        // "malformed action" would send the author looking for a typo in a
        // declaration that was correct and merely cut short. The lists have
        // no declared size limit (they had one, 8192 bytes of serialised
        // JSON, until 2026.9.13.1); the OS bounds the COMMAND's argv at run
        // time, and that is a limit of the tool's own command line, which a
        // response file or a directory argument shortens.
        if (payload.find("\"overflow\":true") != std::string::npos) {
            return std::format(
                "build.mcpp declared an action whose lists could not be stored.\n"
                "       The build program ran out of memory while collecting the "
                "action's inputs,\n"
                "       outputs or command, so the declaration is incomplete "
                "and cannot be used.\n"
                "       payload: {}", payload);
        }
        // Named BEFORE the general decode below, so the message identifies
        // the unrecognised VALUE and lists the five roles the engine knows,
        // rather than folding it into "malformed action" -- which is what an
        // unknown role used to become (silently read as Source) until
        // mcpp#702 (SPEC-007 R3.6).
        if (auto role = action_role_of(payload); role && !is_known_action_role(*role)) {
            return std::format(
                "build.mcpp declared an action with role \"{}\", which is not "
                "one of the five mcpp knows: source, check, object, artifact, "
                "prepare.\n"
                "       payload: {}", *role, payload);
        }
        if (decode_action(payload)) continue;
        // Named before the general message, like the role above: an `env`
        // entry that is not `NAME=value` is the one thing wrong with an
        // otherwise complete declaration.
        try {
            auto j = nlohmann::json::parse(payload);
            if (auto it = j.find("env"); it != j.end() && it->is_array())
                for (auto const& e : *it) {
                    const auto v = e.is_string() ? e.get<std::string>() : std::string{};
                    if (auto eq = v.find('='); eq == std::string::npos || eq == 0)
                        return std::format(
                            "build.mcpp declared an action whose environment entry "
                            "\"{}\" is not NAME=value.\n"
                            "       mcpp::action::env(name, value) sets one variable "
                            "for the action's command; the name may not be empty.\n"
                            "       payload: {}", v, payload);
                }
            if (auto it = j.find("origin"); it != j.end() && it->is_string()) {
                const auto origin = it->get<std::string>();
                const bool source = j.value("role", std::string("source")) == "source";
                const auto in = j.find("inputs");
                const bool input = in != j.end() && in->is_array() && std::ranges::any_of(*in, [&](auto const& v) {
                    return v.is_string() && v.template get<std::string>() == origin;
                });
                if (!source || !input)
                    return std::format(
                        "build.mcpp declared an action whose origin \"{}\" {}.\n"
                        "       mcpp::action::origin(path) names the authored source a `source` "
                        "action's output is a\n"
                        "       transformed copy of, and that file is one of the action's "
                        "inputs (`input(path)`).\n"
                        "       payload: {}", origin,
                        source ? "is not one of its inputs" : "is stated on an action whose role is not source",
                        payload);
            }
        } catch (...) {}
        // A malformed action is a hard error, never a skip: an action that
        // silently does not exist produces a build missing generated sources,
        // and the user is left staring at a "no such file" three edges away.
        return std::format(
            "build.mcpp declared a malformed action.\n"
            "       Every action needs a non-empty `command` and at least one\n"
            "       declared `output` — mcpp fixes the source set during prepare,\n"
            "       so an output whose NAME is unknown cannot be built. A\n"
            "       `prepare` action also needs a non-empty `output_dir`\n"
            "       (mcpp::action::output_dir), the directory its command\n"
            "       populates.\n"
            "       payload: {}", payload);
    }
    return {};
}

// Can a build program's declared output be fed to the compiler?
//
// This used to carry the fifth hand-written extension list — and the ONLY one
// that mentioned `.ixx`, which is how a generated `.ixx` was accepted here and
// then mis-handled by every stage after it. It now asks the classifier with
// the OWNING PACKAGE's table, so "mcpp will compile this" and "mcpp knows what
// this is" are the same question again.
bool is_compilable_output(const fs::path& p, const mcpp::ExtensionTable& t) {
    auto kind = mcpp::classify(p, t);
    return kind != mcpp::SourceKind::Header && kind != mcpp::SourceKind::Other;
}

void prepare_actions(std::vector<mcpp::manifest::BuildAction>& actions,
                     const fs::path& pkgRoot) {
    for (auto& a : actions) {
        auto absolutize = [&](std::vector<std::string>& v) {
            for (auto& p : v) {
                // An engine variable is resolved later, once the plan exists
                // (outputDir depends on the fingerprint). Leave it alone.
                if (p.find("${mcpp.") != std::string::npos) continue;
                p = abs_against(pkgRoot, p);
            }
        };
        absolutize(a.inputs);
        absolutize(a.outputs);
        // The depfile is an OUTPUT-SIDE path — the command WRITES it, ninja
        // reads it back — so it needs the identical anchoring `outputs` gets,
        // for every role, not just Source: left package-relative it would be
        // interpreted relative to the ninja build directory instead of the
        // package root, and the `depfile = ` line the backend emits would
        // simply never match the file the command actually wrote.
        if (!a.depfile.empty() && a.depfile.find("${mcpp.") == std::string::npos)
            a.depfile = abs_against(pkgRoot, a.depfile);
        // Prepare only: the same anchoring, for the same reason -- the
        // directory the command populates and the post-condition the engine
        // checks after that command succeeds (`__action-stamp`, src/cli.cppm)
        // both need it absolute, or a package-relative spelling would be
        // interpreted relative to the ninja build directory instead of the
        // package root it was written against.
        if (!a.outputDir.empty() && a.outputDir.find("${mcpp.") == std::string::npos)
            a.outputDir = abs_against(pkgRoot, a.outputDir);
        // The command's directory (mcpp#708), anchored the same way: a
        // relative spelling names a directory of the package that declared
        // the action (SPEC-007 R2.2), never the build directory.
        if (!a.cwd.empty() && a.cwd.find("${mcpp.") == std::string::npos)
            a.cwd = abs_against(pkgRoot, a.cwd);
        // Nothing is written for a Source action's outputs: the action is the
        // only writer of what it outputs (D6). A placeholder written here was
        // newer than the action's inputs, so a ninja log that recorded the
        // action took it for the generated file (#778), and with an `out_dir`
        // shared by configurations each log thought the other's output
        // current. The generated units enter the scan as declared units
        // (`Modules::declaredUnits`).
    }
}

Mark mark(const mcpp::manifest::Manifest& m) {
    return Mark{ m.buildConfig.cflags.size(),
                 m.buildConfig.cxxflags.size(),
                 m.buildConfig.includeDirs.size(),
                 m.buildConfig.includeDirsAfter.size() };
}

} // namespace mcpp::build::directives
