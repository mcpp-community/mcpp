// mcpp.build.program_protocol — the CONTRACT between mcpp and a `build.mcpp`.
//
// WHY THIS IS ITS OWN MODULE
//
// `mcpp.build.directives` answers "what is a directive" — one row per wire
// name, driving parse / serialize / apply / declared-output / private-fold.
// That is a big table and it grows every time a directive is added.
//
// The three things in this file are a different kind of fact: they are the
// terms both sides agree on BEFORE any directive is exchanged.
//
//   * which wire version is spoken,
//   * when previously written cache entries stop meaning what they said,
//   * how long the program may run.
//
// They have separate consumers — `mcpp.build.hostprogram` stamps the protocol
// version into the bundled `mcpp` module and needs nothing else from the
// directive table; `mcpp.build.build_program` needs the run bound. Splitting
// them out keeps those two from importing the table, and keeps this file
// small enough that changing a protocol term is visibly a protocol change.
//
// Imports `std` and NOTHING else, deliberately: a protocol term that needed
// the manifest, the toolchain or the filesystem to be stated would not be a
// protocol term.
//
// See .agents/docs/2026-08-30-build-mcpp-extensibility-architecture.md §4 and
// .agents/docs/2026-08-11-source-kind-table-and-build-program-timeout.md §4.

export module mcpp.build.program_protocol;

import std;

export namespace mcpp::build::program_protocol {

// ── Protocol version ───────────────────────────────────────────────────────
//
// The wire version this engine speaks. The bundled `mcpp` module announces the
// version it was built against (`mcpp:protocol=<N>`) before main runs, so a
// program and the engine that compiled it always agree — the announcement only
// ever disagrees when a *cached* helper binary outlives an engine change, which
// is precisely the case worth catching.
//
// Bump when the meaning of an existing directive changes, or when a new
// directive is added that a program may rely on. An engine seeing a HIGHER
// number than this must refuse: it cannot know what it is being asked to do,
// and "warn and ignore" would turn that into a silently different build.
// v2 (#359): adds `rerun-if-changed-glob`.
// v5: adds `warning` — the channel a program uses to succeed and still say
// something. A package that calls `mcpp::warning()` does not fail on an
// older engine with a PROTOCOL error; it fails earlier, at the build.mcpp
// COMPILE, because the bundled module that engine ships has no such function.
// That is the same cost `link-script` carried into v3 and is stated here so
// the next reader does not look for a protocol path that never runs.
// v6: adds `flash`, `monitor`, `debug` and `runner-exclusive` — `runner`'s
// three siblings and the claim that a device admits one user at a time. Same
// cost as v5's: a package calling `mcpp::flash()` fails on an older engine at
// the build.mcpp COMPILE, because that engine's bundled module has no such
// function, not through a protocol refusal.
// v7: adds `fact` and `floor` -- the probe channel. A rule package states a
// fact about the machine and the floor it needs of it; the engine compares
// them before compiling. Same cost as v5's: a package calling `mcpp::fact()`
// fails on an older engine at the build.mcpp COMPILE, not through a refusal.
// v8: adds `link-flag` -- the generic linker-flag outlet. `link-lib`,
// `link-search` and `link-script` cover a library, a search path and a layout;
// a flag a program COMPUTED (a generated version script, `--wrap`,
// `--exclude-libs`) had no way out. Same cost as v5's: a package calling
// `mcpp::link_flag()` fails on an older engine at the build.mcpp COMPILE,
// because that engine's bundled module has no such function.
// v9: adds `pack-format` -- the outlet by which a package says which
// distribution format it provides, so `mcpp pack --format <name>` can dispatch
// to it. Same cost as v5's: a package calling `mcpp::provides_pack_format()`
// fails on an older engine at the build.mcpp COMPILE, because that engine's
// bundled module has no such function.
// v10: adds `windows-subsystem` and `windows-entry` -- a named executable's PE
// subsystem and entry function (#618), the build-program form of the
// `[targets.<name>]` keys of the same names. Same cost as v5's: a package
// calling `mcpp::windows_subsystem()` fails on an older engine at the
// build.mcpp COMPILE, because that engine's bundled module has no such function.
// v11: adds `deploy` -- the build-program form of `[runtime] deploy` (#622
// A4): a file this program produced or selected, placed beside the artifact
// at a path relative to the executable. Same cost as v5's: a package calling
// `mcpp::deploy()` fails on an older engine at the build.mcpp COMPILE, because
// that engine's bundled module has no such function.
// v12 (mcpp#701/#702): adds `runtime-search-dir` -- the build-program form of
// `runtime_search_dirs`: a launch-time search directory for a dependency (a
// vcpkg prefix's `bin/`, a Qt SDK's `bin/`, a directory a `prepare` action
// populates) whose location a build.mcpp learns rather than one an author can
// write into TOML. Same cost as v5's: a package calling
// `mcpp::runtime_search_dir()` fails on an older engine at the build.mcpp
// COMPILE, because that engine's bundled module has no such function.
//
// v12 also adds the `prepare` role: construction whose file names are not
// known when the build program runs. Its constants
// (`mcpp::roles::{source, check, object, artifact, prepare}`) and its
// `mcpp::action::output_dir()` method live in the bundled module for the
// same reason `deploy` and `runtime_search_dir` do -- a program that uses
// them fails to COMPILE on an older engine, naming the missing symbol,
// rather than reaching that engine as a string it misreads.
// v13 (mcpp#708): adds `mcpp::action::env(name, value)` and
// `mcpp::action::cwd(dir)` -- the environment and the directory of an
// action's command, which an argv with no shell cannot express. They reach
// the engine as the `env` and `cwd` fields of the `action` payload and are
// omitted when unset, so an action that uses neither serialises to the bytes
// it did under v12 and no cached entry changes meaning. Same cost as v5's: a
// package calling `env()` fails on an older engine at the build.mcpp COMPILE,
// because that engine's bundled module has no such method.
// v14 (mcpp#734): the interface is also named `mcpp.core` (the module `mcpp`
// stays its permanent equivalent), and it states the resolved toolchain's
// build information -- `tool`, `abi_tool`, `tool_env`, `toolset_identity`,
// `msvc_instance_dir`, `ninja_program`, `cxx_runtime`, `msvc_crt_linkage` --
// together with the batched placement and structured diagnostics of the same
// release. No directive of v13 changes spelling, so a program that uses none of
// these serialises to the bytes it did under v13.
// v15 (mcpp#755): sources. `xpkg_program`, `xpkg_source` and `xpkg_request`
// answer where a declared payload comes from (an `[xlings.overrides]` entry,
// the payload, or "pending" for one declared `provision = "on-request"` that
// is not installed yet); `mcpp:xpkg-request=` asks for such a payload,
// `mcpp:decision=` records which tool a plugin runs, `mcpp:toolchain=` states
// the build toolchain from the root's toolchain phase, and `mcpp::phase()`
// says which phase is running. No directive of v14 changes spelling.
// v16 (design 2026-10-26 §24.3): `mcpp:link-start=` -- the symbol every image
// linked over the package is entered at, the build-program form of a target's
// `start`. No directive of v15 changes spelling.
// v17 (SPEC-013 §4.1): the platform's fields a program states -- `link-driver`,
// `link-input`, `artifact-name`, `seal`, `run-host` -- and `mcpp::phase()`
// answering "platform" for a platform's plugin. No directive of v16 changes
// spelling.
// v18: optional action.progress; runtime snapshots carry no graph inputs.
// Old action payloads default to progress=false.
// v19 (design 2026-11-15 N30): `mcpp:pack-program=` -- the program a pack
// format's provider assembles its distributable from, which `mcpp pack` packs
// when no program is named. Same cost as v5's: a package calling
// `mcpp::pack_program()` fails on an older engine at the build.mcpp COMPILE.
// No directive of v18 changes spelling.
// v20 (design 2026-11-19 §8): `mcpp::objects_of(name)` and
// `mcpp::objects_rsp_of(name)` -- the tokens `${mcpp.objects:<name>}` and
// `${mcpp.objects_rsp:<name>}`, a link unit's object list -- and
// `mcpp:undeclared-tool=`, which `dep_bin` states for a tool no edge and no
// feature declares. Same cost as v5's: a package calling `objects_of` fails on
// an older engine at the build.mcpp COMPILE. No directive of v19 changes
// spelling.
// v21 (design 2026-11-21, build programs' inputs §3.7): `mcpp:deprecated=`,
// which a typed reader (`dep_dir`, `dep_linkage`, `dep_bin`, `xpkg_dir`) states
// when it answers a name several dependencies answer by the first. An older
// engine ignores the line with an unknown-directive warning; no directive of
// v20 changes spelling.
// v22 (design 2026-11-27 §3.12.2 two): `mcpp::cps_package`, a package another
// build system installed, declared by its CPS description, on the wire
// `mcpp:cps-package={json}`. The engine reads the description and applies what
// it states as the directives `include-dir`, `cflag`, `cxxflag`, `link-flag`,
// `runtime-search-dir` and `rerun-if-changed`. Same cost as v5's: a package
// using it fails on an older engine at the build.mcpp COMPILE. No directive of
// v21 changes spelling.
// v23 (design 2026-12-28 §2.9): `mcpp::place_products(dir)`, one more directory
// the package's products are placed in, on the wire `mcpp:place-products=<dir>`.
// Same cost as v5's: a package calling it fails on an older engine at the
// build.mcpp COMPILE. No directive of v22 changes spelling.
// v24 (design 2026-12-30, CPS and modules): `mcpp::prebuilt_interface(path)`, a
// module unit of a prebuilt library, on the wire
// `mcpp:prebuilt-interface=<path>`, and `mcpp::source_cxxflag(path, word)`, one
// word of one source's own command, `mcpp:source-cxxflag=<path>\t<word>`. The
// engine states both for a package read by its CPS description. Same cost as
// v5's: a package calling them fails on an older engine at the build.mcpp
// COMPILE. No directive of v23 changes spelling.
// v25 (design 2027-01-01 §7.6): `mcpp::tool_command(pkg, tool)` and
// `mcpp::xpkg_command(pkg, program)`, the words that start a dependency's tool and
// a program of a declared package, where `dep_bin` and `xpkg_dir` give paths. No
// directive. Same cost as v5's: a package calling one fails on an older engine at the
// build.mcpp COMPILE. No directive of v24 changes spelling.
inline constexpr int kProtocolVersion = 25;

// ── Cache-format epoch ─────────────────────────────────────────────────────
//
// Bump ONLY when previously written build.mcpp.cache entries become unusable —
// the record shape changed, or a directive's *interpretation* changed so that
// replaying a cached value would no longer mean what it meant when written.
// Deliberately NOT the mcpp release number: folding the whole version in would
// re-run every build program on every release for nothing. Same discipline as
// mcpp.build.cache_key::kCacheEpoch.
// Epoch 2 (#359): entries gained `glob` records. An engine that does not know
// them would replay a strict subset of the declared inputs and call a stale
// build fresh, which is exactly the silent-wrong-answer this guard exists for.
// Epoch 3 (#703): an `ldflag` value is read into words (SPEC-004 §8), and the
// link directives spell a path as one word. A value an earlier engine cached,
// `-L/opt/my sdk/lib` for instance, would now read as two words.
// Epoch 3 also covers mcpp#702: `decode_action` now refuses an `mcpp:action=` payload
// whose `role` names none of the five the engine knows, where it used to read
// an unrecognised string as `Source` silently. That is an INTERPRETATION
// change on an existing tag (`action`, since v1) rather than a new one: an
// entry cached under epoch 2 could hold such a role and decoded successfully
// then; replaying it through `apply` (which runs no validator) would now
// either refuse or, worse, silently drop the action, neither of which is what
// a fresh run of the SAME build.mcpp would do. Bumping the epoch forces one
// fresh run, which goes through `action_error` and reports exactly what
// changed, instead of a stale entry reinterpreted two ways by two code paths.
inline constexpr int kCacheEpoch = 3;

// ── Run bound ──────────────────────────────────────────────────────────────
//
// How long a build program may RUN before mcpp kills it. The compile is
// deliberately left unbounded — the same asymmetry `mcpp test` settled on
// (run 300s / build 0): a long compile is usually legitimate (a first-run std
// module build is minutes) and killing it produces a baffling failure, while a
// long-running build PROGRAM is usually stuck, and without a bound the whole
// build hangs with no diagnostic at all.
inline constexpr int kDefaultRunTimeoutSecs = 600;

// The environment override, in seconds. `nullopt` means "not set / unusable"
// — a malformed or negative value is ignored rather than fatal, which is the
// behaviour this variable has always had.
//
// Split out from run_timeout() so the PRECEDENCE below is a pure function and
// can be tested without touching the process environment.
std::optional<int> env_timeout_override();

// The effective bound. Precedence, highest first:
//
//   1. `envSecs`       — MCPP_BUILD_PROGRAM_TIMEOUT, this invocation only
//   2. `manifestSecs`  — `[build] build_program_timeout` in the manifest of
//                        the package that OWNS this build.mcpp (its author is
//                        the one who knows how long the generator takes; a
//                        consumer who needs to override reaches for the env
//                        var, which is global for exactly that reason)
//   3. kDefaultRunTimeoutSecs
//
// Zero at any level means "no bound" and is returned as a zero duration, which
// capture_exec_deadline treats as unbounded. `nullopt` and `0` are therefore
// NOT the same thing at either level, which is why both are optionals all the
// way down rather than an int with a sentinel.
//
// Mirrors the precedence `macos_deployment_target` documents (env > manifest >
// built-in default); a second shape for the same idea would be one more thing
// to remember.
std::chrono::milliseconds run_timeout(std::optional<int> envSecs,
                                      std::optional<int> manifestSecs);

// Convenience for callers that have a manifest but no reason to read the
// environment themselves.
std::chrono::milliseconds run_timeout_for(std::optional<int> manifestSecs);

} // namespace mcpp::build::program_protocol

module :private;

import mcpp.invocation;

namespace mcpp::build::program_protocol {

std::optional<int> env_timeout_override() {
    const auto v = mcpp::invocation::get("MCPP_BUILD_PROGRAM_TIMEOUT");
    if (!v) return std::nullopt;
    std::string_view sv(*v);
    int parsed = 0;
    auto r = std::from_chars(sv.data(), sv.data() + sv.size(), parsed);
    if (r.ec != std::errc{} || r.ptr != sv.data() + sv.size()) return std::nullopt;
    if (parsed < 0) return std::nullopt;
    return parsed;
}

std::chrono::milliseconds run_timeout(std::optional<int> envSecs,
                                      std::optional<int> manifestSecs) {
    int secs = kDefaultRunTimeoutSecs;
    if (manifestSecs && *manifestSecs >= 0) secs = *manifestSecs;
    if (envSecs && *envSecs >= 0)           secs = *envSecs;
    return std::chrono::milliseconds(static_cast<long long>(secs) * 1000);
}

std::chrono::milliseconds run_timeout_for(std::optional<int> manifestSecs) {
    return run_timeout(env_timeout_override(), manifestSecs);
}

} // namespace mcpp::build::program_protocol
