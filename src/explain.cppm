// mcpp.explain -- what a code means and what to do about it.
//
// ONE REGISTRY FOR THE THREE KINDS OF CODE a reader meets (design 2026-11-27
// §3.9.2 point 6): the `E` codes of the early resolver, the `MCPP_*` codes of
// JSON diagnostics, and the reason tokens a refusal carries in brackets
// (docs/50). `mcpp explain` answers from it, and from nothing else, so a code
// that is emitted and has no entry is a test failure rather than a question
// nobody can answer. The reason tokens' titles are docs/50's table, read the
// other way round: tests/unit/test_repo_consistency.cpp checks that every token
// of mcpp.build.refusal has an entry here and that docs/50 states each title.
//
// ASCII only: an entry is printed to any console code page.

export module mcpp.explain;

import std;

export namespace mcpp::explain {

enum class Kind { Error, Diagnostic, Reason };

struct Entry {
    std::string_view code;
    Kind             kind;
    std::string_view title;   // what the code means, one sentence
    std::string_view body;    // what to do about it
};

std::span<const Entry> entries();
const Entry* find(std::string_view code);

} // namespace mcpp::explain

module :private;

namespace mcpp::explain {
namespace {

constexpr Entry kEntries[] = {
    // The error codes.
    {"E0001", Kind::Error, "dependency name mismatch",
             "The package at the [dependencies.<key>] path declares another name in its\n"
             "[package].name. Rename the key in the consumer's mcpp.toml, or fix the\n"
             "producer's [package].name."},
    {"E0002", Kind::Error, "module imported but not provided",
             "A source file imports a module no source of the build graph exports. Add\n"
             "the dependency that provides it (mcpp add), or fix the import."},
    {"E0003", Kind::Error, "version constraint unsatisfiable",
             "No published version matches the constraint. `mcpp search <pkg>` lists\n"
             "the versions; loosen the constraint in mcpp.toml."},
    {"E0004", Kind::Error, "toolchain pin mismatch",
             "The [toolchain] pin does not match the toolchain found. Install the pinned\n"
             "one (mcpp toolchain install), or relax the pin."},
    {"E0005", Kind::Error, "build cache corruption",
             "A file a cache entry lists is missing. The entry is treated as a miss and\n"
             "rebuilt, so no output is wrong. `mcpp cache verify` lists the entries and\n"
             "`mcpp cache gc --older-than 0s` reclaims them."},
    {"E0006", Kind::Error, "index requires a newer mcpp",
             "The package index declares ([index].min_mcpp) that its descriptors need a\n"
             "newer mcpp. Upgrade mcpp: mcpp self update. For debugging only:\n"
             "MCPP_INDEX_FLOOR=ignore."},
    // The codes of JSON diagnostics (docs/50).
    {"MCPP_BUILD_FAILED", Kind::Diagnostic,
             "the build did not succeed (`--message-format json`)",
             "The diagnostics before it carry the compiler's errors, located where\n"
             "their messages say; target/.last-result.json keeps the record."},
    {"MCPP_EFFECT_DENIED", Kind::Diagnostic,
             "the run stopped before an effect its caller denied (`--deny`, `--offline`); exit 5",
             "Allow the effect, or prepare beforehand: `mcpp fetch` puts what a build\n"
             "downloads in the home."},
    {"MCPP_CONFIGURATION_FAILED", Kind::Diagnostic,
             "a configuration `mcpp self env --target` asked for cannot be prepared",
             "The message carries the refusal and its reason token; `mcpp explain\n"
             "<token>` describes it."},
    {"MCPP_CONFIGURATION_SOURCES_REFUSED", Kind::Diagnostic,
             "the project's sources would be refused in this configuration; the configuration is still reported",
             "The message names the reason, such as `import std` with no C++ runtime in\n"
             "the graph."},
    {"MCPP_LOCK_WOULD_CHANGE", Kind::Diagnostic,
             "the resolution differs from the project's mcpp.lock, which the command does not write",
             "Run `mcpp build` or `mcpp update` to write the lock, or keep the lock and\n"
             "adjust mcpp.toml."},
    {"MCPP_GENERATED_FILE_NOT_MATERIALIZED", Kind::Diagnostic,
             "a root `[build] generated_files` entry is missing or stale on disk, and the command does not write it",
             "Run `mcpp build` (or `mcpp build --configure-only`) to write it."},
    {"MCPP_OFFLINE_DOWNLOAD_REQUIRED", Kind::Diagnostic,
             "an offline plan needs a download: a toolchain, a package, a git revision or the package index",
             "Run once with the network, or `mcpp fetch` beforehand."},
    {"MCPP_BUILD_DATABASE_NO_PROJECT", Kind::Diagnostic,
             "`mcpp emit build-database` ran outside a project",
             "Run it in a project's directory."},
    {"MCPP_BUILD_DATABASE_PLAN_FAILED", Kind::Diagnostic,
             "a member's plan could not be made",
             "The message carries the refusal and its reason token; `mcpp explain\n"
             "<token>` describes it."},
    {"MCPP_BUILD_DATABASE_PROGRAM_FAILED", Kind::Diagnostic,
             "a package's build program failed; the package is described without its directives",
             "`path` names the build.mcpp; `mcpp build` shows the program's own output."},
    {"MCPP_BUILD_DATABASE_HOST_TOOL_DEFERRED", Kind::Diagnostic,
             "a host tool the plan requests is not in the tool store; describing builds no tool",
             "`mcpp build` builds the tool; the next description uses it."},
    {"MCPP_BUILD_DATABASE_PAYLOAD_DEFERRED", Kind::Diagnostic,
             "a build program asked for an on-request payload; describing installs nothing",
             "`mcpp build` installs the payload; the next description uses it."},
    {"MCPP_BUILD_DATABASE_STD_UNIT_UNDESCRIBED", Kind::Diagnostic,
             "no standard-library build command names its module source, so that unit is not listed",
             "The toolchain's std module is built without a command a database can name;\n"
             "the other units are described."},
    {"MCPP_PACK_FAILED", Kind::Diagnostic,
             "a pack did not succeed (`--message-format json`)",
             "The reason is on standard error; a workspace pack carries one diagnostic\n"
             "per member that failed."},
    {"MCPP_PACK_FORMATS_PLAN_FAILED", Kind::Diagnostic,
             "`mcpp pack --list-formats` could not plan the project",
             "The message carries the refusal; `mcpp build` shows it in full."},
    {"MCPP_SEARCH_FAILED", Kind::Diagnostic,
             "`mcpp search --format json` could not read the indexes",
             "`mcpp index status` shows each index; `mcpp index update` refreshes them."},
    {"MCPP_NETWORK_UNREACHABLE", Kind::Diagnostic,
             "a source the network check asked was not reached, or a download stopped",
             "Check the network or proxy, or choose a mirror: mcpp self config\n"
             "--mirror CN (GitCode) or --mirror GLOBAL (GitHub); a home that reuses\n"
             "the machine's xlings chooses it with xlings config. `mcpp self doctor`\n"
             "checks each source; --verbose lists them."},
    {"MCPP_NETWORK_SLOW", Kind::Diagnostic,
             "downloads gained less than 100 KB/s over 30 s",
             "The download goes on. Check the network or proxy, or choose a mirror:\n"
             "mcpp self config --mirror CN (GitCode) or --mirror GLOBAL (GitHub);\n"
             "a home that reuses the machine's xlings chooses it with xlings config."},
    {"prepare.failed", Kind::Diagnostic,
             "`mcpp why target|platform|flags --format json`: the build could not be prepared",
             "The message carries the refusal and its reason token; `mcpp explain\n"
             "<token>` describes it."},
    {"MCPP_USAGE_UNKNOWN_COMMAND", Kind::Diagnostic,
             "a word names no command at that level",
             "`suggestions` holds the closest commands; `<command> --help` lists them."},
    {"MCPP_USAGE_UNKNOWN_OPTION", Kind::Diagnostic,
             "an option the command does not declare",
             "`suggestions` holds the closest options; `<command> --help` lists them."},
    {"MCPP_USAGE_MISSING_VALUE", Kind::Diagnostic,
             "an option that takes a value was given none",
             "Write the value after the option, or as --option=value."},
    {"MCPP_USAGE_INVALID_VALUE", Kind::Diagnostic,
             "an option's value is not one it takes",
             "The message lists the values it takes."},
    {"MCPP_USAGE_MISSING_ARGUMENT", Kind::Diagnostic,
             "a required argument was not given",
             "`<command> --help` names the arguments."},
    {"MCPP_USAGE_INVALID_ARGUMENT", Kind::Diagnostic,
             "an argument's value is not one it takes",
             "The message lists the values it takes."},
    // The reason tokens of refusals: docs/50's table, in its order.
    {"unknown-target", Kind::Reason,
             "the spelling names no row, and no `(arch, os)` group either",
             "Spell the target as a triple (x86_64-linux-gnu, aarch64-linux-musl,\n"
             "x86_64-windows-gnu) or a target set (openkal, linux-musl).\n"
             "`mcpp toolchain list` lists the targets this host serves."},
    {"ambiguous-request", Kind::Reason,
             "several rows serve this `(arch, os)` and none is the default",
             "Name the whole triple, its environment included (x86_64-linux-gnu or\n"
             "x86_64-linux-musl), instead of the (arch, os) pair."},
    {"compiler-requirement-conflict", Kind::Reason,
             "the graph's required compiler cannot be used here",
             "`mcpp why toolchain` names the requirement and the package that states it.\n"
             "Build with a toolchain that satisfies it (--toolchain, [toolchain] in\n"
             "mcpp.toml), or change the requirement."},
    {"tier-planned", Kind::Reason,
             "the row exists in the vocabulary; nothing is wired yet",
             "This mcpp names the target and does not build it yet. Build for a target\n"
             "that `mcpp toolchain list` shows as served."},
    {"host-cannot-serve", Kind::Reason,
             "no payload here, and no dependency supplied the system",
             "Build on a host that serves the target, add the package that supplies its\n"
             "system, or choose another target."},
    {"capability-pin", Kind::Reason,
             "the row's toolchain is a capability, not a preference; also cl.exe, named for a target of another ABI than Windows' MSVC",
             "The row needs the toolchain it names. `mcpp why toolchain` shows it; build\n"
             "with that toolchain."},
    {"managed-only", Kind::Reason,
             "`--managed-only` met a source that is not the ecosystem's: the message names each one and where it was stated",
             "Replace each source the message names with an ecosystem package, or run\n"
             "without --managed-only."},
    {"payload-override", Kind::Reason,
             "an `[xlings.overrides]` entry names a path that does not exist, a version a requirement refuses, or is stated by a dependency",
             "Correct the path or the version the [xlings.overrides] entry names, or\n"
             "remove the entry; only the project states one, not a dependency."},
    {"payload-request", Kind::Reason,
             "a build program asked for a payload no manifest of this build declares `provision = \"on-request\"`, or asked again in three consecutive runs",
             "Declare the payload with provision = \"on-request\" in the manifest of the\n"
             "package whose build program asks for it."},
    {"lto-export-discovery", Kind::Reason,
             "a PE shared library whose exports are discovered would be compiled by cl.exe into `/GL` objects, which hold no symbol table: `windows_auto_export = true` stated under `lto = true`, or `/GL` written into the flags of a package it links",
             "State the library's exports instead of discovering them, or build it\n"
             "without lto and without /GL."},
    {"local-toolchain", Kind::Reason,
             "a toolchain named by path, or stated by a build program's toolchain phase, cannot be used: no driver, a contradicting family, a missing tool, or `spec` stated with a key only a toolchain named by path has",
             "Point the toolchain at a directory holding a driver of the stated family\n"
             "and every tool, or remove the key only a toolchain named by path takes."},
    {"target-base", Kind::Reason,
             "the target base (`sysroot`) cannot serve this build: a spelling the row does not take, a path that does not exist, a directory that supplies no C library, a C library older than the compiler's runtime requires, a native base without its loader, or a second C library supplier in the graph; the kernel headers: a prebuilt `layers` form on a row or layer that takes none, a payload without the target architecture's headers, no headers to answer the default, or a measurement that contradicts the statement",
             "The message names the part of the base that fails. Name a base that has it\n"
             "(--sysroot, MCPP_SYSROOT, [target.<selector>] sysroot), or none for the\n"
             "target's default."},
    {"convention-unreplaced", Kind::Reason,
             "the convention was overridden and nothing replaced it",
             "State what replaces the convention the project overrode, or remove the\n"
             "override."},
    {"os-mismatch", Kind::Reason,
             "the requested and resolved triples name different systems",
             "Check --target and the [target.<selector>] tables; `mcpp why target` shows\n"
             "how the triple was resolved."},
    {"layer-requirement", Kind::Reason,
             "a package requires a layer the resolution did not give it",
             "`mcpp why deps` names the package that requires the layer. Add the package\n"
             "that supplies it, or choose a target that provides it."},
    {"layer-ordering", Kind::Reason,
             "the five layers do not stack",
             "Replace the supplier the message names as out of order."},
    {"layer-cycle", Kind::Reason,
             "the packages that supply the layers require one another in a circle (a kernel-abi written above a C library under a C library written above a kernel-abi); the message names each package, the layer it supplies and the layer it requires, and carries the token in brackets",
             "Remove one of the requires edges the message names."},
    {"exclusive-capability", Kind::Reason,
             "two packages provide one capability and at least one declared it exclusive",
             "Keep one of the two providers, or pin one with --cap or [capabilities]."},
    {"version-floor-unmet", Kind::Reason,
             "a package requires more of the machine than the machine was declared to have",
             "Declare the machine the target runs on (its OS or C library version) at\n"
             "the floor the package needs, or use a version of the package that needs\n"
             "less."},
    {"accel-mismatch", Kind::Reason,
             "a `[build] sources` entry is constrained to a device set this build does not cover",
             "Build with --accel naming the device the entry is constrained to, or widen\n"
             "the entry's constraint."},
    {"accel-backend-undeclared", Kind::Reason,
             "a `[build] sources` entry names a backend its own package does not list in `[package] accelerators`",
             "List the backend in [package] accelerators of the package whose [build]\n"
             "sources names it."},
    {"device-source-unconsumed", Kind::Reason,
             "a device-kind source reached no action, so nothing compiles it",
             "Add the accelerator backend that compiles the source, or remove it from\n"
             "[build] sources."},
    {"host-module-missing", Kind::Reason,
             "`build.mcpp` imports a module no dependency supplies as a host module",
             "Add the package that supplies the module to [build-dependencies]."},
    {"runtime-closure", Kind::Reason,
             "an image's `DT_NEEDED` is not answered at load time by the file its link read for it: no file on the image's search path answers it, or another file of that name does (2026.11.27.1+)",
             "Ship the library the message names beside the program (mcpp pack --mode\n"
             "vendored), or correct the search path the image states."},
    {"static-tls-image", Kind::Reason,
             "a shared image whose exact `exports` say a host loads it by `dlopen` asks for the static TLS block (`DF_STATIC_TLS`) with more than the C library serves to such an image (2026.11.27.1+)",
             "Build the library with the global-dynamic TLS model, or keep its\n"
             "initial-exec TLS data within what the C library serves."},
    {"soname-collision", Kind::Reason,
             "two shared libraries of one build are loaded by one name, their file name or a stated `soname` (2026.11.27.1+)",
             "Rename one of the two libraries: its file name or its stated soname."},
    {"build-program-unpublished-input", Kind::Reason,
             "`mcpp publish`: the package's build program reads a file its archive does not carry -- one outside the package's directory, or one HEAD does not track (2026.11.21.1+)",
             "Track the file in git inside the package's directory, or stop reading it\n"
             "from the build program."},
    {"agent-skill-doc-unpublished", Kind::Reason,
             "`mcpp publish`: the file `[package] agent_skill_doc` names is not in the package, or HEAD does not track it (2026.12.6.1+)",
             "Write the sheet at the path stated and commit it, or state the file that is."},
    {"companion-too-old", Kind::Reason,
             "a companion stated beside the toolchain (`companions = { binutils = ... }`) is older than the one the toolchain's payload declares (SPEC-006 section 2.9)",
             "Raise the companion's version to the one the toolchain's payload declares,\n"
             "or remove the statement."},
    {"tool-version-conflict", Kind::Reason,
             "two declarations name one xlings package at versions that cannot both hold",
             "Align the two declarations the message names on one version."},
    {"shared-library-cxx-runtime", Kind::Reason,
             "a dependency's C++ shared library in a graph whose C++ runtime is a package, with no private copy stated",
             "State a private copy of the C++ runtime for that library, or link the\n"
             "dependency statically."},
    {"runtime-form-absent", Kind::Reason,
             "`cxx_runtime` states the run-time a process holds once, and the target's run-time has the static form only",
             "Remove the statement, and each image holds a run-time of its own; or take\n"
             "the target's own run-time, which has both forms: no `sysroot = \"source\"`,\n"
             "and no package that supplies the C or the C++ library."},
    {"offline-download-required", Kind::Reason,
             "the run is offline and the plan needs a download: a toolchain, a package, a git revision or the package index; from 2026.11.21.1, with no archive directory named",
             "Run once with the network, or put what the plan needs in the home first:\n"
             "`mcpp fetch`, or `mcpp fetch --from <dir>` on a machine without network."},
    {"artifact-unavailable-offline", Kind::Reason,
             "the run is offline, archive directories are named, and neither they nor the download cache hold an archive the plan needs; the message carries the provider's list",
             "Put the archive the message names in one of the archive directories, or\n"
             "run with the network."},
    {"bundle-older-than-lock", Kind::Reason,
             "`mcpp fetch --from`: the bundle lacks a version `mcpp.lock` records",
             "Write the bundle again with `mcpp fetch --to <dir>` from the current\n"
             "mcpp.lock."},
    {"index-location-named-twice", Kind::Reason,
             "two entries of the effective `[indices]` (a manifest's, or a member's beside its workspace's) name one directory, or one repository at one pin; the message names both and the location",
             "Remove one of the two entries the message names; a member reads its\n"
             "workspace's indexes without restating them."},
    {"environment-declaration", Kind::Reason,
             "`[xlings] subos = { path }` names a project file of xlings that is not there, cannot be read, or whose lock does not satisfy it; mcpp reads the file and its lock and writes neither",
             "Run `xlings install` in the file's directory to bring its lock to it, or\n"
             "name the file that declares the environment."},
    {"dependency-key-identity", Kind::Reason,
             "a dependency key names another identity than the manifest it reaches declares, and the graph holds a second package of that name",
             "The message names both identities and the key to write. A dependency\n"
             "key is the identity the reached manifest declares,\n"
             "`<namespace>.<name> = { path = ... }`; with no second package of the\n"
             "name, a bare key is read as before and warned about."},
    {"provider-unavailable", Kind::Reason,
             "the provider of this home is the machine's xlings, and its program, its handshake against the requirement table, or its home is not there; the message names which and the two ways out",
             "Update or reinstall xlings, or use mcpp's own registry:\n"
             "`mcpp self init --provider builtin` (for one run:\n"
             "MCPP_XLINGS_PROVIDER=builtin). mcpp does not fall back by itself:\n"
             "that would move every payload without anyone deciding."},
    {"provider-home-problem", Kind::Reason,
             "the machine's xlings failed an install in its own home; what it said, `mcpp self doctor` and `mcpp self init --provider builtin` follow",
             "Run the command xlings gave. `mcpp self doctor` checks the provider;\n"
             "`mcpp self init --provider builtin` uses mcpp's own registry."},
    {"provider-payload-unusable", Kind::Reason,
             "a payload of the machine's xlings is still incomplete after its install",
             "Run the repair xlings gave. `mcpp self doctor` checks the provider;\n"
             "`mcpp self init --provider builtin` uses mcpp's own registry."},
    {"provider-not-owned", Kind::Reason,
             "a change of the provider's home (its mirror) was asked without a terminal and without `-y`, and that home is the machine's xlings'; the message names both ways to make it",
             "Confirm it with `mcpp self config --mirror <CN|GLOBAL> -y`, or run the\n"
             "xlings command the message gives. Every program that uses that xlings\n"
             "sees the change."},
    {"self-update-no-xlings", Kind::Reason,
             "`mcpp self update` found no xlings, neither in the home whose store holds this mcpp nor on `PATH`; the message gives the host's xlings installer",
             "Install xlings with the command the message gives for this host, then `xlings install mcpp`."},
    {"self-update-other-channel", Kind::Reason,
             "`mcpp self update` was asked of an mcpp another channel installed; the message names the channel and the steps to an mcpp xlings installs",
             "Update it the way that channel updates its packages, or move to xlings: install xlings, then `xlings install mcpp`."},
    {"package-cycle", Kind::Reason,
             "the dependency graph contains a cycle of packages; the message names its edges",
             "Remove one of the edges the message names."},
    {"program-cxx-runtime-split", Kind::Reason,
             "a program or test that states a self-contained C++ runtime loads a C++ shared library of the build that couples to a shared one",
             "State one C++ runtime contract for the program and the library it loads."},
    {"static-package-in-two-images", Kind::Reason,
             "a static package several images of the build reach, on a target where an image cannot use another image's copy",
             "Make the package a shared library, or link it into one image only."},
    {"c-env-unrealisable", Kind::Reason,
             "the resolved C library's `[c-abi]` declaration has no known realisation for this target, or the resolved compiler cannot carry one out",
             "Choose a C library or a compiler that realises the declared [c-abi]\n"
             "configuration for this target."},
    {"c-env-verification-mismatch", Kind::Reason,
             "the probe compiled with the realised `[c-abi]` configuration disagrees with what was declared",
             "Correct the [c-abi] declaration of the C library package to what the\n"
             "probe measured."},
    {"platform-dependency", Kind::Reason,
             "`[build] platform-dependencies = \"refuse\"` and a package in the graph brings a platform SDK",
             "Remove the package that brings the platform SDK, or allow it:\n"
             "[build] platform-dependencies."},
    {"interface-not-provided", Kind::Reason,
             "a package's `[kernel-abi] requires-interfaces` names an interface the resolved implementation does not provide",
             "Choose a kernel-abi implementation that provides the interface, or remove\n"
             "the requirement."},
    {"apple-sdk-absent", Kind::Reason,
             "the target needs an Apple SDK this machine does not provide; it is located rather than installed, because it is not redistributable",
             "Install Xcode or the Command Line Tools (xcode-select --install); mcpp\n"
             "locates the SDK and does not install it."},
    {"lld-required-absent", Kind::Reason,
             "the target links through lld directly and the resolved toolchain payload ships none",
             "Build with an LLVM toolchain whose payload includes lld."},
    {"host-tool-toolchain", Kind::Reason,
             "`build.mcpp` under a cross `--target` needs a resolvable HOST toolchain and none is set",
             "Install a toolchain for the host (mcpp toolchain install) so that\n"
             "build.mcpp can be built while cross-compiling."},
    {"std-module-precompile", Kind::Reason,
             "the standard library's module could not be precompiled for this configuration",
             "The message carries the compiler's output. `mcpp self doctor` checks the\n"
             "toolchain; `mcpp cache clean --std` drops a damaged module."},
    {"msvc-redist-unavailable", Kind::Reason,
             "an explicit `cxx_runtime = \"toolchain-coupled\"` on an MSVC-ABI row whose toolset has no redistributable directory to stage",
             "Install the toolset's redistributable component, or remove\n"
             "cxx_runtime = \"toolchain-coupled\"."},
    {"crt-declared-under-host-coupled", Kind::Reason,
             "a file of the MSVC C++ runtime is declared beside the program while its contract is host-coupled, under which the system's runtime serves it and no copy is placed",
             "Remove the runtime file from the program's declarations, or state a\n"
             "toolchain-coupled runtime contract."},
    {"platform-not-a-platform", Kind::Reason,
             "the package selected as the target's platform has no `[platform]` section",
             "The package selected as the target's platform (--platform, MCPP_PLATFORM,\n"
             "[target.<selector>] platform, config.toml, the target table) has no\n"
             "[platform] section. Select a platform package, or none: --platform none."},
    {"platform-target-unserved", Kind::Reason,
             "the selected platform does not serve the target: the triple is not among its `targets`, and a host triple is not among its `[platform.hosted] targets`",
             "The platform's [platform] targets (and [platform.hosted] targets) do not\n"
             "name the target being built. Build one of the targets it names, or select\n"
             "another platform under [target.<selector>] platform."},
    {"platform-tool-absent", Kind::Reason,
             "a program the platform's link or seal runs (`okld` for an ok image) is neither built by the graph nor found on this machine",
             "Name the package that builds the tool:\n"
             "  [target.'cfg(platform = \"<name>\")'.tools]\n"
             "  <tool> = \"<package>@<version>\""},
    {"platform-version-group", Kind::Reason,
             "a package of the platform's version group is in the graph at another version, or no release of a platform series admits the build's requests",
             "The platform's [platform.versions] names one version of each package of\n"
             "its family. Select the platform release of the version the graph holds, or\n"
             "write the group's version where the package is requested; `mcpp why` names\n"
             "who requested it."},
    {"platform-phase-directive", Kind::Reason,
             "a platform's plugin stated a directive its phase does not take",
             "A platform's build.mcpp states the platform's build, link and runner\n"
             "fields and the package formats it provides. Move any other directive to a\n"
             "package of the graph."},
    {"library-not-at-hand", Kind::Reason,
             "a library stated by name has no source in a link that a platform drives with `ld.lld`",
             "An artifact linked so has no library of a system. The name is none of the\n"
             "C library's, no file in a directory the build holds, and no library target\n"
             "of a package of the graph. Depend on a package that provides it, or state\n"
             "the library only where a system has it:\n"
             "  [target.'cfg(not(os = \"<os>\"))'.build]\n"
             "  ldflags = [\"-l<name>\"]"},
    {"driver-word-in-link", Kind::Reason,
             "a link statement holds a word that asks a compiler driver for a library, a run-time or a form of link, and a platform starts `ld.lld` for the link itself",
             "`ld.lld` is started for itself, and nothing reads the word. State what it\n"
             "asks for as a dependency, state the word only for the targets a compiler\n"
             "driver links, or write a word of the linker's own as `-Wl,<word>`."},
    {"lock-wait-exceeded", Kind::Reason,
             "another run held a lock past the wait limit (`--lock-wait`, `MCPP_LOCK_WAIT`, `[build] lock_wait`); the message names the holder",
             "Let the run the message names finish and run again, or raise the limit\n"
             "(--lock-wait 10m; 0 does not wait)."},
    {"lock-unavailable", Kind::Reason,
             "the system cannot lock a file mcpp needs: permissions, a read-only or lockless file system, no descriptor left; waiting would not end",
             "Make the directory the message names writable, or move MCPP_HOME or the\n"
             "project to a file system that locks files."},
    {"vcs-unavailable", Kind::Reason,
             "`mcpp new` was asked for a repository and git cannot run",
             "Install git, or create the project without a repository: --vcs none."},
    {"test-output-collision", Kind::Reason,
             "a test program and an executable target of one package write one file; the message names the test's file or directory to rename",
             "Rename the test's file or directory the message names (tests/app.cpp to\n"
             "tests/app_test.cpp, tests/app/ to tests/app_test/), or give the executable\n"
             "target another name. Where the file system does not distinguish case,\n"
             "names that differ only in case are one file."},
    {"product-directory-collision", Kind::Reason,
             "a program or a test of the workspace's own package is the file `bin/<name>`, and a selected member without a namespace has its products in the directory of that name",
             "Give the member a namespace, which then qualifies its directory\n"
             "(bin/<namespace>.<name>/), or rename the program or the test."},
    {"toolchain-has-no-archiver", Kind::Reason,
             "a toolchain named by path has no archiver, in its tree or on PATH",
             "Name the archiver in the [toolchain] table:\n"
             "    default = { path = \"/opt/llvm\", tools = { ar = \"/usr/bin/ar\" } }"},
    {"compiler-without-modules", Kind::Reason,
             "a unit declares or imports a module, and the compiler has no C++ modules (GCC before 14, or a tree's driver that refused a module unit)",
             "Name a toolchain with C++ modules (mcpp toolchain list), point tools.cxx at a\n"
             "driver script that adds the word the driver needs, or build no module units\n"
             "for this target."},
    {"not-a-package-of-mcpp-pack", Kind::Reason,
             "`mcpp emit xpkg --package` was given an archive that `mcpp pack` did not write",
             "Pack the target and describe the archive it writes:\n"
             "    mcpp pack <target> --pkg-format tar\n"
             "    mcpp emit xpkg --package target/dist/<archive> --url <prefix>"},
    {"package-without-description", Kind::Reason,
             "a library package an earlier mcpp wrote carries no mcpp-package.json, which an index entry is written from",
             "Pack it again with this mcpp: mcpp pack <target> --pkg-format tar."},
    {"emit-inside-a-package", Kind::Reason,
             "`mcpp emit xpkg` ran in the directory of a library package, which is not a source tree",
             "Describe the package's archive instead:\n"
             "    mcpp emit xpkg --package <archive> --url <prefix>"},
    {"package-name-form", Kind::Reason,
             "`mcpp emit xpkg --name` was given a word that names no package in an index",
             "A name is letters, digits, '.', '_', '+' and '-', beginning with a letter or a\n"
             "digit; the name of a source package is one segment, without '.'."},
    {"package-built-outside-the-ecosystem", Kind::Reason,
             "the package was built with a toolchain named by path, whose environment no index entry can supply",
             "Deliver it by `path` or `git`, or pack it with a managed toolchain\n"
             "(`[toolchain] default = \"llvm@...\"`)."},
    {"cps-no-matching-package", Kind::Reason,
             "a build program's `mcpp::cps_package` names a package no description in its prefixes matches: none is there, or none is for this build's platform or the requested version",
             "Check that the installation wrote a CPS description (CMake 4.3 or later:\n"
             "install(PACKAGE_INFO), or CMAKE_INSTALL_EXPORTS_AS_PACKAGE_INFO=ON) and that\n"
             "the prefix is the installation's; the message lists every candidate and the\n"
             "field it differs in."},
    {"cps-components-unstated", Kind::Reason,
             "a build program's `mcpp::cps_package` names no component, and the package states no default components",
             "Name the components the build uses: `.component(\"<name>\")`; the message\n"
             "lists the package's components."},
    {"cps-component-not-found", Kind::Reason,
             "a component a `mcpp::cps_package` names, or one of them requires, is not in its package",
             "Correct the name; the message lists the package's components and the\n"
             "component that requires the missing one."},
    {"cps-description-invalid", Kind::Reason,
             "a file a `mcpp::cps_package` reads is not a CPS description, its prefix cannot be found from it, or the list of modules it names cannot be used",
             "The message names the file and what is wrong with it; reinstall the\n"
             "package, or correct its `cps_path`, its `prefix` or the list."},
    {"define-conflict", Kind::Reason,
             "two dependency edges request different values of one assignable macro, and the root did not decide",
             "The message names the macro, each value and the package that wrote it.\n"
             "The root writes one value, on its dependency edge or in\n"
             "[workspace.dependencies]."},
    {"define-decision", Kind::Reason,
             "two decisions of one assignable macro differ",
             "The message names both sites and both values. A decision is an edge\n"
             "of the root, of a selected member, or of [workspace.dependencies].\n"
             "The two decisions are one value."},
    {"define-unknown", Kind::Reason,
             "a dependency edge names an assignable macro the package does not declare",
             "The name is a [defines.<MACRO>] table in the package that owns the\n"
             "macro. An edge writes that name."},
    {"define-value", Kind::Reason,
             "an assignable macro's value is not of its declared type or outside its range",
             "The message names the macro, the value and what the declaration\n"
             "accepts. An integer is a TOML integer; a string or an enum value is\n"
             "a TOML string, and the rendered word contains no whitespace."},
    {"define-owner", Kind::Reason,
             "an assignable macro's declaration is not a finite assignment the package can own",
             "The message names the table. type is integer, string or enum; default\n"
             "is required; suffix is an integer suffix; scope is interface or\n"
             "private. A condition rewrites default, min and max only, and the\n"
             "name is not also a fixed [build] defines entry."},
    {"feature-mutex-group-conflict", Kind::Reason,
             "two consumers request different members of one feature mutex group and no root override decides",
             "The message lists every request grouped by mutex group and suggests\n"
             "an override line. The root, a selected member or [workspace.dependencies]\n"
             "decides with `override = true` and `features = [...]`, or `[decisions.\"<pkg>\"]`."},
    {"feature-mutex-group-decision", Kind::Reason,
             "two root-level decisions select different members of one feature mutex group",
             "The message names both decisions. Write one consistent member across\n"
             "root `override = true` edges, `[workspace.dependencies]` and `[decisions]`."},
    {"feature-mutex-group-unset", Kind::Reason,
             "a `required = true` feature mutex group has no request and no decision",
             "The message lists the group's members and a fix line. Request one\n"
             "member on a dependency edge or decide it with `override = true`."},
    {"feature-mutex-group-gate", Kind::Reason,
             "a member of a gated feature mutex group was requested while its gate feature is inactive",
             "Enable the gate feature together with the group member, or remove\n"
             "the member request."},
    {"feature-mutex-group-owner", Kind::Reason,
             "a `[feature-mutex-groups.*]` declaration violates its ownership or schema rules",
             "Members must be declared features, belong to at most one group, and\n"
             "must not appear in `[features] default` or `implies`. `default` and\n"
             "`required = true` are mutually exclusive, and target rows may only\n"
             "override `default`."},
    {"other", Kind::Reason,
             "a refusal whose branch has not been given a token yet",
             "Read the message: it names the cause and the remedy. Report the case so\n"
             "that its branch gets a token of its own."},
};

} // namespace

std::span<const Entry> entries() { return kEntries; }

const Entry* find(std::string_view code) {
    for (const auto& e : kEntries)
        if (e.code == code) return &e;
    return nullptr;
}

} // namespace mcpp::explain
