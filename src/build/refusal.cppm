// mcpp.build.refusal — the machine-readable identity of a target refusal.
//
// WHY A CODE AND NOT THE SENTENCE.
//
// mcpp refuses a target for several distinct reasons, and every one of them
// leaves the same trace: `prepare_build` returns `std::unexpected(<prose>)`.
// A caller that needs to know WHICH reason has, until now, had exactly one
// option — match the prose. `tests/matrix/scan.sh` did, and so did three e2e
// tests, and the cost was measured on 2026-08-26 within a single session:
// reworded `cannot emit it` to `cannot be emitted by`, and a test that had
// been asserting a refusal silently began asserting nothing.
//
// THE MESSAGE IS STILL A PROMISE. This does not replace it — a refusal that
// does not name the target, the reason and the way out is a defect whether or
// not it carries a code, and the e2e tests keep asserting exactly that. What
// the code replaces is *classification*: "did it refuse, and for which reason"
// is a question with a finite answer set, and a finite answer set should not be
// spelled as a substring search.
//
// ── Why a sink rather than a return type ───────────────────────────────────
//
// `prepare_build` returns `std::expected<BuildContext, std::string>` and it has
// dozens of error returns, of which these are six. Widening the error type
// would touch every consumer of `.error()` to express something only one of
// them reads. `mcpp::diag` settled the same trade-off the same way: a per-run
// sink, written where the fact is known and read where it is needed.
//
// SET IMMEDIATELY BEFORE THE `return`, NEVER EARLIER. A code set at the top
// of a branch that then does not refuse is worse than no code at all: it makes
// a successful build report a reason.

export module mcpp.build.refusal;

import std;

export namespace mcpp::build::refusal {

// ONE CODE PER DECISION, and the decisions are the ones a reader of the
// target matrix has to tell apart. Adding a refusal branch means adding a code
// here — an unnamed branch reports `other`, which is a visible admission
// rather than a silent merge into a neighbouring reason.
enum class Code {
    None,                  // no refusal
    UnknownTarget,         // the spelling names no row, and no (arch, os) group
    AmbiguousRequest,      // several rows serve (arch, os) and none is the default
    // The compiler a package requires cannot be used for this build: the
    // project stated a different one, two packages disagree, the target row
    // names a family that is the only one able to emit it, or no version of the
    // required family exists to use. One code, because what a consumer does
    // about all four is the same — read the message.
    CompilerRequirementConflict,
    TierPlanned,           // the row exists in the vocabulary, nothing is wired
    HostCannotServe,       // no payload here, and no graph supplied the system
    CapabilityPin,         // the row's toolchain is a capability, not a preference; or cl.exe for another ABI
    ConventionUnreplaced,  // the convention was overridden and nothing replaced it
    OsMismatch,            // requested and resolved triples name different systems
    LayerRequirement,      // a package requires a layer the resolution did not give it
    LayerOrdering,         // the five layers do not stack (check_layering)
    LldRequiredAbsent,     // the row links through lld directly and none is here
    HostToolToolchain,     // build.mcpp under a cross target has no host toolchain
    StdModulePrecompile,   // the std module could not be precompiled
    // Two packages provide one capability and at least one of them declared it
    // exclusive. Distinct from CapabilityPin: that one is about SELECTING a
    // provider for a requirement, this one is about two implementations of one
    // interface being in the same link at all.
    ExclusiveCapability,
    // A package requires more of the machine than the machine was declared to
    // have. Distinct from a capability that is missing entirely: here the thing
    // exists and is too old.
    VersionFloorUnmet,
    // A source glob is constrained to a device set this build does not cover.
    // Distinct from VersionFloorUnmet (the machine is too old) and from a
    // prebuilt artifact's tag mismatch (that refusal is about consuming): here
    // the project's own sources ask for a device the build was not told to
    // target.
    AccelMismatch,
    // A source glob names an accelerator backend its own package does not list
    // in `[package] accelerators`. Distinct from AccelMismatch, which is about
    // THIS build's device set: this one is a property of the manifest alone and
    // is refused whether or not the build names any accelerator at all.
    AccelBackendUndeclared,
    // A device-kind source reached no action. The engine has no compile rule
    // for those extensions, so a file the package's build program did not claim
    // is a file nothing compiles -- reported here rather than as the undefined
    // reference it used to become at the link.
    DeviceSourceUnconsumed,
    // `build.mcpp` imports a module no dependency supplies as a host module.
    // Distinct from an ordinary missing dependency: the package may well be in
    // the graph and reaching the target, and still not be compiled for the
    // build program, which is what `host-module = true` asks for.
    HostModuleMissing,
    // Two shared libraries of one build are loaded by one name (their file
    // name or a stated `soname`): the loader loads the first it finds for
    // both (mcpp#975).
    SonameCollision,
    // An image's `DT_NEEDED` is not answered at load time by the file its link
    // read for it: no file answers it, or another file of that name does
    // (design 2026-11-27 §4.1, mcpp#537).
    RuntimeClosure,
    // A shared image that asks for the static TLS block holds more than the
    // C library serves to an image `dlopen` loads, and its exact `exports`
    // say a host loads it that way (mcpp#907).
    StaticTlsImage,
    // Two declarations name one xlings package at versions that cannot both
    // hold. Distinct from VersionFloorUnmet, which is about the machine: this
    // one is about two manifests disagreeing over a tool.
    ToolVersionConflict,
    // An Apple SDK this target needs is not on this machine. Distinct from
    // HostCannotServe, which says no PAYLOAD here produces the target and
    // waits for the graph in case a package supplies the system: an Apple SDK
    // is not redistributable, so no package can supply it and nothing a later
    // step learns changes the answer. Distinct from TierPlanned, which says
    // the row is not wired at all -- these rows are.
    AppleSdkAbsent,
    // A dependency's C++ shared library in a graph whose C++ runtime is a
    // package, with no statement that shared libraries carry a private copy.
    // Distinct from LayerOrdering, which is about the layers not stacking: here
    // they stack, and one image would link with no C++ runtime at all (#641).
    SharedLibraryCxxRuntime,
    // The plan needs something that has to be downloaded -- a toolchain, a
    // package, a git revision, the package index -- and the run is offline
    // (`--offline`, `MCPP_OFFLINE`, or the older `MCPP_NO_AUTO_INSTALL`).
    // Distinct from every other code: nothing is wrong with the project, and
    // one online run fixes it. An editor that plans offline by default tells
    // the two apart by this code (#648).
    OfflineDownloadRequired,
    // The dependency graph contains a cycle of packages. Detected where the
    // graph is resolved, so every cache mode refuses it alike (#649 E6); the
    // build-cache key walk used to be the only place that noticed, and a
    // `--cache=local` build of the same graph went ahead.
    PackageCycle,
    // A program or test whose manifest states a self-contained C++ runtime
    // loads a C++ shared library of the same build that couples to a shared
    // runtime, so the process would hold two C++ runtimes (#646 F3a). Distinct
    // from SharedLibraryCxxRuntime, where the library has none: here both
    // images have one and they are different copies.
    ProgramCxxRuntimeSplit,
    // `cxx_runtime` states a run-time that the process holds once, and the
    // target's run-time has no such form here (SPEC-002 §2.5): its package
    // states the static form alone, or the layers are compiled here.
    RuntimeFormAbsent,
    // A static package is reachable from two images of one build (two shared
    // libraries, or a shared library and the program) on a format whose link
    // or load cannot share one copy between them (#646 F1). Distinct from
    // ExclusiveCapability, which is about two implementations of an interface:
    // here it is one package that has no single image to live in.
    StaticPackageInTwoImages,
    // The resolved `c-abi` provider's `[c-abi]` declaration has no known
    // realisation for this target (design 2026-09-18 §3.2, mapping table
    // §3.3) — `mcpp.toolchain.cenv::realise` returned a refusal, or the
    // resolved compiler is not one this engine can realise it through.
    CEnvUnrealisable,
    // The probe translation unit compiled with the realised `[c-abi]`
    // configuration disagrees with the declaration (design §3.2, "声明被校验，
    // 而不是被信任"): `sizeof(long)`, `__SIZEOF_WCHAR_T__`, or the presence of
    // an environment-identity macro did not match what was declared.
    CEnvVerificationMismatch,
    // A package's `[kernel-abi] requires-interfaces` names an interface the
    // resolved provider's `provides-interfaces` does not list (design
    // 2026-09-20 §5.5). Refused at dependency resolution because that is the
    // earliest time the question can be answered (openkal SPEC 0.14 §6.2);
    // the same build would otherwise reach the answer at the link, naming an
    // undefined symbol rather than the interface and the package.
    InterfaceNotProvided,
    // The suppliers of the target side's layers require one another in a
    // circle (an implementation above a C library beneath a C library built on
    // it): refused at resolution, naming each supplier (design 2026-11-10 E14).
    LayerCycle,
    // `[build] platform-dependencies = "refuse"` and a package in the graph
    // brings a platform SDK dependency (design §6).
    PlatformDependency,
    // An explicit `cxx_runtime = "toolchain-coupled"` on an MSVC-ABI row
    // whose resolved toolset carries no `VC\Redist\MSVC` directory (#718).
    // Distinct from every other CRT-model message: the contract is not
    // downgraded here, because an explicit statement a toolset cannot meet is
    // an error, not a default to fall back from.
    MsvcRedistUnavailable,
    // A file of the MSVC C++ runtime is declared beside the program while the
    // program's contract is host-coupled, under which the system's runtime
    // serves it and no copy is placed from any source (SPEC-006 §3.7, WS1 of
    // the 2026-09-28 design). Distinct from MsvcRedistUnavailable, which is
    // about a toolset that cannot deliver a copy: here a copy is asked for
    // where the contract says there is none.
    CrtDeclaredUnderHostCoupled,
    // Sources (mcpp#755). `--managed-only` met a source that is not the
    // ecosystem's; an override names a path that does not exist, or is stated
    // by a dependency; a build program asked for a payload no manifest
    // declared on request; a toolchain named by path, or stated by the
    // toolchain phase, cannot be used.
    ManagedOnly,
    PayloadOverride,
    PayloadRequest,
    LocalToolchain,
    // The target base (`sysroot`) cannot serve this build: a spelling the row
    // does not take, a path that does not exist, a directory that supplies no
    // C library, a C library older than the compiler's runtime requires, or a
    // native base without its loader (design 2026-10-23). Distinct from
    // LocalToolchain, which is about the compiler: this one is about what it
    // builds against.
    TargetBase,
    // A PE shared library whose exports are discovered (`windows_auto_export`
    // stated `true`, or `/GL` written into its sources' flags) would be
    // compiled by cl.exe into `/GL` objects, which hold no symbol table to
    // discover them from (2026.10.5.2). Distinct from every other code: both
    // statements are the author's, and one of them has to change.
    LtoExportDiscovery,
    // PLATFORMS (SPEC-013). A program a platform's link or seal names --
    // `okld` for an ok image -- is neither built by the graph nor found on
    // this machine. Distinct from LldRequiredAbsent, which is about the
    // toolchain's payload: the tool is the platform's, and its `[platform.tools]`
    // (or `[target.<selector>.tools]`) says which package builds it. Named
    // `image-tool-absent` in 2026.10.26.2, before ok images were a platform.
    PlatformToolAbsent,
    // A library stated by name that a link without a system's libraries has no
    // source of.
    LibraryNotAtHand,
    // A compiler driver's word in the link statement of a link the linker is
    // started for itself, which has no word for it.
    DriverWordInLink,
    // The package selected as the platform has no `[platform]` section.
    PlatformNotAPlatform,
    // The platform does not serve the target: the triple is not among its
    // `targets`, and it has no `[platform.hosted]` for a host triple.
    PlatformTargetUnserved,
    // A package of the platform's version group is in the graph at another
    // version (§8.1).
    PlatformVersionGroup,
    // A platform's build program stated a directive outside its phase's
    // vocabulary (build, link, runner, runners).
    PlatformPhaseDirective,
    // `mcpp publish`: the package's build program read a file its archive does
    // not carry -- one outside the package's directory, or one HEAD does not
    // track -- so the consumer's copy of `build.mcpp` cannot be compiled
    // (design 2026-11-21, build programs' inputs §3.4).
    BuildProgramUnpublishedInput,
    // `mcpp publish`: the file `[package] agent_skill_doc` names is not in the
    // package, or HEAD does not track it, so the archive does not carry the
    // sheet `mcpp info <package> --agent-skill-doc` reads (design 2026-12-06 §4.6.1).
    AgentSkillDocUnpublished,
    // A companion the project states beside its toolchain (`companions =
    // { binutils = … }`) is older than the one the toolchain's payload
    // declares (SPEC-006 §2.9).
    CompanionTooOld,
    // Offline, a payload the home lacks is in none of the local sources --
    // the download cache, the archive directories (`[xlings] archives`).
    // Distinct from OfflineDownloadRequired, where the run has no local source
    // to ask: here it asked them, and the remedy is a bundle with the archive
    // (`mcpp fetch --to` on a machine with a network).
    ArtifactUnavailableOffline,
    // A bundle given to `mcpp fetch --from` was written before the project's
    // mcpp.lock: the lock records versions its index snapshots and archives
    // do not hold.
    BundleOlderThanLock,
    // Two entries of the effective `[indices]` name one location (a directory,
    // or a repository at one pin), so each of its packages would be two
    // candidates of one name. Distinct from a dependency the index lacks: here
    // the index has it twice (design 2026-11-22 §6.2).
    IndexLocationNamedTwice,
    // `[xlings] subos = { path }` names a project file of xlings that cannot be used as it is: it is
    // not there or not readable, or its lock does not satisfy it (design 2026-12-18 §5.7). mcpp reads
    // the file and its lock and writes neither; `xlings install` settles them.
    EnvironmentDeclaration,
    // A lock another process holds was waited for as long as the caller
    // allowed (--lock-wait, MCPP_LOCK_WAIT, [build] lock_wait).
    LockWaitExceeded,
    // A lock file the system cannot lock at all: permissions, a read-only or
    // lockless file system, no descriptor left. Waiting would not end.
    LockUnavailable,
    // `mcpp new --vcs git` made the project, and `git init` could not be
    // done: git is not on PATH, or it failed. The project is kept.
    VcsUnavailable,
    // A test program and an executable target of one package write one file.
    TestOutputCollision,
    // A program of the workspace's own package is the file `bin/<name>`, and a
    // selected member's products are in the directory of that name: the member
    // has no namespace to qualify it by (mcpp#1176).
    ProductDirectoryCollision,
    // A toolchain named by path has no archiver, in its tree or on PATH.
    ToolchainHasNoArchiver,
    // A unit declares or imports a module, and the compiler has no C++
    // modules: GCC before 14, or a tree's driver that refused a module unit.
    CompilerWithoutModules,
    // `mcpp emit xpkg --package` and library packages (design 2026-11-27
    // §3.3.2): an archive `mcpp pack` did not write; a library package an
    // mcpp wrote before it carried its description; the directory of a
    // library package taken for a source tree; a package built with a
    // toolchain named by path, whose environment no index supplies.
    NotAPackageOfMcppPack,
    PackageWithoutDescription,
    EmitInsideAPackage,
    PackageNameForm,
    PackageBuiltOutsideTheEcosystem,
    // A build program's `mcpp::cps_package` (design 2026-11-27 §3.12.2 two):
    // no description of the package in the prefixes matches the build; the
    // declaration names no component and the package states no default; a
    // component named or required does not exist; a file is not CPS.
    CpsNoMatchingPackage,
    CpsComponentsUnstated,
    CpsComponentNotFound,
    CpsDescriptionInvalid,
    // Assignable macros (design 2026-12-08, mcpp 2026.12.9.1).
    DefineConflict,
    DefineDecision,
    DefineUnknown,
    DefineValue,
    DefineOwner,
    // Feature mutex groups (mcpp#1071).
    FeatureMutexGroupConflict,
    FeatureMutexGroupDecision,
    FeatureMutexGroupUnset,
    FeatureMutexGroupGate,
    FeatureMutexGroupOwner,
    // A dependency key that names another identity than the manifest it
    // reaches declares, where the graph holds a second package of that name
    // (design 2026-12-18 D14, mcpp#1088).
    DependencyKeyIdentity,
    // The provider is the machine's xlings (design 2026-12-18 §5.13, D25):
    // its program, its handshake or its home is not there for this run; it
    // answered with a problem of its own home; a payload stays incomplete or
    // unusable after it was installed again; a home-level operation that is
    // that xlings' to do (its mirror, its collection) was asked of mcpp.
    ProviderUnavailable,
    ProviderHomeProblem,
    ProviderPayloadUnusable,
    ProviderNotOwned,
    // `mcpp self update` (design 2026-12-18 §5.15): no xlings to update this mcpp with; this mcpp
    // came through another channel, which updates it.
    SelfUpdateNoXlings,
    SelfUpdateOtherChannel,
    Other,                 // a refusal that has not been given a code yet
};

constexpr std::string_view name(Code c) {
    switch (c) {
        case Code::None:                 return "none";
        case Code::UnknownTarget:        return "unknown-target";
        case Code::AmbiguousRequest:     return "ambiguous-request";
        case Code::CompilerRequirementConflict:
                                         return "compiler-requirement-conflict";
        case Code::TierPlanned:          return "tier-planned";
        case Code::AppleSdkAbsent:       return "apple-sdk-absent";
        case Code::HostCannotServe:      return "host-cannot-serve";
        case Code::CapabilityPin:        return "capability-pin";
        case Code::ConventionUnreplaced: return "convention-unreplaced";
        case Code::OsMismatch:           return "os-mismatch";
        case Code::LayerRequirement:     return "layer-requirement";
        case Code::LayerOrdering:        return "layer-ordering";
        case Code::LldRequiredAbsent:    return "lld-required-absent";
        case Code::HostToolToolchain:    return "host-tool-toolchain";
        case Code::StdModulePrecompile:  return "std-module-precompile";
        case Code::ExclusiveCapability:  return "exclusive-capability";
        case Code::VersionFloorUnmet:    return "version-floor-unmet";
        case Code::AccelMismatch:        return "accel-mismatch";
        case Code::AccelBackendUndeclared:
                                         return "accel-backend-undeclared";
        case Code::DeviceSourceUnconsumed:
                                         return "device-source-unconsumed";
        case Code::HostModuleMissing:    return "host-module-missing";
        case Code::SonameCollision:      return "soname-collision";
        case Code::RuntimeClosure:       return "runtime-closure";
        case Code::StaticTlsImage:       return "static-tls-image";
        case Code::ToolVersionConflict:  return "tool-version-conflict";
        case Code::SharedLibraryCxxRuntime:
                                         return "shared-library-cxx-runtime";
        case Code::OfflineDownloadRequired:
                                         return "offline-download-required";
        case Code::PackageCycle:         return "package-cycle";
        case Code::ProgramCxxRuntimeSplit:
                                         return "program-cxx-runtime-split";
        case Code::RuntimeFormAbsent:    return "runtime-form-absent";
        case Code::StaticPackageInTwoImages:
                                         return "static-package-in-two-images";
        case Code::CEnvUnrealisable:     return "c-env-unrealisable";
        case Code::CEnvVerificationMismatch:
                                         return "c-env-verification-mismatch";
        case Code::InterfaceNotProvided: return "interface-not-provided";
        case Code::LayerCycle:           return "layer-cycle";
        case Code::PlatformDependency:   return "platform-dependency";
        case Code::MsvcRedistUnavailable:
            return "msvc-redist-unavailable";
        case Code::CrtDeclaredUnderHostCoupled:
            return "crt-declared-under-host-coupled";
        case Code::ManagedOnly:          return "managed-only";
        case Code::PayloadOverride:      return "payload-override";
        case Code::PayloadRequest:       return "payload-request";
        case Code::LocalToolchain:       return "local-toolchain";
        case Code::TargetBase:           return "target-base";
        case Code::LtoExportDiscovery:   return "lto-export-discovery";
        case Code::PlatformToolAbsent:   return "platform-tool-absent";
        case Code::LibraryNotAtHand:     return "library-not-at-hand";
        case Code::DriverWordInLink:     return "driver-word-in-link";
        case Code::PlatformNotAPlatform: return "platform-not-a-platform";
        case Code::PlatformTargetUnserved:
                                         return "platform-target-unserved";
        case Code::PlatformVersionGroup: return "platform-version-group";
        case Code::PlatformPhaseDirective:
                                         return "platform-phase-directive";
        case Code::BuildProgramUnpublishedInput:
                                         return "build-program-unpublished-input";
        case Code::AgentSkillDocUnpublished:
                                         return "agent-skill-doc-unpublished";
        case Code::CompanionTooOld:      return "companion-too-old";
        case Code::ArtifactUnavailableOffline:
                                         return "artifact-unavailable-offline";
        case Code::BundleOlderThanLock:  return "bundle-older-than-lock";
        case Code::IndexLocationNamedTwice:
                                         return "index-location-named-twice";
        case Code::EnvironmentDeclaration:
                                         return "environment-declaration";
        case Code::LockWaitExceeded:     return "lock-wait-exceeded";
        case Code::LockUnavailable:      return "lock-unavailable";
        case Code::VcsUnavailable:       return "vcs-unavailable";
        case Code::TestOutputCollision:  return "test-output-collision";
        case Code::ProductDirectoryCollision: return "product-directory-collision";
        case Code::ToolchainHasNoArchiver: return "toolchain-has-no-archiver";
        case Code::CompilerWithoutModules: return "compiler-without-modules";
        case Code::NotAPackageOfMcppPack: return "not-a-package-of-mcpp-pack";
        case Code::PackageWithoutDescription: return "package-without-description";
        case Code::EmitInsideAPackage:   return "emit-inside-a-package";
        case Code::PackageNameForm:      return "package-name-form";
        case Code::PackageBuiltOutsideTheEcosystem: return "package-built-outside-the-ecosystem";
        case Code::CpsNoMatchingPackage: return "cps-no-matching-package";
        case Code::CpsComponentsUnstated: return "cps-components-unstated";
        case Code::CpsComponentNotFound: return "cps-component-not-found";
        case Code::CpsDescriptionInvalid: return "cps-description-invalid";
        case Code::DefineConflict:       return "define-conflict";
        case Code::DefineDecision:       return "define-decision";
        case Code::DefineUnknown:        return "define-unknown";
        case Code::DefineValue:          return "define-value";
        case Code::DefineOwner:          return "define-owner";
        case Code::FeatureMutexGroupConflict: return "feature-mutex-group-conflict";
        case Code::FeatureMutexGroupDecision: return "feature-mutex-group-decision";
        case Code::FeatureMutexGroupUnset:    return "feature-mutex-group-unset";
        case Code::FeatureMutexGroupGate:     return "feature-mutex-group-gate";
        case Code::FeatureMutexGroupOwner:    return "feature-mutex-group-owner";
        case Code::DependencyKeyIdentity:     return "dependency-key-identity";
        case Code::ProviderUnavailable:       return "provider-unavailable";
        case Code::ProviderHomeProblem:       return "provider-home-problem";
        case Code::ProviderPayloadUnusable:   return "provider-payload-unusable";
        case Code::ProviderNotOwned:          return "provider-not-owned";
        case Code::SelfUpdateNoXlings:        return "self-update-no-xlings";
        case Code::SelfUpdateOtherChannel:    return "self-update-other-channel";
        case Code::Other:                return "other";
    }
    return "other";
}

// Written by `prepare_build`'s refusal sites; read by the machine-readable
// output layer. `record` is what a refusal site calls; `take` reads and clears,
// so a later successful run cannot inherit an earlier run's reason.
void record(Code c);
Code take();
// The members, by their roots, a plan of several was refused for: a plan without
// one of them is not refused for this. Those of `package-cycle` are the packages
// whose own `[dev-dependencies]` close the circle, since the tests of a package
// are built only where it is selected; that of `product-directory-collision` is
// the member whose directory is a file.
struct Members {
    Code code = Code::None;
    std::vector<std::filesystem::path> roots;
};
void record_members(Code c, std::vector<std::filesystem::path> roots);
Members take_members();
// The reason of a refusal that happened: the code its site recorded, else `other`, a refusal
// whose branch has no token yet -- never `none` beside a refusal. Taken as `take` is, and
// `other` is recorded as used, as a site's own code is.
Code take_refused();

// Every code a refusal site can record, `other` included and `none` not: the reasons of
// `mcpp emit surface` (design 2026-11-20 §5.16).
std::vector<Code> codes();

} // namespace mcpp::build::refusal

module :private;

import mcpp.effects;
import mcpp.surface;

// ── implementation ──────────────────────────────────────────────────────────

namespace mcpp::build::refusal {
namespace {
// `thread_local`: `prepare_build` recurses for nested host sub-builds, and
// those run on the calling thread — but a build program's own sub-build must
// not leave its refusal behind for the outer one. Same thread, so the sink is
// shared deliberately; the outer refusal is recorded last and wins, which is
// the one the user was asking about.
thread_local Code g_last = Code::None;
thread_local Members g_members;
} // namespace

void record(Code c) {
    g_last = c;
    mcpp::surface::exercised(mcpp::surface::kReason, name(c));
    // Needing a download offline is the run stopping before a denied effect:
    // `--offline` is `--deny network`, and the process exits 5 (design
    // 2026-10-26 D23).
    if (c == Code::OfflineDownloadRequired || c == Code::ArtifactUnavailableOffline)
        mcpp::effects::note_effect_refused("network", "a download is required");
}

Code take() { Code c = g_last; g_last = Code::None; return c; }

void record_members(Code c, std::vector<std::filesystem::path> roots) {
    record(c);
    g_members = {c, std::move(roots)};
}

Members take_members() { return std::exchange(g_members, {}); }

Code take_refused() {
    if (const Code c = take(); c != Code::None) return c;
    mcpp::surface::exercised(mcpp::surface::kReason, name(Code::Other));
    return Code::Other;
}

std::vector<Code> codes() {
    std::vector<Code> out;
    for (int i = static_cast<int>(Code::None) + 1; i <= static_cast<int>(Code::Other); ++i)
        out.push_back(static_cast<Code>(i));
    return out;
}

} // namespace mcpp::build::refusal
