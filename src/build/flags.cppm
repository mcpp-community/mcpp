// mcpp.build.flags — shared compile/link flag computation.
//
// Extracts all flag logic from ninja_backend.cppm into a single point
// of truth so both the ninja backend and compile_commands.json emitter
// (and future backends) share identical flag sets.
//
// See .agents/docs/2026-05-12-compile-commands-design.md.

export module mcpp.build.flags;

import std;
import mcpp.build.distribution;
import mcpp.build.plan;
import mcpp.build.runtime_placement;
import mcpp.pack.binfmt;
import mcpp.manifest.types;
import mcpplibs.os.platform;
import mcpp.toolchain.platform;
import mcpp.toolchain.detect;
import mcpp.toolchain.dialect;
import mcpp.toolchain.model;

export namespace mcpp::build {

// The names `words` give the linker to find, behind `-Wl,` or not: `-l<name>`, `-l <name>`, `--library=<name>`,
// `--library <name>`. One that states its file (`-l:<file>`) is no name.
std::vector<std::string> named_libraries(const std::vector<std::string>& words);
// `words`, as the linker takes them, without those that name a library of `names`.
std::vector<std::string> without_libraries(const std::vector<std::string>& words,
                                           const std::set<std::string>& names);
// The directories in which `words` have the linker search, however each spells it; a relative one is of `root`.
std::vector<std::filesystem::path> searched_directories(const std::filesystem::path& root,
                                                        const std::vector<std::string>& words);
// Whether a directory of `dirs`, or an action of the plan, has `lib<name>.a` or `lib<name>.so`.
bool library_at_hand(const BuildPlan& plan, std::span<const std::filesystem::path> dirs, const std::string& name);
// Whether an entry of `[runtime] libraries` is a word or a file, and not a name for `-l` to find.
bool names_its_file(const std::string& library);
// A word of `words` that asks a compiler driver for a library, a run-time or a form of the link, or empty: a link the
// linker is started for itself (`[platform.link] driver = "lld"`) has no driver to answer it.
std::string driver_only_word(const std::vector<std::string>& words);

struct CompileFlags {
    std::string cxx;                  // full cxxflags string
    std::string cc;                   // full cflags string
    std::string as;                   // asm-safe subset for .S/.s via the C driver
    std::string nasm;                 // NASM global flags (.asm; own spelling)
    std::string ld;                   // ldflags string
    // True when the link line carries the empty graph sysroot (#696): an ELF
    // link over a graph-supplied C library, by clang. The backend creates the
    // directory, and the hermetic check then holds every `-L` on that link to
    // the store, the build directory and the graph's own package roots.
    bool        graphLinkIsolated = false;
    // The same link line for a unit with NO C++ in it (mcpp#426). Linking a
    // pure-C library with the C++ driver gave it `NEEDED libstdc++.so.6`,
    // `libm.so.6` and `libgcc_s.so.1` with not one symbol referencing them —
    // measured: the C driver leaves exactly `libc.so.6`.
    //
    // Produced in the SAME expression as `ld`, with only the C++ runtime
    // tokens elided, so `ld` itself is unchanged by construction rather than
    // by testing. Swapping the driver alone is not enough: `-lstdc++exp` is
    // named explicitly and would survive it.
    std::string ldC;
    // The LAST-RESORT run-time search path (today: the SubOS library view).
    // NOT part of `ld`, and that is the whole point: `ld` is rendered BEFORE
    // the per-unit flags, and the per-unit flags are where the artifact's own
    // directory (`$ORIGIN`) lives. Emitted here it outranked `$ORIGIN`, so an
    // artifact loaded a different build of a library than it linked against.
    // It reaches the line through `link_line::UnitTail::runtimeFallback`.
    std::string ldRuntimeFallback;
    // The run-time search directories packages publish (`runtime_search_dirs`), ELF. Not part of
    // `ld` for the reason `ldRuntimeFallback` is not: `ld` precedes the per-unit flags, where
    // `$ORIGIN` lives, and a farm that carries a SONAME the artifact was linked against from
    // `$ORIGIN` (compat.glx-runtime's `libX11.so.6`) outranked it. It reaches the line through
    // `link_line::UnitTail::runtimeProviders`, after `$ORIGIN` and before the SubOS view.
    std::string ldRuntimeProviders;
    // The link words that name the island's C++ runtime (design 2026-10-26
    // §6.3), placed after the build's own runtime in each C++ unit's tail.
    std::string ldForeignRuntime;
    // The files the user's link flags name by absolute path (a prebuilt
    // archive, an object): inputs of every link that carries the flags, so a
    // changed archive relinks (design 2026-10-30 part 2 §25.3 C1; it did not,
    // and the clangd probe deleted its image to take a new archive).
    std::vector<std::filesystem::path> ldFileInputs;
    // The word that asks the linker for the files it read, written on every
    // link edge with `depfile = $out.d` (SPEC-004 §8.1); empty where the
    // linker writes no such report, and those links have only the inputs
    // above.
    std::string linkReport;
    // `trim_paths` (mcpp#844): the rendered prefix map of each package, by
    // `CompileUnit::packageName`, appended to that package's C and C++ units.
    // Empty on cl.exe, which has no such switch.
    std::map<std::string, std::string, std::less<>> trimByPackage;
    // A compile-command prefix stated with a toolchain named by path
    // (`launcher = "ccache"`, mcpp#755): written in front of the compiler in
    // the build graph, and not into the compile database, whose consumers
    // want the driver.
    std::string launcher;
    std::filesystem::path cxxBinary;  // g++ / clang++ / cl.exe
    std::filesystem::path ccBinary;   // gcc / clang (derived; cl.exe = same)
    std::filesystem::path arBinary;   // ar / llvm-ar / lib.exe (empty → PATH)
    // False for an archiver that reads `@file` as a member's name (a tree named
    // by path, probed; design 2026-11-27 §3.1.2): mcpp expands the response
    // file and archives in batches (`link-output --expand`).
    bool archiverTakesResponseFiles = true;
    std::filesystem::path ldBinary;   // link.exe (SeparateLinker dialects only)
    // THE LINK IS DRIVEN BY THIS BINARY INSTEAD OF BY THE COMPILER, AND
    // WHEN IT IS SET THE WHOLE FLAG VOCABULARY CHANGES WITH IT.
    //
    // Empty everywhere except a freestanding target whose row carries an
    // `lldEmulation` — today `x86_64-none-elf`, where clang delegates the link
    // to the host's `g++`. `ld`/`ldC` then hold LINKER flags rather than driver
    // flags: `-Map=` and not `-Wl,-Map=`, `-m elf_x86_64` and not `--target=`.
    // A caller that mixes the two gets a diagnostic from the linker naming a
    // flag the reader never wrote.
    std::filesystem::path ldDriver;
    std::string sysroot;              // --sysroot=... (for ninja ldflags)
    std::string bFlag;                // -B<binutils> (for ninja ldflags)
    bool staticStdlib = true;
    std::string linkage;  // "static" or ""
    // Per-link-unit C++ runtime flags, indexed by dist::Role. EVERY platform
    // routes through here now (`-static-libstdc++`, MinGW's `-static`, macOS's
    // `-load_hidden` archives): the channel has to be per-unit because two
    // roles in one build may hold different contracts, which is precisely what
    // `static_stdlib = false` could not express for test binaries before #336.
    // Produced by exactly one call to `dist::resolve` per role.
    std::array<std::string, mcpp::build::dist::kRoleCount> ldStdlibByRole{};
    // The same, for a link unit with no C++ in it (mcpp#426). Comes from the
    // contract table's own `unitFlagsC`, so "is this flag a C++ decision" is
    // answered where the flag is written.
    std::array<std::string, mcpp::build::dist::kRoleCount> ldStdlibCByRole{};
    // The contract each role actually got (after any degradation).
    std::array<mcpp::build::dist::Contract,
               mcpp::build::dist::kRoleCount> contractByRole{};
    // Was the Distributable role's contract WRITTEN, or is
    // `contractByRole[Distributable]` a default `role_contracts` picked
    // (`msvc_abi_default_contract` on the MSVC ABI)? `mcpp pack` reads this
    // to tell "the manifest asked for toolchain-coupled" from "nobody asked
    // and the row happened to default to it" — only the first survives an
    // explicit `--mode system` (#718).
    bool programCxxRuntimeStated = false;
    // macOS + self-contained: link units need the initializer-ordering shim
    // object prepended to their inputs (issue #336).
    bool needsStreamInitShim = false;
    // EVERY FILE BESIDE THE PROGRAM, DECIDED ONCE (SPEC-006 §3.7, SPEC-007
    // R4.3). The plan lists the candidates -- declared deploys and the DLLs of
    // the runtime search directories -- and this is
    // mcpp.build.runtime_placement's answer over them together with the
    // selected toolset's C++ runtime, under the contract this function
    // resolves. The backend's stage edges, `mcpp run`/`mcpp test`'s carried
    // files and `mcpp pack` all read this list; none of them decides again.
    //
    // Resolved HERE because the contract is resolved here, per role, and the
    // contract governs which kind of file may be placed: under host-coupled no
    // copy of the C++ runtime is placed from any source.
    //
    // A whole-BUILD list, not a per-role one, and that is a property of the
    // format rather than a simplification: a PE artifact resolves a DLL from
    // its own directory, so one directory holds one answer.
    //
    // The toolset's runtime DIRECTORY is `Toolchain::msvcRedistDir`, which is
    // what keeps `debug_nonredist\` (vcruntime140d.dll & friends, NOT
    // redistributable) out of the list.
    std::vector<BuildPlan::DeployFile> runtimeDeploy;
    // What the resolver has to say, once: a dependency that ships the C++
    // runtime (a packaging fault), a newer set chosen over the toolset's, an
    // unreadable version (notes); a declared runtime file older than the
    // toolset's (warnings, D2); a declared runtime file under host-coupled
    // (errors, refused at planning by `prepare/plan.cpp`).
    std::vector<std::string> runtimeNotes;
    std::vector<std::string> runtimeWarnings;
    std::vector<std::string> runtimeErrors;
    // The rule the contract gave the C++ runtime's names, as the resolver read
    // it: "not-applicable", "carry", "system" or "static". `mcpp place-dlls`
    // and `mcpp pack` apply the same rule to the names they see later.
    std::string runtimeCrtPolicy = "not-applicable";
    // The C++ runtime set placed beside the program, for resolution.json.
    std::string runtimeCrtVersion;
    std::string runtimeCrtKind;
    // Non-empty when a requested contract could not be honored. The caller
    // MUST surface these — a silent downgrade is the failure mode this whole
    // model exists to prevent. Emitted once by the backend, not here, because
    // compute_flags runs twice per build (ninja + compile_commands).
    std::vector<std::string> diagnostics;

    const std::string& ldStdlibFor(mcpp::build::dist::Role r) const {
        return ldStdlibByRole[static_cast<std::size_t>(r)];
    }
    const std::string& ldStdlibCFor(mcpp::build::dist::Role r) const {
        return ldStdlibCByRole[static_cast<std::size_t>(r)];
    }
};

// `ElfLinker`: the words for a linker run by itself (a platform's direct link),
// which takes its own spelling where `Elf`'s is a driver's `-Wl,`.
enum class LinkIntentFlavor { Elf, MachO, PeGnu, PeMsvc, Wasm, ElfLinker };

// Spell a provider-neutral LinkIntent for one output format.  Kept pure so
// every platform contract can be asserted on every CI host.  deployFiles are
// intentionally absent: the backend emits copy edges, never linker flags.
//
// `withRuntimeSearch = false` leaves out the `-Wl,-rpath` of `runtimeSearchDirs` for the
// caller that places them itself (ELF: after `$ORIGIN`, see `render_runtime_search_dirs`).
std::string render_link_intent_flags(
    const mcpp::manifest::LinkIntent& intent,
    LinkIntentFlavor flavor,
    bool withRuntimeSearch = true);

// The `-Wl,-rpath` words of `intent.runtimeSearchDirs` alone, for an ELF or Mach-O link.
std::string render_runtime_search_dirs(
    const mcpp::manifest::LinkIntent& intent,
    LinkIntentFlavor flavor);

CompileFlags compute_flags(const BuildPlan& plan);
// A foreign build inherits target configuration, not the consuming
// package's link inputs (which may be outputs of that foreign build).
CompileFlags compute_build_contract_flags(const BuildPlan& plan);

// The object format the TARGET produces (#647 E3). One derivation, read by
// `compute_flags` for the runtime contract table and the link-line shape, and
// by the build information a build program receives (#734 E2).
dist::Format target_object_format(const mcpp::toolchain::Toolchain& tc);

// Which images of the plan load a shared library that shares the process's
// run-time, and the contract of every role with that known: the one derivation
// `compute_flags` renders, the refusals before compiling read, and the choice
// of the run-time's form follows (`BuildPlan::builtRuntime`).
dist::CxxSharedLoad cxx_shared_load_of(const BuildPlan& plan);
dist::RoleContracts role_contracts_of(const BuildPlan& plan);

// THE SDK THE LINK NAMES with `-isysroot`, or empty when it names none. One
// answer, read by the macOS link line and by the build programs
// (`MCPP_TARGET_SDK`): a package that supplies a stub of a system library asks
// whether the system's own is on the link, which only this decides. A Mach-O
// link on a macOS host names one -- the located Apple SDK of a cross row, a
// base stated as an Apple SDK, or the machine's SDK -- whichever party supplies
// the C library; any other link names none.
std::filesystem::path link_sdk(const mcpp::toolchain::Toolchain& tc);

// #734 E2: the C++ runtime contract of the package's programs as the manifest
// states it or its default gives it, spelled as `cxx_runtime` is written; and
// on the MSVC ABI the CRT linkage that contract compiles with ("static" or
// "dynamic"; empty off that ABI). Read by the build information before any
// plan exists, from the same producers `compute_flags` reads, so a plugin that
// builds foreign code for the program agrees with it. The one input a plan
// adds -- whether an ELF program loads a C++ shared library of this build --
// does not change the MSVC answer and is not known here.
std::string program_cxx_runtime(const mcpp::manifest::Manifest& m,
                                const mcpp::toolchain::Toolchain& tc);
std::string program_msvc_crt_linkage(const mcpp::manifest::Manifest& m,
                                     const mcpp::toolchain::Toolchain& tc);

// WHAT A RANGE OF A LIBRARY PACKAGE SAYS OF A VERSION (SPEC-014 §4.9), written by the pack and asked by the build
// that takes the package: the first `parts` parts of a version; of the C++ standard library its major version, and of
// Microsoft's the toolset's `14.<N>`, whose library has names that an earlier one lacks.
std::string range_version(std::string_view version, int parts);
std::string stdlib_range_version(const mcpp::toolchain::Toolchain& tc);

// THE OPTIMIZATION LEVEL A BUILD REALISES, STATED ONCE (#694).
//
// `compute_flags` spells it and the `Finished` line names it. There used to be
// two answerers: the line read the declared level, while the compile took a
// branch keyed on the target triple that replaced every non-zero level with
// `-Og` on `*-linux-musl`. That branch was a workaround for one musl-gcc 15.1.0
// internal compiler error, it reached clang as well, and it set the level of
// mcpp's own Linux release binaries; its trigger no longer reproduces on any
// available input (.agents/docs/2026-09-25-issues-693-696-triage-and-repair-plan.md
// §3.2). A defect of one toolchain version is answered by the version pin or
// by a project's own per-file flags, never by the engine replacing a declared
// value. An empty level is `0`: the old spelling rendered it as a bare `-O`,
// which GCC reads as `-O1`, while the line called it unoptimized.
std::string realised_opt_level(const mcpp::manifest::BuildConfig& bc);

// Whether `realised_opt_level` names an optimizing level.
bool realises_optimization(const mcpp::manifest::BuildConfig& bc);

// The profile as `Finished` describes it: `optimized` or `unoptimized` by the
// realised level, then `+ debuginfo` and `+ lto` when they are on. The full
// path states it from the plan it built, and the step record's header carries
// it for the fast path, which has no plan (build output design revision 3,
// §7.3): both read this one function.
std::string profile_descriptor(const mcpp::manifest::BuildConfig& bc);

// The sysroot of an ELF link over a graph-supplied C library: an empty
// directory inside the build directory, so the driver derives no library
// search from the host (#696). `compute_flags` names it and the backend creates
// it; the link-failure advice recognises it by `kGraphLinkSysrootDir`.
inline constexpr std::string_view kGraphLinkSysrootDir = "graph-sysroot";
std::filesystem::path graph_link_sysroot(const std::filesystem::path& outputDir);

// ── Which link line a (host, target) pair takes (#647 E3) ─────────────────
//
// THE HOST DOES NOT DECIDE THIS ALONE. Three of the link branches describe a
// link on this machine's own platform family: `link.exe` for the MSVC dialect,
// `-fuse-ld=lld` without a payload model for a PE, and the Apple SDK line
// (`-isysroot`, the deployment floor) for a Mach-O. They used to be selected by
// `if constexpr` on the HOST, which was the same question while each host built
// only for its own family. An Android row built on a macOS host is the first
// target that separated them, and the Apple line it received had no
// `--target`, so `-fuse-ld=lld` selected `ld64.lld` for an ELF object:
//
//     ld64.lld: error: unknown argument '-soname'
//
// The generic branch is the one that consumes `link_toolchain_flags`, where
// the target is named. Every target a host branch does not describe takes it.
//
// The Windows host once kept its PE line for a GCC that names its target by its
// own prefix (the canadian cross to x86_64-linux-musl). That line asks for
// `-fuse-ld=lld`, which such a payload does not hold -- its linker is GNU ld --
// so the driver took whatever `ld.lld` was on PATH: another LLVM's, built
// without zlib, refused every link with debug information
// (`--compress-debug-sections`), and a machine without one has no linker at all.
enum class LinkHost  { Linux, MacOS, Windows };
enum class LinkShape { MsvcLinkExe, PeLld, AppleSdk, Generic };

LinkShape link_shape(LinkHost host, mcpp::build::dist::Format targetFormat,
                     bool msvcDialect);

// The host this binary was built for, in `link_shape`'s vocabulary.
constexpr LinkHost current_link_host() {
    return (mcpplibs::os::host() == mcpplibs::os::platform::windows)            ? LinkHost::Windows
         : mcpp::toolchain::platform::needs_explicit_libcxx() ? LinkHost::MacOS
                                                 : LinkHost::Linux;
}

// The kind → role map. One line of policy, in one place: a test binary runs on
// the build machine and is then thrown away; an archive embeds no runtime at
// all; everything else leaves this machine. Backends ask this, never the kind.
constexpr mcpp::build::dist::Role role_of(LinkUnit::Kind k) {
    switch (k) {
        case LinkUnit::TestBinary:    return mcpp::build::dist::Role::Test;
        case LinkUnit::StaticLibrary: return mcpp::build::dist::Role::Intermediate;
        // A shared library leaves this machine too, but it is LOADED INTO a
        // process that already has a C++ runtime rather than being one. That
        // is a different contract, not a different flavour of the same one —
        // sharing `Distributable` with executables is what let a .so publish
        // a whole static libstdc++ and take over the executable's runtime.
        case LinkUnit::SharedLibrary: return mcpp::build::dist::Role::SharedLibrary;
        case LinkUnit::Binary:        break;
    }
    return mcpp::build::dist::Role::Distributable;
}

// Return the linker flag that pulls in libatomic, or "" when it should be
// omitted. libatomic carries the out-of-line __atomic_* libcalls that
// 16-byte / oversized std::atomic lowers to (a GCC runtime lib — LLVM ships
// no equivalent, and compiler drivers don't auto-link it), so a genuine
// atomic user otherwise fails at link with `undefined __atomic_*`. We guard
// it with --as-needed so binaries that don't use it get no dependency. But
// --as-needed does NOT skip a missing library (the linker still has to open
// it), so the flag is emitted ONLY when a link-resolvable libatomic actually
// exists on one of the toolchain's link dirs — otherwise it would break
// toolchains that ship no libatomic at all. `staticLink` (a `-static` build,
// e.g. musl targets) narrows the resolvable form to `libatomic.a`; a dynamic
// link also accepts `libatomic.so`.
std::string atomic_link_flag(const std::vector<std::filesystem::path>& linkDirs,
                             bool staticLink);

// mcpp#234: quote a single flag-vector token for safe embedding in a shell
// command line. Every element of a flags `vector<string>` is already one
// argv token (e.g. `apply_glob_flags` pushes `"-D" + d`, so a define like
// `T=long long` arrives as the single element `-DT=long long`) — but the
// emission choke points (`join_flags` in ninja_backend.cppm, and the global
// blob assembly below) historically joined tokens with a bare space and no
// quoting, so a token containing a space silently split into two shell
// words once ninja handed the resolved command line to the shell. Only
// tokens that actually contain whitespace or a shell-significant character
// are quoted — plain framework flags (`-std=c++23`, `-O2`, `-I/abs/path`)
// come back unchanged, byte-for-byte. POSIX: wrap in single quotes (embedded
// `'` escaped as `'\''`). Windows: wrap in double quotes under the MSVCRT
// argument rules (an embedded `"` becomes `\"`, and the backslashes before it
// or before the closing quote are doubled). The inverse is
// `mcpp::manifest::host_command_words`: reading the result back yields `arg`.
std::string shell_quote_arg(std::string_view arg);

// The files one link word names, which are inputs of the link that carries
// it (SPEC-004 §8.1): absolute paths, in the word, after its `=`, in its
// `,`-separated segments, after the `:` of an MSVC `/` option, and those a
// named response file lists; a regular file, or one an action declares.
std::vector<std::filesystem::path>
link_word_inputs(std::string_view word, bool msvcDialect,
                 const std::set<std::filesystem::path>& declaredOutputs);

// One word of a compile-flag list as it is written on a ninja `command =`
// line: quoted for the host's command-line reader, then `$` doubled so that
// ninja hands the reader a literal `$`. A plain word comes back unchanged.
std::string ninja_command_word(std::string_view word);

// The inverse of the two: the words a host receives from a rendered line.
// Ninja replaces `$ `, `$:` and `$$` while it builds the command line, and
// only then does the host read the line into words; a word is escaped for
// ninja before it is quoted for the host, so a quoted path's space arrives as
// `$ ` inside the quotes, and it is a space again before the reader sees the
// quotes. The reader is the host's own (#655).
std::vector<std::string> rendered_words(std::string_view rendered);

// The ninja text of a compile-flag list: every element read into words
// (`mcpp::manifest::flag_words`), every word written by `ninja_command_word`,
// each preceded by a space. The compile databases list the same words.
std::string ninja_flag_list(const std::vector<std::string>& elements);

// Ninja's own escaping for a value that will sit on a `command = ` line:
// ` `, `$` and `:` get a leading `$`. Exported because it is needed WITH
// shell_quote_arg, not instead of it — quoting stops the SHELL from splitting
// a token, but ninja expands `$foo` before the shell is ever invoked, so a
// token carrying a literal `$` needs both. Callers apply ninja escaping first,
// then shell quoting (see include_dir_token).
std::string escape_ninja_chars(std::string_view s);

// One include-directory token, fully prepared for a ninja command line:
// dialect prefix, ninja `$` escaping, and shell quoting — in that order.
//
// #331: the same manifest `[build] include_dirs` reaches the compiler through
// two channels — the global blob assembled below, and the per-translation-unit
// `$local_includes` emitted by ninja_backend. Only the first one quoted, so an
// include dir containing a space (`C:\Program Files\...`, or `/home/my dir` on
// Linux) survived one path and split into separate shell words on the other.
// Both channels call this now; adding a third one and forgetting to quote is
// how the bug happened, and a shared helper is the only fix that also covers
// the fourth.
//
// `prefixOverride` replaces `d.includePrefix` for the callers that need a
// different flag for the same kind of path (`-idirafter` for #249's
// after-dirs, plain `-I` for NASM units which would parse `-idirafter<p>` as
// `-i dirafter<p>`).
//
// `form` picks the separator, and the two channels genuinely need different
// ones (#261): tokens that stay on the command line keep native separators,
// while tokens ninja copies into a RESPONSE FILE must be forward-slashed,
// because the drivers tokenize response files GNU-style — there a backslash
// is an ESCAPE character and `C:\src\inc` loses its separators. Quoting
// alone does not save it; the escape happens inside quotes too.
enum class PathForm {
    Native,   // command line — a backslash is just a character
    Generic,  // response file — forward slashes, see above
};

std::string include_token(const mcpp::toolchain::CommandDialect& d,
                          const std::filesystem::path& dir,
                          std::string_view prefixOverride = {},
                          PathForm form = PathForm::Native);

// Does a search-path entry begin with a token the dynamic loader expands
// (#634, item 11 of the triage record)? ELF's `$ORIGIN` and every other
// `$`-token (`${ORIGIN}`, `$LIB`), and Mach-O's `@executable_path`,
// `@loader_path` and `@rpath`. Such an entry is relative to an object the
// loader has loaded, not to the package that wrote it, so the ldflag
// normalisers leave it as written. One predicate for both of them: the second
// copy exempted `$` alone, and an `@executable_path` rpath arrived in the binary
// as `<package dir>/@executable_path/..`.
bool is_loader_relative_search_path(std::string_view entry);

} // namespace mcpp::build

module :private;

import mcpp.build.command_line;
import mcpp.build.refusal;
import mcpp.diag;
import mcpp.freestanding.target;
import mcpp.freestanding.linkline;
import mcpp.log;
import mcpp.platform;
import mcpp.manifest.flag_words;
import mcpp.modgraph.scanner;
import mcpp.toolchain.apple_sdk;
import mcpp.runtime.search;
import mcpp.toolchain.clang;
import mcpp.toolchain.gcc;          // binutils_prefix_dir: the one -B
import mcpp.toolchain.triple;
import mcpp.toolchain.hostflags;
import mcpp.toolchain.linkmodel;
import mcpp.toolchain.provider;
import mcpp.toolchain.probe;      // compresses_debug_sections
import mcpp.toolchain.registry;

namespace mcpp::build {

// Escape a string for embedding in ninja rule strings. Takes the text, not a
// path: round-tripping through std::filesystem::path would re-normalize the
// separators on Windows, which silently undoes a caller that deliberately
// chose generic_string() for a response-file token (#261).
//
// Deliberately OUTSIDE the anonymous namespace below: it is declared in this
// module's export block so ninja_backend can pair it with shell_quote_arg for
// action command tokens. Leaving it internal would mean a fourth hand-written
// copy of ninja's escaping rules, which is how they drift.
std::string escape_ninja_chars(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == ' ' || c == '$' || c == ':')
            out.push_back('$');
        out.push_back(c);
    }
    return out;
}

bool is_loader_relative_search_path(std::string_view entry) {
    if (entry.starts_with('$')) return true;
    for (std::string_view token : {std::string_view("@executable_path"),
                                   std::string_view("@loader_path"),
                                   std::string_view("@rpath")}) {
        if (entry.starts_with(token)
            && (entry.size() == token.size() || entry[token.size()] == '/'))
            return true;
    }
    return false;
}

// A COMPILER DRIVER'S WORDS in a link the linker is started for itself (`[platform.link] driver = "lld"`), in two sets.
//
// Those that steer a driver or its compiler and ask nothing of that link: left out of the words the linker is given.
constexpr std::string_view kSteeringWords[] = { "-pipe", "-nostdinc", "-fexceptions", "-ffunction-sections",
    "-fdata-sections" };
constexpr std::string_view kSteeringPrefixes[] = { "-fuse-ld=", "-flto", "-fPIC", "-fpic", "-fPIE", "-fpie", "-fno-",
    "-fstack-", "-fvisibility", "-march=", "-mcpu=", "-mtune=", "-mabi=", "-mfpu=", "-mfloat-abi=", "-msse", "-mavx",
    "-std=", "-stdlib=", "--stdlib=" };
// Those that ask for a library, a run-time or a form the link would then not have: refused. (`-Wa,` and `-Wp,` pass
// words to a program the link does not start, and are refused with them.)
constexpr std::string_view kAskingWords[] = { "-static-pie", "-nodefaultlibs", "-nostartfiles", "-nostdlib++", "-m32",
    "-m64", "-mx32", "-mwindows", "-mconsole", "-municode", "-mthreads", "-target", "-framework" };
constexpr std::string_view kAskingPrefixes[] = { "-fopenmp", "-fopenacc", "-fsanitize", "-fprofile", "-fcoverage",
    "-static-lib", "-shared-lib", "-rtlib=", "--rtlib=", "-unwindlib=", "--unwindlib=", "--target=", "-Wa,", "-Wp," };

bool one_of(std::string_view word, std::span<const std::string_view> whole, std::span<const std::string_view> begun) {
    return std::ranges::contains(whole, word)
        || std::ranges::any_of(begun, [&](std::string_view b) { return word.starts_with(b); });
}

// A steering word: one of the first set, or a warning's (`-W<warning>`, which `-Wl,`, `-Wa,` and `-Wp,` are not).
bool steers_the_driver(std::string_view word) {
    if (word.starts_with("-W") && !word.starts_with("-Wl,") && !word.starts_with("-Wa,") && !word.starts_with("-Wp,"))
        return true;
    return one_of(word, kSteeringWords, kSteeringPrefixes);
}

// The words of `words` as the linker takes them: what follows `-Wl,` split at
// its commas and the word behind `-Xlinker` as it stands; a driver's word that
// asks for what the linker has a word for written as that word, and one that
// only steers a driver left out.
std::vector<std::string> linker_words_of(const std::vector<std::string>& words) {
    std::vector<std::string> out;
    bool linkers = false;   // the word is the linker's as it stands
    for (auto const& word : words) {
        if (std::exchange(linkers, false)) { out.push_back(word); continue; }
        if (word == "-Xlinker") { linkers = true; continue; }
        // `-pthread` asks for the C library's threads, which the data that answers `-lpthread` answers.
        if (word == "-pthread") { out.emplace_back("-lpthread"); continue; }
        if (word == "-rdynamic") { out.emplace_back("--export-dynamic"); continue; }
        if (word.starts_with("-Wl,")) {
            for (auto part : std::views::split(std::string_view(word).substr(4), ','))
                out.emplace_back(std::string_view(part));
        } else if (!steers_the_driver(word)) {
            out.push_back(word);
        }
    }
    return out;
}

std::string driver_only_word(const std::vector<std::string>& words) {
    // The driver's own words only: what `-Wl,` and `-Xlinker` carry is the linker's, which answers it itself. By
    // name, since `ld.lld` reads its own `-f...` and `-m <emulation>` words.
    bool linkers = false;
    for (auto const& word : words) {
        if (std::exchange(linkers, false)) continue;
        if (word == "-Xlinker") linkers = true;
        else if (one_of(word, kAskingWords, kAskingPrefixes)) return word;
    }
    return {};
}

// Whether an entry of `[runtime] libraries` is a word or a file, and not a name for `-l` to find.
bool names_its_file(const std::string& library) {
    const std::filesystem::path path(library);
    return library.starts_with('-') || library.starts_with('/') || path.has_parent_path() || path.has_extension();
}

// The directories in which `words` have the linker search, however each spells it: `-L<dir>`, `-L <dir>`,
// `--library-path=<dir>`, `--library-path <dir>`, behind `-Wl,` or not. A relative one is of `root`.
std::vector<std::filesystem::path> searched_directories(const std::filesystem::path& root,
                                                        const std::vector<std::string>& words) {
    constexpr std::string_view kShort = "-L", kLong = "--library-path", kLongWith = "--library-path=";
    std::vector<std::filesystem::path> out;
    const auto at = linker_words_of(words);
    for (std::size_t i = 0; i < at.size(); ++i) {
        const std::string_view word = at[i];
        std::string_view dir;
        if (word == kShort || word == kLong) dir = i + 1 < at.size() ? std::string_view(at[++i]) : std::string_view{};
        else if (word.starts_with(kLongWith)) dir = word.substr(kLongWith.size());
        else if (word.starts_with(kShort)) dir = word.substr(kShort.size());
        if (!dir.empty()) out.push_back(root / std::filesystem::path(std::string(dir)));
    }
    return out;
}

std::vector<std::string> named_libraries(const std::vector<std::string>& words) {
    std::vector<std::string> out;
    const auto at = linker_words_of(words);
    for (std::size_t i = 0; i < at.size(); ++i) {
        const std::string_view word = at[i];
        std::string_view name;
        if (word == "-l" || word == "--library") name = i + 1 < at.size() ? std::string_view(at[++i]) : std::string_view{};
        else if (word.starts_with("--library=")) name = word.substr(std::string_view("--library=").size());
        else if (word.starts_with("-l")) name = word.substr(2);
        if (!name.empty() && !name.starts_with(':')) out.emplace_back(name);
    }
    return out;
}

std::vector<std::string> without_libraries(const std::vector<std::string>& words,
                                           const std::set<std::string>& names) {
    const auto at = linker_words_of(words);
    std::vector<std::string> out;
    for (std::size_t i = 0; i < at.size(); ++i) {
        const bool pair = (at[i] == "-l" || at[i] == "--library") && i + 1 < at.size();
        const auto given = pair ? std::vector<std::string>{ at[i + 1] } : named_libraries({ at[i] });
        if (!given.empty() && names.contains(given.front())) {
            i += pair ? 1 : 0;
            continue;
        }
        out.push_back(at[i]);
    }
    return out;
}

bool library_at_hand(const BuildPlan& plan, std::span<const std::filesystem::path> dirs, const std::string& name) {
    const auto is_file_of = [&](const std::filesystem::path& file) {
        return file.filename() == std::format("lib{}.a", name) || file.filename() == std::format("lib{}.so", name);
    };
    const auto held = [&](const std::filesystem::path& dir) {
        std::error_code ec;
        return std::filesystem::exists(dir / std::format("lib{}.a", name), ec)
            || std::filesystem::exists(dir / std::format("lib{}.so", name), ec);
    };
    const auto made = [&](const mcpp::manifest::BuildAction& action) {
        return std::ranges::any_of(action.outputs, [&](const std::string& o) { return is_file_of(o); });
    };
    return std::ranges::any_of(dirs, held) || std::ranges::any_of(plan.actions, made);
}

namespace {

std::filesystem::path staged_std_bmi_path(const BuildPlan& plan) {
    return mcpp::toolchain::staged_std_bmi_path(plan.toolchain, plan.outputDir);
}

// One path as one word of a ninja `command = ` line (native separators):
// quoted for the host when the shell would split or expand it, `$` escaped for
// ninja. A path the shell reads as it is keeps the old spelling byte for byte;
// the question is asked of the generic form, so that a Windows separator alone
// does not quote every path on that host. Until #832 this escaped for ninja
// alone, and a home under a directory with a space handed gcc `-B/tmp/mc` and
// `probe/home/…` as two words.
std::string escape_path(const std::filesystem::path& p) {
    const auto s = p.string();
    const auto g = p.generic_string();
    return shell_quote_arg(g) == g ? escape_ninja_chars(s) : ninja_command_word(s);
}

// One WORD of the link-flag list, with a package-relative search path made
// absolute against the package root. The result is the word the linker
// receives, not ninja text: the caller quotes it for the host and escapes it
// for ninja (`ninja_command_word`). Until #703 this function escaped the
// element for ninja only, so the `sh` that runs a POSIX link expanded a
// `$ORIGIN` the author wrote, and the program's run path held `/../lib`.
std::string normalize_ldflag(const std::filesystem::path& root, const std::string& word) {
    auto absolute_path = [&](std::string_view raw) {
        std::filesystem::path p{std::string(raw)};
        if (p.is_absolute() || is_loader_relative_search_path(raw)) return p;
        return root / p;
    };

    if (word.starts_with("-L") && word.size() > 2) {
        return "-L" + absolute_path(std::string_view(word).substr(2)).string();
    }

    constexpr std::string_view rpathPrefix = "-Wl,-rpath,";
    if (word.starts_with(rpathPrefix) && word.size() > rpathPrefix.size()) {
        return std::string(rpathPrefix)
             + absolute_path(std::string_view(word).substr(rpathPrefix.size())).string();
    }

    return word;
}

// The libraries that a link without a system's is given (a platform's direct link): what is stated by a path or as a
// word, and each name a directory of the packages', or one that `words` name, holds the file of, or an action of this
// build makes. The other names are answered (`answeredLibraries`) or were refused before the link (SPEC-013 §9.2).
std::vector<std::string> libraries_at_hand(const BuildPlan& plan, const std::vector<std::string>& words) {
    auto dirs = plan.linkIntent.linkLibraryDirs;
    dirs.append_range(searched_directories(plan.projectRoot, words));
    std::vector<std::string> out;
    for (auto const& library : plan.linkIntent.libraries)
        if (names_its_file(library) || library_at_hand(plan, dirs, library)) out.push_back(library);
    return out;
}

}  // namespace

// The words of a rendered link line that decide which linker its driver runs
// (`--target`, `-fuse-ld`, `--ld-path`, `-B`, a driver configuration) and
// `-flavor`, the one a linker reads to decide which linker it is.
std::vector<std::string> link_selection_words(std::string_view rendered) {
    constexpr std::array<std::string_view, 9> kSelecting {
        "--target=", "-target", "-fuse-ld=", "--ld-path=", "-B", "--no-default-config",
        "--config", "--gcc-toolchain=", "--gcc-install-dir=" };
    std::vector<std::string> out;
    const auto words = rendered_words(rendered);
    for (std::size_t i = 0; i < words.size(); ++i) {
        const auto& w = words[i];
        const bool pairs = (w == "-target" || w == "-flavor" || w == "-B" || w == "--config")
                           && i + 1 < words.size();
        if (pairs || w == "-flavor") {
            out.push_back(w);
            if (pairs) out.push_back(words[++i]);
            continue;
        }
        if (std::ranges::any_of(kSelecting, [&](auto p) { return w.starts_with(p); }))
            out.push_back(w);
    }
    return out;
}

// The absolute paths of existing files a response file names, its words read
// by the rules of the tool that reads it: link.exe's under the MSVC dialect,
// the GNU drivers' otherwise (where a backslash takes the next character).
std::vector<std::filesystem::path> response_file_paths(const std::filesystem::path& rsp, bool msvcDialect) {
    std::vector<std::filesystem::path> out;
    std::ifstream in(rsp, std::ios::binary);
    if (!in) return out;
    const std::string text { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
    const auto words = msvcDialect ? mcpp::build::command_line::windows_response_file_words(text)
                                   : mcpp::build::command_line::response_file_words(text);
    for (auto const& word : words) {
        std::error_code ec;
        if (!word.starts_with('-') && std::filesystem::path(word).is_absolute()
            && std::filesystem::is_regular_file(word, ec))
            out.emplace_back(word);
    }
    return out;
}

// THE FILES A LINK WORD NAMES (SPEC-004 §8.1, mcpp#931). The rule had grown
// one spelling at a time: a whole word (mcpp#869), then a response file
// (mcpp#883), and an option's value was still no input -- a changed
// `--js-library=<file>` or `-Wl,--version-script=<file>` left the program as
// it was. Every place a word can carry a path is a candidate: the word, the
// part after `=`, each `,`-separated segment and the part after `=` within
// it, and under the MSVC dialect the part after the first `:` of a `/`
// option. A candidate is an input when it is an absolute path that names a
// regular file now or a file an action of this plan declares. A directory
// (`-L`, `-rpath`, `--sysroot`) is no regular file; taking a candidate too
// many costs one link when that file changes, one too few a stale artifact.
std::vector<std::filesystem::path>
link_word_inputs(std::string_view word, bool msvcDialect,
                 const std::set<std::filesystem::path>& declaredOutputs) {
    std::vector<std::string_view> candidates { word };
    auto after = [](std::string_view s, char c) {
        auto pos = s.find(c);
        return pos == std::string_view::npos ? std::string_view{} : s.substr(pos + 1);
    };
    candidates.push_back(after(word, '='));
    if (word.find(',') != std::string_view::npos)
        for (auto segment : std::views::split(word, ',')) {
            const std::string_view s { segment.begin(), segment.end() };
            candidates.push_back(s);
            candidates.push_back(after(s, '='));
        }
    if (msvcDialect && word.starts_with('/')) candidates.push_back(after(word, ':'));

    std::vector<std::filesystem::path> out;
    for (auto c : candidates) {
        const bool responseFile = c.starts_with('@');
        if (responseFile) c.remove_prefix(1);
        const std::filesystem::path p { std::string(c) };
        if (c.empty() || !p.is_absolute()) continue;
        std::error_code ec;
        const bool file = std::filesystem::is_regular_file(p, ec);
        if (!file && !declaredOutputs.contains(p.lexically_normal())) continue;
        if (std::ranges::find(out, p) == out.end()) out.push_back(p);
        // A RESPONSE FILE IS AN INPUT, AND SO IS EVERY FILE IT NAMES: a build
        // program that lists the archives a `prepare` action makes in one
        // rewrites nothing when the action rebuilds them (clangd's ok image,
        // 2026-11-02: a stale image after its libraries changed).
        if (responseFile && file)
            for (auto& named : response_file_paths(p, msvcDialect)) out.push_back(std::move(named));
    }
    return out;
}

std::string atomic_link_flag(const std::vector<std::filesystem::path>& linkDirs,
                             bool staticLink) {
    for (auto& dir : linkDirs) {
        std::error_code ec;
        if (std::filesystem::exists(dir / "libatomic.a", ec)
            || (!staticLink && std::filesystem::exists(dir / "libatomic.so", ec))) {
            return " -Wl,--push-state,--as-needed -latomic -Wl,--pop-state";
        }
    }
    return {};
}

std::string include_token(const mcpp::toolchain::CommandDialect& d,
                          const std::filesystem::path& dir,
                          std::string_view prefixOverride,
                          PathForm form) {
    std::string_view prefix =
        prefixOverride.empty() ? d.includePrefix : prefixOverride;
    std::string path = form == PathForm::Generic ? dir.generic_string()
                                                 : dir.string();
    // Prefix first, then escape+quote the whole token: the prefix and the
    // path are ONE argv word, so quoting them separately would put the
    // opening quote in the wrong place and re-split exactly what we came to
    // join. `escape_path` only adds ninja's `$` escapes and never touches
    // separators, so the form chosen above survives it.
    return shell_quote_arg(escape_ninja_chars(std::string(prefix) + path));
}

std::string shell_quote_arg(std::string_view arg) {
    // Characters that split/alter a word when unquoted in POSIX sh or
    // cmd.exe: whitespace plus the common shell metacharacters. Anything
    // NOT in this set (e.g. `-std=c++23`, `-O2`, `-I/abs/path`, `-DFOO=1`)
    // returns untouched — no quoting where none is needed.
    constexpr std::string_view kNeedsQuote = " \t\n\"'\\$`;&|<>()*?[]#~!{}";
    if (arg.find_first_of(kNeedsQuote) == std::string_view::npos)
        return std::string(arg);

    if (mcpplibs::os::host() == mcpplibs::os::platform::windows) {
        // MSVCRT argument rules: inside double quotes a run of backslashes is
        // literal unless a `"` follows it, in which case every backslash of
        // the run is doubled and the quote is escaped. The closing quote is
        // such a `"`, so a trailing run is doubled as well; `C:\dir\` would
        // otherwise escape the quote that ends the word.
        std::string out = "\"";
        std::size_t backslashes = 0;
        for (char c : arg) {
            if (c == '\\') { ++backslashes; continue; }
            if (c == '"') {
                out.append(backslashes * 2 + 1, '\\');
            } else {
                out.append(backslashes, '\\');
            }
            out.push_back(c);
            backslashes = 0;
        }
        out.append(backslashes * 2, '\\');
        out += "\"";
        return out;
    } else {
        // POSIX sh: wrap in single quotes (nothing is special inside single
        // quotes except `'` itself), escaping an embedded `'` as `'\''`
        // (close quote, literal quote, reopen quote).
        std::string out = "'";
        for (char c : arg) {
            if (c == '\'') out += "'\\''";
            else out.push_back(c);
        }
        out += "'";
        return out;
    }
}

std::string ninja_command_word(std::string_view word) {
    // An empty word is still a word. shell_quote_arg leaves it empty, which is
    // right for its callers that append optional pieces, and wrong here.
    if (word.empty()) return (mcpplibs::os::host() == mcpplibs::os::platform::windows) ? "\"\"" : "''";
    std::string out;
    for (char c : shell_quote_arg(word)) {
        if (c == '$') out.push_back('$');
        out.push_back(c);
    }
    return out;
}

std::vector<std::string> rendered_words(std::string_view s) {
    std::string unescaped;
    unescaped.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '$' && i + 1 < s.size()
            && (s[i + 1] == ' ' || s[i + 1] == ':' || s[i + 1] == '$')) {
            unescaped.push_back(s[++i]);
            continue;
        }
        unescaped.push_back(s[i]);
    }
    return mcpp::manifest::host_command_words(unescaped, (mcpplibs::os::host() == mcpplibs::os::platform::windows));
}

std::string ninja_flag_list(const std::vector<std::string>& elements) {
    std::string out;
    for (auto const& word : mcpp::manifest::flag_words(elements)) {
        out += ' ';
        out += ninja_command_word(word);
    }
    return out;
}

std::string render_runtime_search_dirs(
    const mcpp::manifest::LinkIntent& intent,
    LinkIntentFlavor flavor) {
    std::string out;
    if (flavor != LinkIntentFlavor::Elf && flavor != LinkIntentFlavor::MachO) return out;
    for (auto const& dir : intent.runtimeSearchDirs) {
        out += ' ';
        out += shell_quote_arg(escape_ninja_chars(std::string("-Wl,-rpath,") + dir.string()));
    }
    return out;
}

std::string render_link_intent_flags(
    const mcpp::manifest::LinkIntent& intent,
    LinkIntentFlavor flavor,
    bool withRuntimeSearch) {
    std::string out;
    auto token = [](std::string value) {
        return shell_quote_arg(escape_ninja_chars(value));
    };
    auto path_token = [&](std::string_view prefix,
                          const std::filesystem::path& path) {
        return token(std::string(prefix) + path.string());
    };

    for (auto const& dir : intent.linkLibraryDirs) {
        out += ' ';
        out += path_token(flavor == LinkIntentFlavor::PeMsvc
                             ? "/LIBPATH:" : "-L", dir);
    }
    if (flavor == LinkIntentFlavor::Elf || flavor == LinkIntentFlavor::ElfLinker) {
        const std::string_view rpathLink = flavor == LinkIntentFlavor::Elf
            ? "-Wl,-rpath-link," : "-rpath-link=";
        for (auto const& dir : intent.transitiveNeededDirs) {
            out += ' ';
            out += path_token(rpathLink, dir);
        }
    }
    if (withRuntimeSearch
        && (flavor == LinkIntentFlavor::Elf || flavor == LinkIntentFlavor::MachO)) {
        out += render_runtime_search_dirs(intent, flavor);
    }

    for (auto const& library : intent.libraries) {
        if (library.empty()) continue;
        out += ' ';
        if (names_its_file(library)) {
            out += token(library);
        } else if (flavor == LinkIntentFlavor::PeMsvc) {
            out += token(library + ".lib");
        } else {
            out += token("-l" + library);
        }
    }
    if (flavor == LinkIntentFlavor::MachO) {
        for (auto const& framework : intent.frameworks) {
            if (framework.empty()) continue;
            out += " -framework ";
            out += token(framework);
        }
    }
    return out;
}

LinkShape link_shape(LinkHost host, mcpp::build::dist::Format targetFormat,
                     bool msvcDialect) {
    using mcpp::build::dist::Format;
    switch (host) {
        case LinkHost::Windows:
            if (msvcDialect)                return LinkShape::MsvcLinkExe;
            return targetFormat == Format::Pe ? LinkShape::PeLld : LinkShape::Generic;
        case LinkHost::MacOS:
            return targetFormat == Format::MachO ? LinkShape::AppleSdk
                                                 : LinkShape::Generic;
        case LinkHost::Linux:
            return LinkShape::Generic;
    }
    return LinkShape::Generic;
}

std::string realised_opt_level(const mcpp::manifest::BuildConfig& bc) {
    return bc.optLevel.empty() ? std::string("0") : bc.optLevel;
}

bool realises_optimization(const mcpp::manifest::BuildConfig& bc) {
    return realised_opt_level(bc) != "0";
}

std::string profile_descriptor(const mcpp::manifest::BuildConfig& bc) {
    std::string d = realises_optimization(bc) ? "optimized" : "unoptimized";
    if (bc.debug) d += bc.debugLines ? " + line tables" : " + debuginfo";
    if (bc.lto)   d += bc.ltoPartial ? " + lto (partial)" : " + lto";
    return d;
}

std::filesystem::path graph_link_sysroot(const std::filesystem::path& outputDir) {
    return outputDir / kGraphLinkSysrootDir;
}

dist::Format target_object_format(const mcpp::toolchain::Toolchain& tc) {
    return mcpp::toolchain::is_mingw_target(tc)
        ? dist::Format::Pe
        : dist::format_for(tc.targetTriple,
              mcpp::toolchain::platform::needs_explicit_libcxx() ? dist::Format::MachO
            : (mcpplibs::os::host() == mcpplibs::os::platform::windows)            ? dist::Format::Pe
                                                    : dist::Format::Elf);
}

std::filesystem::path link_sdk(const mcpp::toolchain::Toolchain& tc) {
    if (link_shape(current_link_host(), target_object_format(tc), false) != LinkShape::AppleSdk)
        return {};
    if (!tc.base.apple.root.empty()) return tc.base.apple.root;
    if (tc.base.stated() && tc.base.address == mcpp::toolchain::base::Address::AppleIsysroot)
        return tc.base.root;
    if (auto sdk = mcpp::toolchain::apple::sdk_path()) return *sdk;
    return {};
}

namespace {
// What the manifest states, with the default the MSVC ABI's row gives the
// whole project (#718, §7.3): a row without a redistributable directory
// defaults to host-coupled rather than toolchain-coupled, silently — nothing
// to stage, and no per-build warning for a property of the row. Off that ABI,
// nullopt leaves every other format's own per-role defaults untouched.
dist::RoleContracts contracts_of(const mcpp::manifest::BuildConfig& bc, const mcpp::toolchain::Toolchain& tc,
                                 dist::CxxSharedLoad load) {
    const std::optional<dist::Contract> msvcAbiDefault =
        mcpp::toolchain::is_msvc_target(tc)
            ? std::optional(dist::msvc_abi_default_contract(
                  mcpp::toolchain::msvc_wants_static_crt(bc.linkage, bc.cxxRuntime),
                  !tc.base.msvc.redistDir.empty()))
            : std::nullopt;
    return dist::role_contracts(
        dist::ContractStatement{
            .cxxRuntime       = bc.cxxRuntime,
            .cxxRuntimeTests  = bc.cxxRuntimeTests,
            .cxxRuntimeShared = bc.cxxRuntimeShared,
            .staticStdlib     = bc.staticStdlib,
            .msvcAbiDefault   = msvcAbiDefault,
        },
        target_object_format(tc), load);
}
} // namespace

dist::CxxSharedLoad cxx_shared_load_of(const BuildPlan& plan) {
    return {.program = mcpp::build::image_loads_cxx_shared_library(plan, LinkUnit::Binary),
            .tests   = mcpp::build::image_loads_cxx_shared_library(plan, LinkUnit::TestBinary)};
}

dist::RoleContracts role_contracts_of(const BuildPlan& plan) {
    return contracts_of(plan.manifest.buildConfig, plan.toolchain, cxx_shared_load_of(plan));
}

std::string program_cxx_runtime(const mcpp::manifest::Manifest& m,
                                const mcpp::toolchain::Toolchain& tc) {
    return std::string(dist::to_string(contracts_of(m.buildConfig, tc, {}).program));
}

std::string program_msvc_crt_linkage(const mcpp::manifest::Manifest& m,
                                     const mcpp::toolchain::Toolchain& tc) {
    if (!mcpp::toolchain::is_msvc_target(tc)) return {};
    return mcpp::toolchain::msvc_wants_static_crt(m.buildConfig.linkage,
                                                  m.buildConfig.cxxRuntime)
        ? "static" : "dynamic";
}

std::string range_version(std::string_view version, int parts) {
    std::size_t end = 0;
    for (; parts > 0 && end != std::string_view::npos; --parts) end = version.find('.', end ? end + 1 : 0);
    return std::string(version.substr(0, end));
}

std::string stdlib_range_version(const mcpp::toolchain::Toolchain& tc) {
    return range_version(tc.stdlibVersion.empty() ? tc.version : tc.stdlibVersion, tc.stdlibId == "msvc-stl" ? 2 : 1);
}

CompileFlags compute_flags_impl(const BuildPlan& plan, bool packageLinkFlags) {
    CompileFlags f;

    // Central query points for per-toolchain decisions — prefer these over
    // ad-hoc is_clang()/is_gcc() calls:
    //   caps   — what the toolchain can do (scan-deps, stdlib id, …)
    //   d      — how a flag is SPELT (GNU "-I" vs MSVC "/I")
    //   traits — BMI mechanics + module-flag spellings
    auto caps = mcpp::toolchain::capabilities_for(plan.toolchain);
    const auto& d = mcpp::toolchain::dialect_for(plan.toolchain);
    // THE C++ STANDARD LIBRARY THIS BUILD LINKS, which is the payload's unless
    // a package supplies the C++ layer (design 2026-10-26 §6.2, D10). A
    // package that supplies libstdc++ to an llvm build (`provides =
    // ["mcpp:c++-abi=libstdc++"]`) brings a prebuilt library, so the link takes
    // the libstdc++ cells of the runtime table with the package's library
    // directory; a package that supplies libc++ is built from source and its
    // objects are already on the line (`graphCxxRuntime`). `caps.stdlib_id`
    // keeps describing the payload; this is what the link is about.
    const bool graphLibstdcxx = plan.targetSide.cxx.fromGraph()
                             && plan.targetSide.cxx.interfaceName == "libstdc++";
    const std::string linkedStdlib = graphLibstdcxx ? std::string("libstdc++") : caps.stdlib_id;

    // macOS minimum supported OS version for produced binaries.
    // Precedence: MACOSX_DEPLOYMENT_TARGET env (explicit per-invocation
    // override, the convention cargo/rustc/cc honor) > the manifest's
    // [build] macos_deployment_target (project default, SwiftPM-style) >
    // empty (toolchain/SDK default).
    //
    // TARGET-KEYED, NOT HOST-KEYED (#685). It asks
    // `plan.toolchain.targetTriple` -- the target THIS compile is for --
    // rather than the machine mcpp runs on, so `mcpp build --target
    // aarch64-macos` from a Linux host honours the manifest key instead of
    // the empty answer the old host-gated resolver gave unconditionally on
    // any non-Apple host. Same discriminator `peTarget` below uses.
    std::string macosDeploymentTarget = mcpp::toolchain::apple::deployment_target_of(
        plan.toolchain.targetTriple, plan.manifest.buildConfig.macosDeploymentTarget);

    f.cxxBinary = plan.toolchain.binaryPath;
    f.launcher  = plan.toolchain.launcher;
    f.ccBinary = mcpp::toolchain::derive_c_compiler(plan.toolchain);

    const bool isMsvcDialect = (d.id == "msvc");

    // THE CRT MODEL WORD, for the driver `plan.toolchain` actually is (#718).
    // Computed once so the compile line below, the link line
    // (`LinkShape::PeLld`) and the mechanism table's record
    // (`mi.msvcStaticCrt`) all read the SAME two facts: whether the project
    // wants the static CRT (`msvc_wants_static_crt`, unchanged since #422),
    // and how that driver spells it (`msvc_abi_crt_word`, new for #718 —
    // empty off the MSVC ABI, where it is inert).
    const bool msvcAbiWantsStaticCrt = mcpp::toolchain::msvc_wants_static_crt(
        plan.manifest.buildConfig.linkage, plan.manifest.buildConfig.cxxRuntime);
    const std::string msvcAbiCrtWord = mcpp::toolchain::msvc_abi_crt_word(
        plan.toolchain, msvcAbiWantsStaticCrt);

    // PIC is a GNU concept and a property of the TARGET FORMAT: PE code is
    // position independent by design (base relocations), and clang rejects the
    // flag outright — `unsupported option '-fPIC' for target
    // 'x86_64-pc-windows-msvc'`.
    //
    // The condition used to be `!isMsvcDialect`, i.e. the DIALECT. Windows'
    // default toolchain is clang, which speaks the GNU dialect while targeting
    // the MSVC ABI, so `-fPIC` was emitted and every MSVC-ABI shared build died
    // in clang-scan-deps before compiling anything. It was unreachable while
    // `kind = "shared"` was refused on that ABI; allowing it is what surfaced
    // this. Same shape as the shared-library guard itself: asking which
    // COMPILER when the question is which TARGET.
    const bool peTarget = [&] {
        if (auto t = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple))
            return t->is_pe();
        return (mcpplibs::os::host() == mcpplibs::os::platform::windows);
    }();
    // READ, not re-derived. `make_plan` decides this once and the cache key
    // hashes the same bit; a second scan here is how the compiler and the
    // cache came to disagree about which objects they were talking about.
    std::string pic_flag =
        (plan.needsPic && !isMsvcDialect && !peTarget) ? " -fPIC" : "";

    // NO INCLUDE DIRECTORY IS BROADCAST FROM HERE.
    //
    // The strings assembled in this function are the FILE-LEVEL `$cxxflags`,
    // `$cflags`, `$asmflags` and `$nasmflags` of build.ninja, and every edge in
    // the graph reads them: the root's units, every dependency's units and the
    // std module alike. The root's `[build] include_dirs` and
    // `include_dirs_after` used to be appended here, a leftover from v0.0.1
    // that the usage-requirements model (#101) never removed. Under that model
    // a package's include directories are its PRIVATE build requirement, and
    // each unit already receives its own package's directories through its
    // per-unit `$local_includes` (`CompileUnit::localIncludeDirs`, filled from
    // `privateBuild`). The broadcast therefore had one effect of its own:
    // it put the root's directories, `private_include_dirs` included, on the
    // compile line of every dependency.
    //
    // Measured before this change (#690, design record F7): a root header
    // named `limits.h` stopped `compat.cjson`'s `cJSON.c` from compiling, and
    // because the dependency cache key never contained the broadcast, an
    // object compiled against one project's root headers was served to an
    // unrelated project (`cJSON_Compare(1.0, 1.2)` answered 1). The root's own
    // units carried each directory twice. The rule now holds in both
    // directions: a package's private build requirements reach only its own
    // units, and usage requirements travel from a dependency to its consumers,
    // never from a consumer into a dependency. See `kCacheEpoch` 4 in
    // cache_key.cppm for the entries written while the broadcast existed.

    // Sysroot / payload paths — resolved ONCE by the toolchain link model
    // (mcpp.toolchain.linkmodel, the single source of truth shared with
    // stdmod / build_program / the cfg fixup; see
    // .agents/docs/2026-07-07-hermetic-toolchain-link-model-design.md).
    // Payload-first, --sysroot fallback; for Clang with a cfg file we bypass
    // the (install-time-generated, non-reproducible) cfg with
    // --no-default-config and provide everything explicitly.
    const auto dm = mcpp::toolchain::resolve_clang_driver(plan.toolchain);
    auto lm = mcpp::toolchain::resolve_link_model(plan.toolchain);
    // Whether the ARTIFACT can be fully static is a property of the target,
    // not of this machine. Reading the host constant directly here dropped
    // `-static` from every Windows→Linux cross build, silently turning the
    // musl targets into something they are not. The host constant is still
    // the right answer for a host-target build, so it is threaded in as the
    // fallback rather than discarded.
    const bool fullStatic = plan.manifest.buildConfig.linkage == "static"
        && mcpp::toolchain::target_supports_full_static(plan.toolchain.targetTriple,
                                                        mcpp::toolchain::platform::supports_full_static());
    // SUCH A PROGRAM NAMES NO INTERPRETER. GNU ld writes none under `-static`,
    // whatever it is told; lld writes the one it is given, and the kernel then
    // starts a program without a dynamic section through a loader that reads
    // one (measured with clang 23.1.3: it ended by a fault before `main`).
    if (fullStatic) lm.loader.clear();
    // ONE WORD PER PATH, QUOTED WHEN IT HAS TO BE (`escape_path`): the MSVC
    // toolset on the clang row always has a space (`C:\Program Files\...`),
    // and a home under such a directory gives every payload path one.
    const mcpp::toolchain::PathEscape ninjaEsc =
        [](const std::filesystem::path& p) { return escape_path(p); };

    std::string compile_toolchain_flags;
    std::string link_toolchain_flags;
    std::string link_toolchain_flags_c;   // same, minus C++ runtime selection
    // THE TRIPLE ON THE LINK LINE TOO, AND FOR A DIFFERENT REASON THAN ON
    // THE COMPILE LINE.
    //
    // Compiling without it produces objects for the wrong machine. LINKING
    // without it produces the wrong LINKER: `-fuse-ld=lld` names a family, and
    // the clang driver picks the flavour from the target — `ld.lld` for ELF,
    // `ld64.lld` for Mach-O, `lld-link` for PE. With no target it picks the
    // host's.
    //
    // Measured 2026-08-23, cross-linking for macOS from Linux, after the
    // objects were already correct Mach-O:
    //
    //     ld.lld: error: obj/main.o: unknown file type
    //
    // — the ELF linker, handed Mach-O objects, describing them accurately and
    // saying nothing about why it was the one running.
    const std::string crossTarget = plan.toolchain.crossTargetFlag.empty()
        ? std::string{}
        : " " + plan.toolchain.crossTargetFlag;
    // Does the TARGET bring its own sysroot -- an Emscripten or Android SDK,
    // where the C library, the C++ runtime and the loader are all inside the
    // payload? Read once here; the link branch below is its only consumer.
    const bool ownSysrootTarget = [&] {
        auto tt = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple);
        return tt && tt->has_own_sysroot();
    }();
    const bool isClangWithCfg = dm.hasCfg;

    // THE TARGET SIDE COMES FROM THE DEPENDENCY GRAPH, READ RATHER THAN
    // DERIVED.
    //
    // This used to be `targetCxxRuntime && !crossTargetFlag.empty()`, and the
    // twenty lines that stood here argued why neither condition could be
    // dropped. The argument was sound about the two conditions and wrong about
    // the question: both are proxies measured before the dependency graph
    // exists, and a proxy cannot see a case it was not written for.
    //
    // The case it could not see was a C program. `targetCxxRuntime` says a
    // package supplies a C++ RUNTIME, and a C program has none while its
    // system still comes from the graph. So the gate in prepare admitted the
    // build, this predicate rejected it, the payload's own libc++ stayed on the
    // link line, and a macOS cross ended in:
    //
    //     ld64.lld: error: …/lib/x86_64-unknown-linux-gnu/libc++.so:
    //                      unhandled file type
    //
    // `mcpp.targetside` answers the question directly, after resolution, for
    // every layer separately. Reading it here means this site and the gate
    // cannot disagree, because there is nothing left to disagree about.
    // (The `system_from_graph` reading that stood here is gone: both of its
    // former users ask about the C library, and one of them was getting a
    // different answer than it needed. Leaving the name in scope would have
    // left the wrong question one keystroke away.)
    // LLVM root of a clang-with-cfg toolchain — used by the macOS link
    // path below to locate libc++.a/libc++abi.a for staticStdlib.
    std::filesystem::path llvmRootForStdlib;

    // Compile side: the shared producer (mcpp.toolchain.hostflags), which the
    // std module build and the build.mcpp host compile also use. It emits
    // clang-cfg bypass → macOS deployment target → C library headers, the
    // order this function has always used.
    //
    // The macOS deployment target is on the command line rather than left to
    // the environment so (a) the ninja commands don't depend on env
    // propagation and (b) the value participates in the BMI fingerprint via
    // canonical flags — mixing targets in one sandbox otherwise reuses a
    // std.pcm built for a different arm64-apple-macosxNN triple and dies with
    // a config mismatch (observed on macos CI). The link side is added to
    // f.ld below (the macOS link path doesn't consume link_toolchain_flags).
    //
    // binutilsPrefix / runtimeLibDirs stay off here: this function computes
    // -B separately into f.bFlag, and routes runtime dirs through
    // depRuntimeLibraryDirs.
    // Is this build for a target with no OS under it? Asked once, here, and
    // used by both the compile block immediately below and the link block at
    // the end of this function.
    const bool isFreestandingTarget = [&] {
        auto ft = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple);
        return ft && ft->is_freestanding();
    }();

    // A TARGET WHOSE TOOLCHAIN SHIPS ITS OWN SYSROOT IS HANDLED IN THE SHARED
    // PRODUCER, not here. `host_compile_tokens` is read by this site, by the
    // std module's command assembly (stdmod.cppm) and by the build.mcpp host
    // compile, and the first attempt at this fix put the answer at THIS site
    // only -- so `mcpp build --target wasm32-emscripten` stopped injecting the
    // host's headers into ordinary compiles and went on injecting them into the
    // std module precompile, which is where it had been failing. One decision,
    // one site, three readers.
    if (!isFreestandingTarget) {
        mcpp::toolchain::HostFlagOptions hopt;
        hopt.cfgBypass = mcpp::toolchain::HostFlagOptions::CfgBypass::Always;
        hopt.macosDeploymentTarget = macosDeploymentTarget;
        // READ, NOT RE-DERIVED. `prepare` located this once, where the target
        // and the machine's Xcode are both known, and refused there if it was
        // absent -- so a second `sdk_path()` call here could only disagree.
        hopt.appleSdkRoot          = plan.toolchain.base.apple.root;
        // THE SAME EXPRESSION THE LINK SIDE ASKS, twenty lines further down
        // (`plan.targetSide.cAbi.prebuilt()`). Reading one value at both sites
        // is what makes it impossible for them to disagree — which they did,
        // from #511 until now, because only the link side was corrected.
        hopt.cAbiPrebuilt = plan.targetSide.cAbi.prebuilt();
        // AND THE C++ LAYER'S OWN ANSWER, which the C library's used to stand
        // in for. The two differ on a hosted target whose C library is a
        // located SDK while a package supplies libc++ (mcpp#630, §5).
        hopt.cxxFromGraph = plan.targetSide.cxx.fromGraph();
        hopt.appleSdkCxxHeaders = plan.toolchain.base.apple.cxxHeaders;
        compile_toolchain_flags = mcpp::toolchain::render_tokens(
            mcpp::toolchain::host_compile_tokens(plan.toolchain, hopt, ninjaEsc));
        // The machine description of a row a platform defines (E1, SPEC-016 §2.1).
        for (auto const& w : mcpp::freestanding::hosted_row_words(plan.toolchain.targetTriple))
            compile_toolchain_flags += " " + ninja_command_word(w);
        for (auto const& w : mcpp::toolchain::apple_float_macro_words(plan.toolchain))
            compile_toolchain_flags += " " + ninja_command_word(w);
    } else {
        // Skipped entirely, not filtered. What this block emits is the
        // HOST's world reconstructed by hand — libc++'s headers, glibc's
        // headers, the Linux UAPI headers — because the cfg that normally
        // supplies them is bypassed. Every one of those is for the host, and
        // on a freestanding target they do not merely go unused: picolibc's
        // own <stdio.h> includes <stddef.h>, which then resolves to libc++'s
        // copy, which opens a `__config_site` generated for the host and
        // absent here. Measured — and the error names __config_site, so it
        // reads as a broken payload rather than as the wrong include path.
        //
        // The cfg bypass itself is still required (the cfg carries a hardcoded
        // x86-64 dynamic linker); it is added to the freestanding prefix.
        compile_toolchain_flags = " --no-default-config";
    }
    if (isClangWithCfg) {
        llvmRootForStdlib = dm.llvmRoot;
        // Linker flags that cfg normally provides. The payload C-runtime
        // flags (-B/-L/loader) are appended via payload_ld below.
        link_toolchain_flags = crossTarget + " --no-default-config";
        // THE CONDITION IS WHETHER THE GRAPH SUPPLIES THE C LIBRARY, AND
        // FOR A LONG TIME IT ASKED WHETHER `--target` HAD BEEN TYPED.
        //
        // `crossTarget` is the string `--target=<llvm triple>`. It is non-empty
        // for ANY named target, including a project that names the host's own
        // and depends on nothing — and such a project's system comes from the
        // payload, not from a graph. Measured 2026-08-26, same machine, same
        // compiler, same target, differing only in whether it was spelled out:
        //
        //     $ mcpp build                            → ELF 64-bit LSB pie exec
        //     $ mcpp build --target x86_64-linux-gnu  → hermetic link check failed
        //
        // The explicit spelling lost `-stdlib=libc++`, `--rtlib=compiler-rt`,
        // `--unwindlib=libunwind` and every reference to the installed
        // `xim:glibc` — `-B`, `-L` and the loader — so clang fell back to its
        // defaults and the startup objects resolved out of /lib.
        //
        // `cAbi.prebuilt()` IS THE QUESTION THE COMMENT BELOW ALREADY ASKED,
        // and it is the same predicate 2026.8.25.1 moved three other decisions
        // onto. e2e 295 states the invariant as an identity: naming the host's
        // own target changes nothing.
        if (!plan.targetSide.cAbi.prebuilt()) {
            // THE TARGET SIDE COMES FROM THE GRAPH, SO THE HOST'S MODEL
            // CONTRIBUTES NOTHING — THE SAME REPLACEMENT `stdModuleFlags`
            // ALREADY MAKES ON THE COMPILE SIDE.
            //
            // `lm.link_flags()` describes the C library THIS MACHINE has and
            // `kLinkDriverFlags` selects the C++ runtime THE PAYLOAD ships.
            // Both are right for a native link and both are wrong here: the C
            // library, the C++ runtime and the platform are packages, and the
            // package that knows a format states its own link line (openkal-musl
            // carries `-nostdlib` plus that format's entry symbol).
            //
            // Measured 2026-08-23, after the correct linker was finally
            // being chosen:
            //
            //     ld64.lld: error: unknown argument '--as-needed'
            //     ld64.lld: error: unknown argument
            //       '--dynamic-linker=…/xim-x-glibc/2.44/lib64/ld-linux-x86-64.so.2'
            //
            // — this host's glibc loader, handed to a Mach-O linker. Each
            // message is accurate and none of them names the cause.
            //
            // `-fuse-ld=lld` stays because it names a FAMILY and the driver
            // picks the flavour from the target; that is the one part of the
            // selection that is still ours to make. A tree named by path
            // without lld is linked by its driver's default (§3.1.2).
            if (std::ranges::contains(dm.linkWords, std::string("-fuse-ld=lld")))
                link_toolchain_flags += " -fuse-ld=lld";
            link_toolchain_flags_c = link_toolchain_flags;
        } else {
        if (lm.mode == mcpp::toolchain::CLibMode::Sysroot)
            link_toolchain_flags += lm.link_flags(ninjaEsc);
        link_toolchain_flags_c = link_toolchain_flags + dm.link_driver_flags(/*cxx=*/false);
        // A graph-supplied libstdc++ under the payload's clang: the driver
        // links it (`-lstdc++` from the package's library directory) and
        // libgcc's unwinder, which libstdc++.so is built against -- one
        // unwinder per process (mcpp#596). The compiler runtime stays the
        // payload's compiler-rt, crt objects included; no GCC installation is
        // consulted (measured: NEEDED = libstdc++, libm, libgcc_s, libc).
        link_toolchain_flags += graphLibstdcxx
            ? std::string(" -stdlib=libstdc++ -fuse-ld=lld --rtlib=compiler-rt --unwindlib=libgcc")
            : dm.link_driver_flags(/*cxx=*/true);
        }
        f.sysroot = link_toolchain_flags;
    } else if (lm.mode != mcpp::toolchain::CLibMode::None) {
        // GCC (or Clang without cfg): --sysroot from probe, or the payload
        // headers + C runtime (-B for crt discovery, -L for -lc/-lm).
        link_toolchain_flags = crossTarget + lm.link_flags(ninjaEsc);
        link_toolchain_flags_c = link_toolchain_flags;   // nothing C++-only here
        f.sysroot = link_toolchain_flags;
    } else if (!crossTarget.empty() && ownSysrootTarget) {
        // AN SDK THAT BRINGS ITS OWN SYSROOT STILL HAS TO BE TOLD WHICH TARGET.
        //
        // Both branches above are skipped for such a target, and that is
        // correct for everything they carry: the link model contributes
        // nothing, because the C library, the C++ runtime, the crt objects and
        // the loader all live inside the SDK and the driver finds them itself.
        // What it cannot do is guess WHICH of them to find -- one NDK serves
        // both Android arches -- so falling through with an empty string linked
        // the target's objects with the host's startup files:
        //
        //     hermetic link check failed
        //       /lib/x86_64-linux-gnu/Scrt1.o          (outside the sandbox)
        //       /usr/lib/gcc/x86_64-linux-gnu/13/crtbeginS.o
        //       /lib64/ld-linux-x86-64.so.2
        //
        // Six host objects on an aarch64 link, every one of them resolved by a
        // driver that believed it was building for this machine. The compile
        // side already said the target; only the link side did not.
        //
        // `crossTarget` ALONE, and that is the whole content of this branch.
        // Adding the C-runtime flags the branch above adds would reintroduce
        // the host's model, which is the thing the SDK replaces.
        link_toolchain_flags = crossTarget;
        link_toolchain_flags_c = crossTarget;
        f.sysroot = link_toolchain_flags;
    }
    // Binutils -B flag — a GCC/libstdc++ payload concern (musl and MinGW-w64
    // cross both bundle their own as/ld; Clang and MSVC never take an external
    // binutils). MinGW must not get the Linux binutils -B — its PE/SEH output
    // is only assemblable by its own x86_64-w64-mingw32-as.
    bool isMuslTc  = mcpp::toolchain::is_musl_target(plan.toolchain);
    bool isMingwTc = mcpp::toolchain::is_mingw_target(plan.toolchain);
    // The object format the TARGET produces, derived once: the runtime contract
    // table and the link-line shape both read it (#647 E3). Target-keyed, with
    // the host's format only as the fallback for a triple that names none; a
    // MinGW toolchain is a PE whatever its triple spelling says.
    const mcpp::build::dist::Format targetObjectFormat = target_object_format(plan.toolchain);
    const auto linkIntentFlavor = [&] {
        if (isMingwTc) return LinkIntentFlavor::PeGnu;
        if (isMsvcDialect) return LinkIntentFlavor::PeMsvc;
        // THE OBJECT FORMAT IS ASKED OF THE PARSED TRIPLE, AND THE SUBSTRING
        // TEST BELOW IS NOW ONLY THE ESCAPE HATCH.
        //
        // `plan.toolchain.targetTriple` is mcpp's CANONICAL spelling, and
        // `aarch64-macos` contains neither "apple" nor "darwin" -- so an
        // explicit `--target aarch64-macos`, a verified row, fell through to
        // `Elf`. Only a NATIVE macOS build was right, and by a different
        // branch: an empty triple reaching the `needs_explicit_libcxx` rescue
        // below. That is why nothing caught it -- the two paths through this
        // function disagreed and only one of them was exercised.
        //
        // The substring test is kept for a triple `parse` REJECTS, which is
        // the `[target.<triple>]` escape hatch: an author may name a spelling
        // outside the canonical vocabulary, and it is then an LLVM-shaped
        // string where "apple" and "windows" do appear.
        if (auto t = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple)) {
            switch (t->object_format()) {
                case mcpp::toolchain::triple::ObjectFormat::MachO:
                    return LinkIntentFlavor::MachO;
                case mcpp::toolchain::triple::ObjectFormat::Pe:
                    return LinkIntentFlavor::PeGnu;
                case mcpp::toolchain::triple::ObjectFormat::Wasm:
                    // #622 A5 closes the open half of #597: what `link_lib`
                    // and a search path mean for an Emscripten link is ELF's
                    // own spelling. `-L` for a search directory and `-l<name>`
                    // for a library are both flags emcc's driver accepts
                    // unchanged (`-lidbfs.js` is one of its own JS system
                    // libraries), and `frameworks` and `link_library_dirs`
                    // carry no Emscripten-specific rendering either. So the
                    // flavor exists to give the switch below an honest arm —
                    // not because the rendering differs from `Elf`'s.
                    return LinkIntentFlavor::Wasm;
                case mcpp::toolchain::triple::ObjectFormat::Elf:
                    return LinkIntentFlavor::Elf;
                case mcpp::toolchain::triple::ObjectFormat::Coff:
                    // DJGPP links with GNU ld, which takes a search path and a
                    // library in ELF's spelling (`-L`, `-l<name>`).
                    return LinkIntentFlavor::Elf;
            }
        }
        auto triple = plan.toolchain.targetTriple;
        std::ranges::transform(triple, triple.begin(),
            [](unsigned char c) { return std::tolower(c); });
        if (triple.find("darwin") != std::string::npos
            || triple.find("apple") != std::string::npos)
            return LinkIntentFlavor::MachO;
        if (triple.find("windows") != std::string::npos
            || triple.find("mingw") != std::string::npos)
            return LinkIntentFlavor::PeGnu;
        if (triple.empty()) {
            if (mcpplibs::os::host() == mcpplibs::os::platform::windows)
                return LinkIntentFlavor::PeGnu;
            if (mcpp::toolchain::platform::needs_explicit_libcxx())
                return LinkIntentFlavor::MachO;
        }
        return LinkIntentFlavor::Elf;
    }();
    // ELF: the directories packages publish for run-time search leave `$ldflags`, which precedes the
    // per-unit flags where `$ORIGIN` is, and go to the unit tail after it (see
    // `link_line::UnitTail::runtimeProviders`). A farm that carries a SONAME the artifact was linked
    // against from its own directory (compat.glx-runtime fills `libX11.so.6` from xim:libX11, the
    // GLFW/imgui link reads compat.x11's) must not be the one the loader answers with: the file a
    // link reads is the file the loader loads (SPEC-004; `[runtime-closure]`). Mach-O keeps its
    // order: `@loader_path` is not a per-unit tail there.
    const bool providersAfterOrigin = linkIntentFlavor == LinkIntentFlavor::Elf;
    const std::string link_intent_ld =
        render_link_intent_flags(plan.linkIntent, linkIntentFlavor, !providersAfterOrigin);

    // The SubOS farm tail — the only origin in `plan.runtimeSearch` with no
    // other producer, and the one that must be LAST in the artifact's
    // DT_RPATH (see `runtime_search_closure`).
    //
    // IT DOES NOT GO INTO `f.ld`. That was the defect: `f.ld` is rendered as
    // `$ldflags`, which every link rule places BEFORE `$unit_ldflags`, and
    // `$unit_ldflags` is where `$ORIGIN` lives. "Appended last" inside `f.ld`
    // is still ahead of the artifact's own directory, so a project with a
    // shared-library dependency resolved `libX11.so.6` out of the mutable farm
    // view instead of the `bin/` directory it had just been linked against.
    // It now travels as `link_line::UnitTail::runtimeFallback`, which is
    // after `$ORIGIN` by construction.
    //
    // RUNPATH ONLY, never `-L`. Link-time resolution already works: mcpp
    // passes `--sysroot=<subos>`, which makes `<subos>/lib` the linker's
    // default library directory. Emitting `-L` as well would be redundant on
    // a link line that has a hard 128KiB ceiling real workspaces already spend
    // 43% of. This is the same rule `runtimeSearchDirs` states for package
    // dirs, applied to the origin that needed it most.
    std::string farm_ld;
    if (linkIntentFlavor == LinkIntentFlavor::Elf) {
        for (auto const& dir : plan.runtimeSearch) {
            if (dir.origin != mcpp::runtime::search::Origin::SubosFarm) continue;
            farm_ld += ' ';
            farm_ld += shell_quote_arg(escape_ninja_chars(
                "-Wl,-rpath," + dir.path.string()));
        }
    }
    // Assigned HERE, not at the end: several target branches below return
    // early, and every one of them is PE (where `farm_ld` is empty anyway).
    // Filling the slot at its point of definition makes that a fact rather
    // than something the reader has to re-derive from the return paths.
    f.ldRuntimeFallback = farm_ld;
    if (providersAfterOrigin)
        f.ldRuntimeProviders = render_runtime_search_dirs(plan.linkIntent, linkIntentFlavor);

    // THE BINUTILS GCC IS POINTED AT (`-B`) IS ONE ANSWER, the std module's
    // compile's too: `gcc::binutils_prefix_dir`. A self-contained payload --
    // musl, MinGW, a row's GCC target, clang -- carries its own; a GCC named
    // by path is pointed at the `as` or `ld` its project states, else at none
    // (mcpp#755). Derived here from the archive tool, such a GCC with only
    // `tools.as` stated had no archive tool beside its driver, so no `-B`, and
    // its driver ran the host's `as` from PATH, which cannot read gcc 16.2.0's
    // `.base64` (bases 925).
    const auto binutilsBin = mcpp::toolchain::gcc::binutils_prefix_dir(plan.toolchain);
    std::string b_flag;
    if (!binutilsBin.empty()) {
        b_flag = " -B" + escape_path(binutilsBin);
        f.bFlag = b_flag;
    }

    // AR binary
    f.arBinary = mcpp::toolchain::archive_tool(plan.toolchain);
    f.archiverTakesResponseFiles = plan.toolchain.archiverTakesResponseFiles;

    // Opt level + debug come from the resolved build profile
    // ([profile.<name>] → buildConfig). The level is the one the profile
    // declares, on every target and with every compiler; see
    // `realised_opt_level` for why nothing here may replace it.
    auto& prof = plan.manifest.buildConfig;
    const std::string optLevel = realised_opt_level(prof);
    std::string opt_flag = (isMsvcDialect && optLevel == "0")
        ? " /Od"    // MSVC's no-opt spelling (there is no /O0)
        : std::format(" {}{}", d.optPrefix, optLevel);
    if (prof.debug) opt_flag += std::format(" {}", prof.debugLines ? d.lineDebugFlags : d.debugFlags);
    // DEBUG INFORMATION IS COMPRESSED where the linker copies it into every
    // artifact (mcpp#874): on ELF each program of a member, every test among
    // them, carries the DWARF of its whole closure, and zlib halves it (a
    // workspace's 315 MB test program to 149 MB). The objects are written
    // compressed and the driver link keeps them so (`-gz=zlib` on both). Not on
    // Mach-O, whose debug map leaves the DWARF in the objects; not with cl.exe,
    // whose PDB holds it once; not on a freestanding target, whose boards'
    // debuggers may read neither. An ok image, linked by `ld.lld` itself, has
    // its sections compressed by that link (measured: okld seals it and okrun
    // runs it). gdb and lldb read compressed sections; `-gz=none` in a
    // package's flags comes after this and turns it off.
    // And only with a toolchain built to write and read them (`-gz=zlib` is a
    // warning without zlib, and `ld.lld` then refuses the link).
    const bool compressDebug = prof.debug && !isMsvcDialect
        && targetObjectFormat == mcpp::build::dist::Format::Elf
        && !isFreestandingTarget
        && mcpp::toolchain::compresses_debug_sections(plan.toolchain.binaryPath,
                                                      mcpp::toolchain::compiler_env(plan.toolchain));
    if (compressDebug) opt_flag += " -gz=zlib";
    // LTO ON EVERY COMPILER (2026.10.5.2). cl.exe spells it `/GL` here and
    // `/LTCG` on the link and the archive; before, it was not spelled at all,
    // and a build with `lto = true` reported `+ lto` while doing none.
    if (prof.lto) opt_flag += isMsvcDialect ? " /GL" : " -flto";
    // ONE SECTION PER FUNCTION AND PER OBJECT (design 2026-11-09 §17.2), so
    // that a link that keeps what it reaches (a test, `--gc-sections`) drops
    // the rest of an object a module initializer pulls in. Measured on mcpp's
    // unit tests: with whole objects the collection kept 15 of 17 MB of code.
    // The freestanding prefix states it for its own units; cl.exe's `/Gy` is
    // its default under optimisation.
    if (!isMsvcDialect && !isFreestandingTarget) opt_flag += " -ffunction-sections -fdata-sections";
    // `ndebug` (design 2026-10-23 §15.4): the profiles that produce what is
    // shipped define NDEBUG for every unit of the graph, as CMake's Release,
    // Meson's `b_ndebug=if-release` and Cargo's release do.
    if (prof.ndebug) opt_flag += isMsvcDialect ? " /DNDEBUG" : " -DNDEBUG";
    // `trim_paths` (§15.3, mcpp#832): every absolute prefix an artifact would
    // carry -- in `__FILE__`, `std::source_location`, assertion messages and
    // debug information -- replaced by what it IS. One flag covers all of
    // them on gcc and clang. cl.exe has no documented equivalent, and a build
    // that claimed to trim and did not would be worse than one that says so.
    if (prof.trimPaths && !plan.trimMap.empty()) {
        if (isMsvcDialect) {
            // A note, not a degradation: nothing the build does changes, and
            // `--strict` must not start refusing every cl.exe release build.
            mcpp::diag::note("build/trim_paths",
                "trim_paths is on, and cl.exe has no documented switch that maps source "
                "paths: the artifact keeps the absolute paths it was built from (clang on "
                "`*-windows-msvc` trims them)");
        } else {
            // Per package, not here (mcpp#844): a map of the whole plan in
            // the flags every unit shares made a dependency's command line
            // depend on the members the plan builds, and switching members
            // recompiled it. A unit's map is its package's (`packageTrimMaps`).
            //
            // AND THE SEPARATOR IS THE TARGET'S (clang 17 and later,
            // `-ffile-reproducible`). What follows a mapped prefix is the path
            // the preprocessor joined, with the host's separator: an ok image
            // built on Windows named `…/libcxxabi/src\demangle/ItaniumDemangle.h`
            // and was not the bytes the same image built on Linux is.
            int major = 0;
            const auto& v = plan.toolchain.version;
            std::from_chars(v.data(), v.data() + v.size(), major);
            const char* reproducible =
                mcpp::toolchain::is_clang(plan.toolchain) && major >= 17 ? " -ffile-reproducible" : "";
            for (auto const& [package, map] : plan.packageTrimMaps) {
                std::string rendered;
                for (auto const& [from, to] : map)
                    rendered += " -ffile-prefix-map=" + escape_path(from) + "=" + to;
                rendered += reproducible;
                f.trimByPackage.emplace(package, std::move(rendered));
            }
        }
    }

    // MSVC baseline: /nologo /EHsc /utf-8 (dialect alwaysFlags) + the CRT
    // model — /MD by default, /MT when either knob asks for the static CRT
    // (portable-by-default is impossible on MSVC-ABI; /MT at least removes
    // the vcruntime DLL dep).
    //
    // CLANG ON THE MSVC ABI TAKES THE SAME WORD, spelled for its own driver
    // (#718): `msvcAbiCrtWord` is empty for every non-MSVC-ABI row, so this
    // `else if` adds nothing there. `d.alwaysFlags` is cl-only (`/nologo
    // /EHsc /utf-8`) and stays out of the clang branch — nothing about those
    // three flags is MSVC-ABI-specific.
    std::string msvc_base;
    if (isMsvcDialect) {
        msvc_base = std::format(" {}", d.alwaysFlags);
        msvc_base += std::format(" {}", msvcAbiCrtWord);
    } else if (mcpp::toolchain::is_msvc_target(plan.toolchain)) {
        // For this ABI clang writes the time of the compile into the object, which
        // link.exe reads when it links incrementally, as no link here does: two
        // compiles of one unit gave two objects, and the cache kept both.
        msvc_base = std::format(" {} -mno-incremental-linker-compatible", msvcAbiCrtWord);
    }

    // User link flags: `[build] ldflags`, the `link_flag` and `link_lib`
    // directives, and what the dependencies propagate. SPEC-004 §8's reading
    // applies to them as to the compile flags (#703): each element is read
    // into words, and each word reaches the linker verbatim, quoted for the
    // host and then escaped for ninja. A `$ORIGIN` therefore reaches the
    // linker as written, and an element that packs several tokens is several
    // words on every host.
    //
    // A word that names the OTHER C++ runtime (the island's, design 2026-10-26
    // §6.3) is taken out of this string and placed after the build's own
    // runtime in each C++ unit's tail (`ldForeignRuntime`): condition 3. Left
    // here it preceded the runtime archives, the shared library answered
    // `__cxa_throw` and the personality first, and libc++abi answered the rest
    // (mcpp#838, measured: `catch (const std::exception&)` missed).
    std::string user_ldflags;
    // A file an action of this plan declares is an input though it does not
    // exist yet: the first build plans the link before the action has run.
    std::set<std::filesystem::path> declaredOutputs;
    for (auto const& a : plan.actions)
        for (auto const& o : a.outputs)
            if (std::filesystem::path p { o }; p.is_absolute()) declaredOutputs.insert(p.lexically_normal());
    auto linkWords = packageLinkFlags
        ? mcpp::manifest::flag_words(plan.manifest.buildConfig.ldflags)
        : std::vector<std::string>{};
    // A platform's direct link is the linker's own: a word a driver would pass
    // on (`-Wl,a,b`, `-Xlinker a`) reaches it as the driver would pass it.
    if (plan.platform.fields.link.driver.value == "lld")
        linkWords = without_libraries(linkWords, plan.answeredLibraries);
    for (auto const& word : linkWords) {
        const auto rendered = ninja_command_word(normalize_ldflag(plan.projectRoot, word));
        if (plan.cxxIsland && std::ranges::find(plan.cxxIsland->namedWords, word)
                                  != plan.cxxIsland->namedWords.end()) {
            f.ldForeignRuntime += ' ';
            f.ldForeignRuntime += rendered;
            continue;
        }
        user_ldflags += ' ';
        user_ldflags += rendered;
        for (auto& input : link_word_inputs(word, isMsvcDialect, declaredOutputs))
            f.ldFileInputs.push_back(std::move(input));
    }

    // C standard. The file-level `$cflags` carries the engine default, a
    // graph-wide constant, and never the root's own value: a package's
    // `[build] c_standard` reaches its own C units as a per-unit flag
    // (`make_plan`), the root's included. When this line carried the root's
    // value, every dependency's C units compiled at the consumer's standard and
    // their own declarations were parsed, hashed and never applied (#695).
    std::string c_std(mcpp::manifest::kDefaultCStandard);

    // Assemble
    // Module-flag spellings come from BmiTraits: GCC needs -fmodules on every
    // TU (BMIs implicit); Clang/MSVC reference the staged std BMI and a BMI
    // search dir explicitly (spelled -fmodule-file=/-fprebuilt-module-path vs
    // /reference//ifcSearchDir).
    auto traits = mcpp::toolchain::bmi_traits(plan.toolchain);
    std::string module_flag{traits.compileModulesFlag};
    // A BMI flag and its path are ONE shell word, so the quotes have to wrap
    // both — a build under `/Users/me/my work dir/…` otherwise hands the
    // shell `-fmodule-file=std=/Users/me/my`, `work`, `dir/…` and the compile
    // dies on "no such file or directory: 'work'" with nothing naming the
    // flag that split. The BmiTraits prefixes carry a leading space for this
    // string channel, and MSVC's is itself two words (`/reference std=`), so
    // split at the LAST space: everything before it stays outside the quotes.
    auto bmi_flag = [](std::string_view prefix, const std::filesystem::path& p) {
        auto sp = prefix.find_last_of(' ');
        std::string_view lead = sp == std::string_view::npos
                              ? std::string_view{} : prefix.substr(0, sp + 1);
        std::string_view body = sp == std::string_view::npos
                              ? prefix : prefix.substr(sp + 1);
        return std::string(lead)
             + shell_quote_arg(escape_ninja_chars(std::string(body) + p.string()));
    };
    std::string std_module_flag;
    if (!traits.stdBmiUsePrefix.empty() && !plan.stdBmiPath.empty()) {
        std_module_flag = bmi_flag(traits.stdBmiUsePrefix,
                                   staged_std_bmi_path(plan));
    }
    std::string std_compat_module_flag;
    if (!traits.stdCompatBmiUsePrefix.empty() && !plan.stdCompatBmiPath.empty()) {
        auto compatDst = mcpp::toolchain::staged_std_compat_bmi_path(
            plan.toolchain, plan.outputDir);
        std_compat_module_flag = bmi_flag(traits.stdCompatBmiUsePrefix, compatDst);
    }
    std::string prebuilt_module_flag;
    if (traits.needsPrebuiltModulePath) {
        // Absolute path: a bare `pcm.cache` / `gcm.cache` works at ninja
        // time because ninja runs commands with cwd = outputDir, but the
        // same flag ends up verbatim in `compile_commands.json` whose
        // `directory` field is the project root. clangd does `cd directory`
        // before resolving the flag, so a bare relative path points at
        // `<projectRoot>/pcm.cache` (which doesn't exist) and `import`
        // resolution fails with `module 'X' not found`. The other
        // `-fmodule-file=` flags in this block are already escape_path'd
        // (absolute) for the same reason — this one was a leftover.
        prebuilt_module_flag = bmi_flag(traits.bmiSearchPrefix,
                                        plan.outputDir / traits.bmiDir);
    }
    std::string cxx_std_flag =
        plan.cppStandardFlag.empty()
            ? std::format("{}c++23", d.stdPrefix) : plan.cppStandardFlag;
    // plan.dialectFlags rides right behind -std= (issue #210): module-graph-
    // global dialect flags reach every TU (deps included) via this global
    // cxxflags string, exactly like the standard flag itself.
    f.cxx = std::format("{}{}{}{}{}{}{}{}{}{}{}", cxx_std_flag, plan.dialectFlags,
                        msvc_base, module_flag, std_module_flag,
                        std_compat_module_flag, prebuilt_module_flag,
                        opt_flag, pic_flag, compile_toolchain_flags, b_flag);
    // The paired system's C++ library, on C++ commands only (SPEC-016 §6).
    if (!isFreestandingTarget)
        if (auto w = mcpp::toolchain::paired_stdlib_flag(plan.toolchain); !w.empty()) f.cxx += " " + w;
    // MSVC compiles C with cl.exe too; /std: for C uses cN spellings — skip
    // the C standard flag there (cl defaults are fine for the C entry TUs).
    //
    // `msvc_base` rides the GNU branch too: on the LLVM row it holds the CRT
    // word (`-fms-runtime-lib=*`) and the word against the time in the object,
    // since `d.alwaysFlags` is only ever set for the msvc dialect. Empty
    // everywhere else, as before.
    //
    // AFTER THE STANDARD, AS ON THE C++ LINE. `msvc_base` begins with its own
    // space and the standard's prefix does not: written before it, the two
    // were one word, `-fms-runtime-lib=dll-std=c11`. clang reads no C library
    // model in that word and no standard, and says nothing: every C unit of an
    // MSVC-ABI build named the static C library (`/DEFAULTLIB:libcmt.lib`)
    // beside C++ units that named the DLL's, and was compiled at the
    // compiler's default C standard. Measured on a build of mcpp itself: 115
    // of 655 objects, the C units of its three C dependencies.
    f.cc = isMsvcDialect
        ? std::format("{}{}{}{}", msvc_base, opt_flag, compile_toolchain_flags,
                      b_flag)
        : std::format("{}{}{}{}{}{}{}", d.stdPrefix, c_std, msvc_base, opt_flag,
                      pic_flag, compile_toolchain_flags, b_flag);

    // GAS assembly (.S/.s via the C driver): the asm-safe subset — no -std
    // (C-only) and no -O (meaningless), but PIC stays (.S sources gate on
    // __PIC__), -g is fine, and the toolchain-location flags must come along
    // (hermetic link model: never fall back to a host `as`). MSVC dialect has
    // no GAS path — prepare hard-errors before these flags are consumed.
    f.as = std::format("{}{}{}{}",
                       prof.debug ? " -g" : "", pic_flag,
                       compile_toolchain_flags, b_flag);

    // NASM (.asm): fixed GNU-ish spelling of its own — include dirs are
    // re-spelt with -I regardless of dialect (nasm ≥2.14 inserts a missing
    // path separator itself); DWARF debug info exists on ELF only.
    if (!plan.nasmPath.empty()) {
        // Include directories reach a NASM unit through its per-unit
        // `$local_includes`, spelt `-I` for every entry (see
        // `local_include_flags` in ninja_backend.cppm), for the same reason
        // the C/C++ channel above carries none: a file-level list would reach
        // every package's `.asm` units.
        std::string nasm_debug;
        if (prof.debug && plan.nasmFormat.starts_with("elf"))
            nasm_debug = " -g -F dwarf";
        f.nasm = nasm_debug;
    }

    // Link flags
    f.staticStdlib = plan.manifest.buildConfig.staticStdlib;
    f.linkage = plan.manifest.buildConfig.linkage;
    const std::string full_static = fullStatic ? " -static" : "";

    // ---- C++ runtime distribution contract (issue #336) -------------------
    //
    // THE single derivation of "does this artifact carry its own C++ runtime",
    // for every role and every platform. `-static-libstdc++`, MinGW's
    // `-static` and macOS's `-load_hidden` archives all come out of here now;
    // nothing below re-decides it. The flags land in the PER-UNIT channel
    // (`unit_ldflags`) rather than the global one because two roles in the
    // same build may hold different contracts.
    {
        namespace dist = mcpp::build::dist;

        // The output FORMAT is resolved first because the role defaults
        // depend on it: what a shared library should promise is a judgement
        // about a hazard, and the hazard is format-specific (see
        // `dist::default_contract`).
        //
        // Target-keyed, not host-keyed: a Linux-hosted MinGW cross build
        // produces a PE and must take the PE answer.
        // The format the TARGET produces. `isMingwTc` is kept ahead of the
        // table because it recognises a mingw toolchain by more than its
        // triple; everything after it is `dist::format_for`, which is where
        // the question is answered and where it is tested.
        const dist::Format format = targetObjectFormat;

        // `static_stdlib` is a faithful alias of the two ends of the contract:
        // its documented meaning has always been exactly self-contained vs the
        // dynamic system runtime. An explicit `cxx_runtime` wins.
        //
        // Every role's contract comes from `role_contracts_of`, the one
        // derivation the refusal of a split runtime reads as well. The role
        // defaults were spelled here once, and that second derivation is why
        // `default_contract` sat with no caller while this file quietly
        // disagreed with it about shared libraries. A project-wide statement
        // (`cxx_runtime = "..."` or `static_stdlib = false`) applies to shared
        // libraries too; only when nobody said anything does a role's own
        // default apply, and on ELF a program or test that loads a C++ shared
        // library of this build takes that library's contract (#646 F3a).
        const dist::RoleContracts contracts = role_contracts_of(plan);

        // Archive lookup, directory half. LLVM lays these out either directly
        // under lib/ (the macOS packages) or under lib/<llvm-triple>/ (the
        // Linux ones), so try both rather than hard-coding one layout. Sorted
        // so the choice cannot depend on directory iteration order.
        auto search_llvm_root = [&](std::string_view name) -> std::filesystem::path {
            if (llvmRootForStdlib.empty()) return {};
            std::error_code ec;
            auto libDir = llvmRootForStdlib / "lib";
            auto direct = libDir / name;
            if (std::filesystem::exists(direct, ec)) return direct;
            std::vector<std::filesystem::path> hits;
            for (auto& e : std::filesystem::directory_iterator(libDir, ec)) {
                std::error_code de;
                if (!e.is_directory(de)) continue;
                auto p = e.path() / name;
                if (std::filesystem::exists(p, de)) hits.push_back(p);
            }
            std::ranges::sort(hits);
            return hits.empty() ? std::filesystem::path{} : hits.front();
        };

        // Does this archive define a given symbol? Answered by scanning the
        // ranlib symbol index, which a BSD/Mach-O archive keeps in its FIRST
        // member — so a bounded read of the head is enough and no toolchain
        // subprocess is involved. Used for exactly one thing: refusing to
        // generate the macOS ordering shim against a libc++ that does not
        // export the symbol it binds. That failure mode is not hypothetical —
        // the first CI round of #336 turned every macOS link into `undefined
        // symbol` — and a check here cannot fail the build the way a bad
        // reference in the generated TU can.
        auto archive_defines = [](const std::filesystem::path& p,
                                  std::string_view sym) -> bool {
            if (p.empty()) return false;
            std::ifstream is(p, std::ios::binary);
            if (!is) return false;
            constexpr std::streamsize kHead = 8 << 20;
            std::string head(static_cast<std::size_t>(kHead), '\0');
            is.read(head.data(), kHead);
            head.resize(static_cast<std::size_t>(is.gcount()));
            return head.find(sym) != std::string::npos;
        };

        dist::MechanismInput mi;
        mi.stdlibId       = linkedStdlib;
        mi.hostIsWindows  = (mcpplibs::os::host() == mcpplibs::os::platform::windows);
        mi.fullStaticLibc = (f.linkage == "static");
        // The CRT model this WHOLE project is being compiled with. Per-role
        // contracts cannot move it: cl bakes _MSVC_MT / _MSVC_MD into the std
        // module, one std module is built per project, and a TU importing the
        // other one fails inside the ucrt headers (#422). The mechanism table
        // needs to know so it can say that out loud rather than silently
        // ignoring a role override.
        mi.msvcStaticCrt  = msvcAbiWantsStaticCrt;
        mi.mingw          = isMingwTc;
        mi.macosFloor     = !macosDeploymentTarget.empty();
        // READ from the one value prepare resolved. The SDK being located for
        // this target IS the statement "this is an Apple cross"; deriving it
        // again from the triple here would be a second answer to a question
        // already settled where the machine's Xcode was consulted.
        mi.appleCrossTarget = !plan.toolchain.base.apple.root.empty();
        mi.format         = format;
        // A SECOND C++ RUNTIME BEHIND THIS LINE -- the plan's island (design
        // 2026-10-26 §6.3), decided once where the graph and the link words
        // are known: a package's private requirement, a word naming the other
        // runtime, or a library on the line that needs it. It used to be a
        // substring search for `stdc++` in these flags, which saw only the
        // second of the three and nothing of the first or the third.
        mi.foreignCxxRuntime = plan.cxxIsland.has_value();
        // Bare metal short-circuits the whole table: the archives found below
        // are the HOST's, and linking them into a riscv64 image fails with
        // "incompatible with elf64lriscv". See MechanismInput::freestanding.
        if (auto ft = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple))
            mi.freestanding = ft->is_freestanding();
        // AND THE HOSTED FORM OF THE SAME FACT. The archives the table below
        // reaches for are the PAYLOAD's, and the question is whether this
        // target is served by them.
        //
        // It was `targetCxxRuntime` once, and that was wrong for a C program:
        // the table asked whether a C++ runtime came from the graph, a C
        // program has none, and "no" was read as "so the payload's is right".
        // A program with no C++ runtime needs the driver stopped from adding
        // one just as much as a program that brought its own.
        //
        // IT WAS THEN `system_from_graph()`, WHICH OVERSHOT IN THE OTHER
        // DIRECTION. That is an OR over two layers, and a program whose kernel
        // interface comes from a package while its C library and C++ runtime
        // are the payload's is served by the payload's archives — yet the OR
        // said otherwise and `-nostdlib++` removed the one it needed:
        //
        //     undefined reference to `std::runtime_error::runtime_error(char const*)'
        //     undefined reference to `typeinfo for std::runtime_error'
        //
        // measured on `openkal-linux = "0.5.4"` with a `throw` in main.
        //
        // THE C++ LAYER DECIDES IT. This read `!cAbi.prebuilt()` while the
        // only graph C++ runtime sat over a graph C library, and the two
        // questions were one; `check_layering` still refuses the payload's
        // libc++ over a graph C library, so a graph C library implies a graph
        // C++ runtime. The converse does not hold: a hosted target whose C
        // library is a located SDK can take libc++ from a package
        // (`llvm.libcxx` on the iOS rows, mcpp#630), and asking the C library
        // there answered "payload" and linked the SDK's `-lc++` under objects
        // compiled against the package's headers.
        // A base package's C++ run-time is not the toolchain's either (design
        // 2026-11-10 E5): its libraries are on the link by name, and the
        // payload's archives, built for the payload's host, are not.
        mi.graphCxxRuntime = (plan.targetSide.cxx.fromGraph() && !graphLibstdcxx)
            || !plan.toolchain.base.layers.cxx.empty();
        // A PACKAGE'S RUN-TIME THAT IS BUILT ALREADY has its forms named here
        // (SPEC-002 §2.5); the table chooses between them by the contract.
        if (auto const& built = plan.builtRuntime; built.present()) {
            auto files = [&](std::initializer_list<const std::filesystem::path*> of) {
                std::string words;
                for (auto const* file : of)
                    if (!file->empty()) words += (words.empty() ? "" : " ") + escape_path(*file);
                return words;
            };
            if (!built.archive.empty()) mi.builtStatic = files({&built.compat, &built.archive});
            if (!built.shared.empty())  mi.builtShared = files({&built.compat, &built.beside, &built.shared});
            mi.directLink = plan.platform.fields.link.driver.value == "lld";
        }

        // AND THE DRIVER'S HALF, WHICH IS ASKED FIRST (#634 A6).
        //
        // The search above knows one layout; the Android NDK keeps these
        // archives in its sysroot per API level, the search missed them, and
        // every Android test program degraded to needing `libc++_shared.so`.
        // `runtime_archive_path` asks the driver with the flags this link
        // carries -- the target with its API level, and the configuration
        // bypass when the payload has a cfg -- which is the question the link
        // itself will ask.
        //
        // The same file found both ways keeps the SEARCH's spelling, so a host
        // link line the search already served stays byte-identical (a cache key
        // and a ninja command both read it). A different file means the search
        // guessed: a payload carrying several triples' archives sorts another
        // triple first.
        //
        // Asked only where an answer is used: ELF and Mach-O links of a hosted
        // target whose C++ runtime is the toolchain's. Every other cell of the
        // mechanism table ignores these archives, and a query costs a process.
        const bool driverPlacesArchives =
            (format == dist::Format::Elf || format == dist::Format::MachO)
            && !mi.freestanding && !mi.graphCxxRuntime && !mi.appleCrossTarget;
        std::vector<std::string> driverFlags = mcpp::toolchain::driver_self_words(plan.toolchain);
        if (!plan.toolchain.crossTargetFlag.empty()) driverFlags.push_back(plan.toolchain.crossTargetFlag);
        if (isClangWithCfg) driverFlags.push_back("--no-default-config");
        auto find_archive = [&](std::string_view name) -> std::filesystem::path {
            auto searched = search_llvm_root(name);
            if (!driverPlacesArchives) return searched;
            auto answered = mcpp::toolchain::clang::runtime_archive_path(
                plan.toolchain, driverFlags, name);
            if (answered.empty()) return searched;
            std::error_code ec;
            if (!searched.empty() && std::filesystem::equivalent(searched, answered, ec))
                return searched;
            return answered;
        };

        const bool wantsArchives =
            (contracts.program == dist::Contract::SelfContained
             || contracts.tests == dist::Contract::SelfContained
             || contracts.intermediate == dist::Contract::SelfContained
             || contracts.shared == dist::Contract::SelfContained)
            && linkedStdlib == "libc++";
        // THE ARCHIVES A LINKER SCRIPT OPENS, by file name.
        //
        // A driver may place an archive name on a linker script rather than on
        // an archive: the Android NDK's per-API `libc++.a` is
        // `INPUT(-lc++_static -lc++abi)`. Linking it is correct -- lld reads a
        // script given as an input -- but `--exclude-libs` names the archive a
        // member came from, so hiding `libc++.a` hid nothing (see
        // `MechanismInput::libcxxLinkedArchiveNames`). An archive starts with
        // `!<arch>` and yields nothing here, so a payload whose archives are
        // archives keeps the two default names and its link line.
        auto script_archive_names = [](const std::filesystem::path& p)
            -> std::vector<std::string> {
            std::vector<std::string> names;
            std::error_code ec;
            if (p.empty() || std::filesystem::file_size(p, ec) > 4096 || ec) return names;
            std::ifstream is(p, std::ios::binary);
            std::string text((std::istreambuf_iterator<char>(is)),
                             std::istreambuf_iterator<char>());
            if (text.starts_with("!<arch>")) return names;
            auto open = text.find('(');
            auto close = text.rfind(')');
            if (open == std::string::npos || close == std::string::npos || close < open)
                return names;
            auto keyword = text.substr(0, open);
            std::erase_if(keyword, [](unsigned char c) { return std::isspace(c); });
            if (keyword != "INPUT" && keyword != "GROUP") return names;
            std::string token;
            auto flush = [&] {
                if (token.empty() || token == "AS_NEEDED") { token.clear(); return; }
                std::string name;
                if (token.starts_with("-l:"))     name = token.substr(3);
                else if (token.starts_with("-l")) name = "lib" + token.substr(2) + ".a";
                else name = std::filesystem::path(token).filename().string();
                if (!name.empty() && std::ranges::find(names, name) == names.end())
                    names.push_back(std::move(name));
                token.clear();
            };
            for (auto c : std::string_view(text).substr(open + 1, close - open - 1)) {
                if (std::isspace(static_cast<unsigned char>(c)) || c == ',' || c == '('
                    || c == ')')
                    flush();
                else
                    token.push_back(c);
            }
            flush();
            return names;
        };

        if (wantsArchives) {
            auto libcxxA    = find_archive("libc++.a");
            auto libcxxAbiA = find_archive("libc++abi.a");
            // Another target's archives (MechanismInput::foreignCxxArchives): the
            // directory names a triple of another architecture or system.
            if (!libcxxA.empty()) {
                const auto dir = std::filesystem::path(libcxxA).parent_path().filename().string();
                const auto theirs = std::ranges::count(dir, '-') >= 2 ? mcpp::toolchain::triple::parse(dir) : std::nullopt;
                const auto ours = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple);
                auto same_os = [](std::string_view a, std::string_view b) { return a.starts_with(b) || b.starts_with(a); };
                if (theirs && ours && (theirs->arch != ours->arch || !same_os(theirs->os, ours->os))) {
                    mi.foreignCxxArchives = true;
                    mi.foreignCxxTriple = dir;
                    libcxxA.clear();
                    libcxxAbiA.clear();
                }
            }
            mi.libcxxArchive    = libcxxA.empty()    ? std::string{} : escape_path(libcxxA);
            mi.libcxxAbiArchive = libcxxAbiA.empty() ? std::string{} : escape_path(libcxxAbiA);
            {
                auto fromLibcxx = script_archive_names(libcxxA);
                auto fromAbi    = script_archive_names(libcxxAbiA);
                if (!fromLibcxx.empty() || !fromAbi.empty()) {
                    std::vector<std::string> names{"libc++.a", "libc++abi.a"};
                    for (auto* list : {&fromLibcxx, &fromAbi})
                        for (auto& n : *list)
                            if (std::ranges::find(names, n) == names.end())
                                names.push_back(n);
                    mi.libcxxLinkedArchiveNames = std::move(names);
                }
            }
            // ELF only: without it the "self-contained" binary still pulls
            // libunwind.so.1. Mach-O's libc++abi.a carries its own unwinder.
            if (mi.format == dist::Format::Elf) {
                auto unwindA = find_archive("libunwind.a");
                if (!unwindA.empty()) mi.libunwindArchive = escape_path(unwindA);
            } else {
                // Searched without the leading underscore so the same needle
                // matches the ELF (`_ZN...`) and Mach-O (`__ZN...`) spellings.
                mi.streamInitSymbolPresent =
                    archive_defines(libcxxA, "ZNSt3__18ios_base4InitC1Ev");
            }
        }

        // "Explicit" = a human wrote it down. `static_stdlib = false` counts:
        // nobody sets a flag to its default to get non-default behavior.
        const bool explicitBase   = contracts.programStated;
        const bool explicitTests  = contracts.testsStated;
        const bool explicitShared = contracts.sharedStated;
        // Read by `mcpp pack` (#718): an explicit `--mode system` outranks a
        // DEFAULTED toolchain-coupled contract (resolved to host-coupled
        // instead of a mode contradiction), but not a stated one — the same
        // "explicit outranks a default" rule the pack mode / cxx_runtime
        // refusal already follows for an explicit request no toolset can meet.
        f.programCxxRuntimeStated = explicitBase;

        // Report a role's degradation only if this build HAS that role.
        //
        // The contract is still RESOLVED for every role — `ldStdlibByRole` is
        // indexed on demand and must be total. What is gated is the WARNING:
        // telling a project with no shared library what its shared libraries
        // promise is not information, and with four roles an unconditional
        // report turns one honest warning into a wall of them.
        auto role_is_built = [&](dist::Role r) {
            return std::ranges::any_of(plan.linkUnits, [&](auto const& lu) {
                return role_of(lu.kind) == r;
            });
        };

        bool wantsToolchainRuntime = false;

        for (auto [role, requested, wasAsked] : {
                 std::tuple{dist::Role::Distributable, contracts.program,      explicitBase},
                 std::tuple{dist::Role::Test,          contracts.tests,        explicitTests},
                 std::tuple{dist::Role::Intermediate,  contracts.intermediate, explicitBase},
                 std::tuple{dist::Role::SharedLibrary, contracts.shared,       explicitShared}}) {
            mi.role            = role;
            mi.requested       = requested;
            mi.explicitRequest = wasAsked;
            auto r = dist::resolve(mi);
            auto i = static_cast<std::size_t>(role);
            f.ldStdlibByRole[i]  = r.unitFlags;
            f.ldStdlibCByRole[i] = r.unitFlagsC;
            f.contractByRole[i] = r.effective;
            if (r.streamInitShim) f.needsStreamInitShim = true;
            // Only a role this build actually HAS may pull DLLs into the
            // output tree. The contract is resolved for every role because
            // `ldStdlibByRole` must be total; staging files is a side effect
            // on disk, and a project with no test binaries should not get a
            // CRT copied beside nothing.
            if (r.deployToolchainRuntime && role_is_built(role))
                wantsToolchainRuntime = true;
            if (!r.diagnostic.empty() && role_is_built(role))
                f.diagnostics.push_back(std::format(
                    "{} target: {}", dist::to_string(role), r.diagnostic));
        }
        // ── What sits beside the program (mcpp.build.runtime_placement) ──
        //
        // THE GATE IS THE ABI AND A REDISTRIBUTABLE DIRECTORY, NOT THE
        // COMPILER (#718). `msvcRedistDir` is its own field, set for cl AND
        // for clang++ on the MSVC ABI alike (`enrich_toolchain_from_cl` /
        // `bind_msvc_sysroot`) -- unlike `linkRuntimeDirs`, which on the LLVM
        // row holds the LLVM payload's OWN runtime directories and must not be
        // searched here: copying those beside a Windows program would stage
        // the wrong files.
        //
        // The contract governs the kind: any built role that is
        // toolchain-coupled carries the chosen set; otherwise the program's
        // own contract decides, host-coupled placing no copy of the runtime
        // and self-contained placing one only for a dependency that brings a
        // runtime name.
        namespace rp = mcpp::build::runtime_placement;
        const bool msvcAbi = mcpp::toolchain::is_msvc_target(plan.toolchain);
        rp::CrtPolicy policy = rp::CrtPolicy::NotApplicable;
        if (msvcAbi) {
            const auto program =
                f.contractByRole[static_cast<std::size_t>(dist::Role::Distributable)];
            if (wantsToolchainRuntime)                          policy = rp::CrtPolicy::Carry;
            else if (program == dist::Contract::HostCoupled)    policy = rp::CrtPolicy::System;
            else                                                policy = rp::CrtPolicy::Static;
        }
        rp::Input in;
        in.crt = policy;
        in.versionOf = [](const std::filesystem::path& p) {
            return mcpp::pack::binfmt::pe_file_version(p);
        };
        using Origin = BuildPlan::DeployFile::Origin;
        for (auto const& d : plan.runtimeDeployFiles)
            in.candidates.push_back({d.sources, d.dest,
                                     d.origin == Origin::Derived ? rp::Kind::Derived
                                                                 : rp::Kind::Declared});
        if (msvcAbi && policy != rp::CrtPolicy::System
            && !plan.toolchain.base.msvc.redistDir.empty()) {
            std::vector<std::filesystem::path> sources;
            std::error_code ec;
            for (auto const& e : std::filesystem::directory_iterator(
                     plan.toolchain.base.msvc.redistDir, ec)) {
                if (!e.is_regular_file(ec)) continue;
                auto ext = e.path().extension().string();
                std::ranges::transform(ext, ext.begin(),
                    [](unsigned char c) { return std::tolower(c); });
                if (ext != ".dll") continue;
                sources.push_back(e.path());
            }
            // Directory order is not a stable input: this list reaches
            // build.ninja, and a graph that differs between two runs of the
            // same build re-runs edges for no reason.
            std::ranges::sort(sources);
            for (auto const& src : sources)
                in.candidates.push_back({{src}, plan.productDir / src.filename(),
                                         rp::Kind::Toolchain});
        }
        auto decision = rp::resolve(in);
        for (auto& p : decision.placed)
            f.runtimeDeploy.push_back({std::move(p.sources), std::move(p.dest),
                                       p.kind == rp::Kind::Derived   ? Origin::Derived
                                       : p.kind == rp::Kind::Toolchain ? Origin::Toolchain
                                                                       : Origin::Declared});
        f.runtimeNotes    = std::move(decision.notes);
        f.runtimeWarnings = std::move(decision.warnings);
        f.runtimeErrors   = std::move(decision.errors);
        switch (policy) {
            case rp::CrtPolicy::NotApplicable: f.runtimeCrtPolicy = "not-applicable"; break;
            case rp::CrtPolicy::Carry:         f.runtimeCrtPolicy = "carry"; break;
            case rp::CrtPolicy::System:        f.runtimeCrtPolicy = "system"; break;
            case rp::CrtPolicy::Static:        f.runtimeCrtPolicy = "static"; break;
        }
        if (decision.crtVersion) f.runtimeCrtVersion = decision.crtVersion->str();
        if (decision.crtKind)    f.runtimeCrtKind = std::string(rp::to_string(*decision.crtKind));
        // Two roles usually share a contract, so they usually share a
        // complaint; report each distinct one once.
        std::ranges::sort(f.diagnostics);
        f.diagnostics.erase(std::ranges::unique(f.diagnostics).begin(),
                            f.diagnostics.end());
    }

    std::string runtime_dirs;
    if (mcpp::toolchain::platform::supports_rpath()) {
        // Toolchain runtime dirs (glibc/gcc) as before...
        for (auto& dir : plan.toolchain.linkRuntimeDirs) {
            runtime_dirs += " -L" + escape_path(dir);
            runtime_dirs += " -Wl,-rpath," + escape_path(dir);
        }
        // Dependency/runtime provider search comes from LinkIntent and is
        // rendered separately.  In particular runtimeSearchDirs contributes
        // RUNPATH only; it must never become a link-time -L path.
        //
        // The private libc directory is NOT emitted here: the link model
        // already puts it in the artifact's RUNPATH wherever a payload exists
        // (`-L<glibc> -Wl,-rpath,<glibc>` next to --dynamic-linker), and this
        // link line has a hard 128KiB ceiling that real workspaces already
        // spend 43% of. `208_private_libc_stays_in_the_binary.sh` asserts that
        // coverage, so if a toolchain ever stops providing it the failure is a
        // red test rather than a silent loss of dlopen() resolution.
    }

    // For Clang with payload paths: the payload C runtime — -B so the driver
    // resolves Scrt1.o/crti.o/crtn.o inside the payload (the driver never
    // consults -L for CRT objects; without -B it silently falls back to the
    // host's /lib or, on hosts without a system toolchain, passes bare names
    // that lld cannot open — issue #195), -L/-rpath for -lc/-lm, and the
    // payload's dynamic linker.
    //
    // Only for clang-with-cfg, and only in PayloadFirst. Every other
    // combination already has these flags: the gcc branch above assigns
    // `link_toolchain_flags = lm.link_flags(...)` for any mode but None, and
    // the clang branch adds them for Sysroot. Emitting them here as well put
    // the whole C-runtime group on the line twice -- harmless to correctness,
    // but the link line has a hard 128KiB ceiling (MAX_ARG_STRLEN) that real
    // workspaces already spend 43% of.
    std::string payload_ld;
    // AND NOT WHEN THE TARGET SIDE COMES FROM THE GRAPH — the second half of
    // the replacement made where `link_toolchain_flags` is built. `lm` describes
    // THIS MACHINE's C runtime: `-B`/`-L` into the payload and this host's
    // dynamic loader. Measured 2026-08-23, with the correct linker already
    // running for a macOS cross:
    //
    //     ld64.lld: error: unknown argument
    //       '--dynamic-linker=…/xim-x-glibc/2.44/lib64/ld-linux-x86-64.so.2'
    //
    // The first replacement alone was not enough, and that is the finding:
    // the C-runtime group reaches the link line through TWO channels, and a
    // reader who fixed one saw the identical error and could reasonably
    // conclude the fix had not worked.
    //
    // AND THE CONDITION IS THE SAME ONE, MADE CORRECT THE SAME WAY. This
    // asked `crossTargetFlag.empty()` — "was `--target` typed" — where it meant
    // "does the graph supply the C library". `cAbi.prebuilt()` is that
    // question. The comment above says the group reaches the link line through
    // two channels; it is the same substitution on both, and fixing only the
    // first left `-B`, `-L` and the loader missing while
    // `-stdlib=libc++`/`--rtlib`/`--unwindlib` had already come back — the
    // partial state e2e 295 reported and this line completes.
    if (isClangWithCfg
     && plan.targetSide.cAbi.prebuilt()
     && lm.mode == mcpp::toolchain::CLibMode::PayloadFirst)
        payload_ld = lm.link_flags(ninjaEsc);
    // GCC: replace the payload's patched `*link:` with the pristine one, so
    // its accumulated rpath entries do not reach the artifact. Must come
    // BEFORE our own -Wl flags is not required (specs are processed by the
    // driver, not positionally against -Wl), but keeping it adjacent to the
    // payload flags keeps the C-runtime decisions in one place on the line.
    //
    // Quoted the way include_token quotes: `-specs=` and the path are ONE argv
    // word, so the prefix is joined first and the whole token quoted after --
    // quoting only the path would put the opening quote in the wrong place.
    // `escape_path` alone is not enough here: it adds ninja's `$` escapes and
    // nothing else, while ninja hands the command to `sh -c`. This path is the
    // only payload flag that lives under the PROJECT rather than the payload,
    // so it is the only one a spaced project directory splits:
    // `cannot read spec file '/tmp/tmp.XXX/my'` for a project in `my project`
    // (e2e 179, on CI -- no local path here has a space).
    if (!plan.gccCleanSpecs.empty())
        payload_ld = " " + shell_quote_arg(escape_ninja_chars(
                               "-specs=" + plan.gccCleanSpecs.string()))
                   + payload_ld;

    std::string link_extra;
    if (prof.lto)   link_extra += " -flto";
    if (compressDebug) link_extra += " -gz=zlib";
    if (prof.strip) link_extra += " -s";

    // A BASE PACKAGE'S RUN-TIMES ON THE LINK (design 2026-11-10 E5): where its
    // compiler runtime stands (`compiler_runtime_dir`: clang reads it as its
    // resource directory, gcc through `-B`), and, when it supplies the C++
    // layer, its `ldflags` in place of the driver's own C++ library, which
    // names the toolchain's. The run-time directory is as much a C link's as a
    // C++ one's (`kLinkDriverFlagsC` states the same of the driver's own
    // selection); the C++ library's words belong to the C++ link alone, and
    // only while the base is what supplies that layer: when a package of the
    // graph or the platform supplies it (`provides`, a platform's `layers`),
    // the base's C++ library is withheld from the link as its headers are
    // withheld from the compile, so one image has one C++ run-time.
    auto base_link_words = [&](bool cxx) {
        std::string words;
        auto const& L = plan.toolchain.base.layers;
        if (!L.compilerRuntimeDir.empty())
            words += plan.toolchain.compiler == mcpp::toolchain::CompilerId::Clang
                ? " -resource-dir=" + ninjaEsc(L.compilerRuntimeDir)
                : " -B" + ninjaEsc(L.compilerRuntimeDir);
        if (cxx && !L.cxx.empty() && !L.ldflags.empty() && !plan.targetSide.cxx.fromGraph()) {
            words += " -nostdlib++";
            for (auto const& w : L.ldflags) words += " " + ninja_command_word(w);
        }
        return words;
    };

    // MinGW PE link — keyed on the TARGET (is_mingw_target), NOT the host: a
    // Linux-hosted cross build produces exactly the same PE link as a native
    // Windows MinGW build (host≠target). No rpath/loader/payload model. Static
    // + libstdc++exp (std::print's __open_terminal/__write_to_terminal live in
    // libstdc++exp.a, not plain libstdc++). Self-contained binutils → no -B.
    // AND ONLY WHILE THE PAYLOAD IS THE TARGET, which is what the paragraph
    // above assumes without saying so: `x86_64-w64-mingw32-g++` needs no
    // `--target` because it HAS no other. When the target side comes from the
    // dependency graph the compiler is an ordinary retargetable clang, and this
    // branch is one of three shaped by the HOST rather than by the target — see
    // the replacement below, which covers all three at once.
    //
    // THE SAME PREDICATE AS THE REPLACEMENT, BECAUSE THEY ARE COMPLEMENTARY.
    // "covers all three at once" is only true while the two conditions are each
    // other's negation; if this one said `system` and that one said `C library`,
    // a mingw build whose kernel interface came from the graph and whose C
    // library did not would enter neither, and emit no link line at all.
    if (isMingwTc && plan.targetSide.cAbi.prebuilt()) {
        // `-static` / `-static-libstdc++` now come from the contract table via
        // unit_ldflags (dist::Format::Pe) — the whole-link `-static` is what
        // "self-contained" means here, since the piecemeal recipe still leaves
        // libwinpthread-1.dll behind.
        std::string mingw_stdexp;
        if (caps.stdlib_id == "libstdc++")
            mingw_stdexp = " -lstdc++exp";
        // `crossTarget`, BECAUSE THE PARAGRAPH ABOVE STATES A PRECONDITION
        // THE CONDITION DOES NOT CHECK: "`x86_64-w64-mingw32-g++` needs no
        // `--target` because it HAS no other".
        //
        // `is_mingw_target` answers "is the TARGET mingw", and that is true for
        // a retargetable clang aimed at `x86_64-w64-windows-gnu` — which does
        // have another target, and whose link line must say which. Measured
        // 2026-08-26 on Linux, llvm@22.1.8, `--target x86_64-windows-gnu`:
        //
        //     ldflags =                                  ← empty
        //     ld.lld: error: obj/main.o: unknown file type
        //
        // The object was a correct `Intel amd64 COFF`. Without `--target=` the
        // driver linked as the host, so `-fuse-ld=lld` selected the ELF flavour
        // — the identical sentence the comment beside `crossTarget` records for
        // a Mach-O cross, reached through this branch instead.
        //
        // Not a new condition but the string that names the machine: a mingw
        // g++ has an empty `crossTargetFlag`, so this is the identity for the
        // case the paragraph was written about, and the fix for the other one.
        // CLANG PAIRED WITH THE MinGW-w64 PAYLOAD (SPEC-016 §6): the payload
        // is the sysroot, libstdc++ and libgcc its runtime, lld the linker;
        // `-pthread` because the payload's threads are winpthreads, which the
        // clang driver does not add by itself.
        // A BASE PACKAGE THERE (E9) states libc++, libunwind and compiler-rt;
        // the compiler runtime is read from the directory the base names
        // (`[build] compiler_runtime_dir`), a resource directory of the link only,
        // since the payload's own holds no runtime for this target.
        auto const& layers = plan.toolchain.base.layers;
        const std::string paired = plan.toolchain.pairedSysroot.empty() ? std::string{}
            : layers.cxx == "libc++"
            ? " --no-default-config --sysroot=" + ninjaEsc(plan.toolchain.pairedSysroot)
              + " -stdlib=libc++ -rtlib=compiler-rt --unwindlib=libunwind -fuse-ld=lld"
            : " --no-default-config --sysroot=" + ninjaEsc(plan.toolchain.pairedSysroot)
              + " -stdlib=libstdc++ -rtlib=libgcc -fuse-ld=lld -pthread";
        f.ld = std::format("{}{}{}{}{}{}", crossTarget, paired, link_intent_ld,
                           user_ldflags, mingw_stdexp, link_extra);
        // A static link over a base takes its archives, not the import
        // libraries beside them (`libc++.dll.a`), which lld prefers otherwise.
        const std::string baseStatic =
            !plan.toolchain.pairedSysroot.empty() && !layers.cxx.empty() && f.linkage == "static"
            ? " -static" : "";
        f.ld += baseStatic + base_link_words(true);
        // `-lstdc++exp` is named explicitly, so swapping g++ for gcc would not
        // drop it — the C line has to leave it out.
        f.ldC = std::format("{}{}{}{}{}{}", crossTarget, paired, link_intent_ld,
                            user_ldflags, link_extra, baseStatic);
        f.ldC += base_link_words(false);
        return f;
    }

    // THE PART OF THE LINK LINE THAT BELONGS TO THE TARGET, NOT THE PAYLOAD.
    //
    // Empty on every platform whose kernel interface is an instruction rather
    // than a library — Linux's is `syscall`, so a self-contained libc from the
    // dependency graph really does replace everything the payload contributed.
    // Darwin's interface IS a library (`libSystem`), so a Mach-O link needs the
    // SDK whoever supplies libc.
    //
    // Written by the macOS branch below and read by the graph replacement after
    // it: one value, written once, so the two cannot disagree about what
    // survives a replacement. Declared here rather than inside either, because
    // the ordering between them is the whole point.
    std::string platformAnchor;
    // WHICH BRANCH, asked of the host AND the target (see `link_shape`). The
    // format is `targetObjectFormat`, the one the contract table reads.
    const LinkShape linkShape = link_shape(current_link_host(), targetObjectFormat,
                                           isMsvcDialect);
    if (linkShape == LinkShape::MsvcLinkExe || linkShape == LinkShape::PeLld) {
        if (linkShape == LinkShape::MsvcLinkExe) {
            // Native cl.exe: link.exe does the link (SeparateLinker). Search
            // paths for dependency runtime import libs via /LIBPATH; user
            // ldflags pass through verbatim; GNU link_extra (-flto/-s) does
            // not apply.
            f.ldBinary = mcpp::toolchain::link_tool(plan.toolchain);
            // `/LTCG` whenever LTO is requested: link.exe restarts with it on
            // the first `/GL` object anyway, and says so on every link.
            f.ld = link_intent_ld + user_ldflags + (prof.lto ? " /LTCG" : "");
            f.ldC = f.ld;   // link.exe: no driver, nothing implicit to elide
            return f;
        }
        // PE link, MSVC-ABI Clang (native MinGW is handled by the target-keyed
        // branch above and has already returned): no rpath/loader/payload —
        // MSVC STL/SDK come via the driver.
        //
        // `-fuse-ld=lld` is the one thing that IS needed, and it removes the
        // last object-count ceiling in the build.
        //
        // WHY IT SURFACED NOW. #344 gave every dependency's objects a
        // per-package directory, because the previous layout let one cache
        // entry hold two different ones. Necessary, and it made every object
        // path longer — the same link edge went from 56 840 to 161 687 bytes
        // on linux. mcpp-index's CI had been pinned to 2026.8.3.3, one release
        // BEFORE that, so its windows leg had never linked with the longer
        // paths. Raising that pin is what first reached link.exe's limit:
        //
        //     C:\…\Temp\response-4b66e9.txt : fatal error LNK1170: line in
        //     command file contains 135135 or more characters
        //
        // WHY THE PREVIOUS FIX DID NOT COVER IT. 2026.8.5.3 made mcpp's own
        // response file newline-separated. That was necessary and is not
        // redundant — under the msvc dialect mcpp invokes link.exe directly,
        // and that file is ours. But here clang is the driver: it reads our
        // file and writes a SECOND one for the linker, on a single line. No
        // amount of formatting on our side reaches a file clang generates.
        //
        // WHY THIS IS NOT A WORKAROUND. It does not raise a threshold; it
        // removes the class. lld parses response files through LLVM's
        // tokenizer, which has no per-line limit, so nothing here scales with
        // the number of objects any more. Nor can the paths simply be made
        // shorter: the per-package component is what #344 needs, and the rest
        // is the source tree's own layout. And it removes an inconsistency
        // rather than adding a special case — linux and macOS already link
        // with lld (kLinkDriverFlags); windows was the only platform left on
        // the system linker, and the only one with a per-line ceiling.
        //
        // Native cl.exe (isMsvcDialect, returned above) keeps link.exe: there
        // the response file is ours, and 2026.8.5.3 already fixed it.
        // `full_static` IS ON THIS LINE, AND IT WAS NOT.
        //
        // The two branches below both carry it; this one did not, and nothing
        // showed because a Windows host's `-static` for an ELF target was
        // arriving from the C++ runtime contract instead — which had chosen the
        // PE cell, because the FORMAT question above was being answered by
        // asking which machine was building. Correcting that answer removed the
        // flag, and the artefact this job asserts about changed shape:
        //
        //     mcpp-linux-musl: ELF 64-bit LSB executable, x86-64, …
        //       dynamically linked, interpreter /lib/ld-musl-x86_64.so.1
        //
        // where every other host produces a static one. ⇒ Whole-program static
        // linkage is a property of the TARGET (`target_supports_full_static`
        // plus the manifest's `linkage`), so it belongs on every host's line.
        // CLANG ON THE MSVC ABI: the link half of what the compile line says.
        // The driver derives the toolset's and the SDK's library directories
        // from these rather than from the machine; empty without a toolset.
        const auto msvcSysroot =
            mcpp::toolchain::render_tokens(lm.msvc_driver_tokens(ninjaEsc));
        // THE CRT WORD REACHES THIS LINE TOO (#649 E10, #718). The clang
        // driver chooses `-defaultlib:` at LINK time independently of what
        // the objects were compiled with — measured with `-fms-runtime-
        // lib=dll` at compile time only: the objects carried `--dependent-
        // lib=msvcrt`, and the link step still passed `-defaultlib:libcmt`.
        // `msvcAbiCrtWord` is the same word the compile line above carries,
        // so a link run without recompiling (an incremental relink) cannot
        // ask the driver for a different CRT than the objects already have.
        const std::string msvcAbiCrtLd =
            msvcAbiCrtWord.empty() ? std::string{} : (" " + msvcAbiCrtWord);
        // Keep the target on the driver link too, or clang selects the host CRT.
        f.ld = std::format("{}{}{} -fuse-ld=lld{}{}{}{}", full_static, crossTarget,
                           msvcAbiCrtLd, msvcSysroot, link_intent_ld,
                           user_ldflags, link_extra);
        f.ldC = f.ld;   // the CRT model applies to C TUs on this ABI too
    } else if (linkShape == LinkShape::AppleSdk) {
        // macOS. The C++ runtime itself is decided by the contract table above
        // (dist::Format::MachO) and rides unit_ldflags; what is left here is
        // the rest of the macOS link:
        //
        // 1. deployment target — mirror MACOSX_DEPLOYMENT_TARGET onto the
        //    link command line so it doesn't depend on env propagation. The
        //    static-libc++ mechanism exists to make this floor REAL: `-lc++`
        //    resolves to the SYSTEM /usr/lib/libc++.1.dylib, which caps the
        //    runnable version at the build host's OS (std::print's
        //    __is_posix_terminal support symbol only exists in macOS 15's
        //    libc++, so a minos-14 binary died at launch on macos-14 CI).
        // 2. linker — use LLVM's own lld (same as the Linux clang path)
        //    instead of Xcode's ld: the system ld's version floats with
        //    the host Xcode (observed: Xcode 15.4's ld aborting at launch
        //    on macos-14 CI when its libc++ resolution was diverted), and
        //    lld ships with the exact toolchain doing the compile.
        //
        // TODO(macos-floor-11): the official LLVM archives are built for
        // macOS 14; supporting 11-13 needs a custom libc++ build shipped
        // via xlings-res (data-only change — swap the archive source).
        // Tracked in xlings
        // .agents/docs/2026-06-05-macos-min-version-support.md §5.
        // APPLE HAS TWO PLATFORMS HERE NOW, AND THE HOST IS ONLY THE FIRST.
        //
        // This branch is selected by the HOST (`needs_explicit_libcxx`), which
        // was the same question while macOS was the only Apple target: a macOS
        // host built for macOS. The iOS rows are built on the same host for
        // another platform, and two tokens below are platform-specific --
        // which SDK, and which deployment-target flag. `appleSdkRoot` being
        // non-empty is what says the target is the cross one; prepare resolves
        // it and refuses there when the SDK cannot be located.
        const bool appleCross = !plan.toolchain.base.apple.root.empty();

        std::string version_min;
        // THE iOS DEPLOYMENT TARGET IS NOT A FLAG HERE, AND THAT IS ONE
        // MECHANISM RATHER THAN TWO. It travels in the effective triple --
        // `arm64-apple-ios18.0`, `arm64-apple-ios18.0-simulator`, Apple's own
        // spellings -- which fully determines the platform and the minimum,
        // and `crossTarget` already carries that triple onto both the compile
        // and the link line. macOS keeps its flag because its effective triple
        // is also versioned and the flag was documented as insurance against
        // env propagation; adding the iOS equivalent would be a second place
        // that answers a question the triple already answered, and clang
        // refuses the macOS flag against an iOS triple outright.
        if (!appleCross && !macosDeploymentTarget.empty()) {
            version_min = " -mmacosx-version-min=" + macosDeploymentTarget;
        }
        // Pass the macOS SDK to the LINKER explicitly. The link otherwise relies
        // on clang's implicit SDK detection (xcrun/SDKROOT → ld64 -syslibroot)
        // to resolve -lSystem and friends. On a clean Xcode (CI) that works, so
        // the gap is latent; but on a machine where that detection fails —
        // misconfigured `xcode-select`, Command-Line-Tools-only, or a freshly
        // installed bundled clang — ld64.lld dies with "library not found for
        // -lSystem". -isysroot makes it deterministic regardless of the host's
        // developer-tools state. (compile side already gets --sysroot above.)
        //
        // FOR THE CROSS ROWS IT IS THE LOCATED iOS SDK, and the same
        // determinism argument applies with more force: the payload's cfg
        // names the macOS SDK, so without this the link resolves `-lSystem`
        // and `-lc++` from the wrong platform's stubs. Measured 2026-09-11 on
        // macos-15 with the correct `-isysroot` on the command line and the
        // cfg NOT suppressed:
        //
        //   ld64.lld: error: .../MacOSX.sdk/usr/lib/libc++.tbd(...) is
        //     incompatible with arm64 (iOS Simulator18.0.0)
        //
        // which is why the cross path also carries `--no-default-config`.
        //
        // The choice is `link_sdk`'s, which the build programs read as well.
        std::string macos_sdk;
        if (const auto sdk = link_sdk(plan.toolchain); !sdk.empty())
            macos_sdk = " -isysroot " + escape_path(sdk);
        // AND KEPT, BECAUSE THE GRAPH BRANCH BELOW REPLACES THIS LINE.
        //
        // `-isysroot` and the deployment floor describe the TARGET OS. Every
        // other token here describes the payload — which is exactly what a
        // graph-supplied C library replaces — so when that replacement runs it
        // must carry these two across. It did not, and the failure was the one
        // the comment above predicts, on a stack whose C library came from the
        // graph (measured 2026-08-25, openkal-musl on macos-14):
        //
        //     ld64.lld: error: library not found for -lSystem
        //     ld64.lld: error: undefined symbol: clock_gettime_nsec_np
        //
        // A Mach-O link needs the SDK whoever supplies libc, because on Darwin
        // the platform interface IS a library. Linux needs no equivalent: its
        // kernel interface is an instruction, so a self-contained libc from the
        // graph really does replace everything.
        // AND AN APPLE CROSS LINK HAS TO SAY WHICH PLATFORM, WHICH THIS
        // BRANCH NEVER DID.
        //
        // `--target=` lives in `link_toolchain_flags`, and the note two
        // hundred lines below records that ONLY THE THIRD BRANCH EVER
        // CONSUMED IT -- correct while this branch meant "a macOS host
        // building for macOS", where the driver's default target is the
        // answer. An iOS row is the first target this branch serves that the
        // driver would get wrong, and the artefact of a link told nothing is
        // a macOS binary that compiled as iOS.
        //
        // `--no-default-config` for the same reason it is emitted on the
        // compile side: that cfg names the located macOS SDK, and a link that
        // reads it resolves `-lSystem` and `-lc++` from the wrong platform's
        // stubs -- measured, see `macos_sdk` above.
        //
        // NOT folded into `platformAnchor`: that string is re-used by the
        // graph-supplied-target replacement below, which assembles its own
        // `--target=` and `--no-default-config`, and appending them twice
        // would make the outcome depend on the driver's flag ordering.
        //
        // The target is named whenever the compile named it, not only for an
        // Apple cross SDK: `x86_64-macos` on an Apple-silicon host compiles
        // x86_64 objects, and a link told nothing ran for arm64 and found no
        // `main` among them (measured on macos-15-arm64).
        std::string apple_cross_ld = crossTarget;
        if (appleCross && isClangWithCfg) apple_cross_ld += " --no-default-config";
        platformAnchor = macos_sdk + version_min;
        f.ld = std::format("{}{}{}{} -fuse-ld=lld{}{}{}{}", full_static,
                           b_flag, apple_cross_ld, macos_sdk, version_min,
                           link_intent_ld, user_ldflags, link_extra);
        // macOS decides the C++ runtime in the contract table (MachO), which
        // rides unit_ldflags — this line has nothing C++-only on it.
        f.ldC = f.ld;
    } else {
        // libatomic: 16-byte / oversized std::atomic needs the out-of-line
        // __atomic_* libcalls from libatomic, which the driver won't add on
        // its own. Inject `-latomic` (under --as-needed) after runtime_dirs
        // so its -L entries are on the search path; self-guards on the lib
        // actually being present (see atomic_link_flag).
        // THE THIRD CHANNEL. `libatomic` is this HOST's, found by looking in
        // the payload's directories, and `--push-state` / `--as-needed` are GNU
        // ld spellings that a Mach-O or PE linker does not have. A target whose
        // runtime comes from the graph gets its own answer to oversized
        // `std::atomic` from that graph.
        // THE THIRD CHANNEL, AND THE LAST ONE. `libatomic` is this HOST's,
        // found in the payload's directories, so it belongs to exactly the
        // group `link_toolchain_flags` and `payload_ld` belong to — and it
        // asked the same wrong question they did. Fixing the first two left
        // e2e 295 reporting a three-flag difference (`-latomic` and its
        // `--push-state`/`--pop-state` pair), which is what sent a reader here.
        std::string atomic_ld =
            plan.targetSide.cAbi.prebuilt()
                ? atomic_link_flag(plan.toolchain.linkRuntimeDirs,
                                   !full_static.empty())
                : std::string{};
        f.ld = std::format("{}{}{}{}{}{}{}{}{}", full_static,
                           link_toolchain_flags, b_flag, runtime_dirs,
                           link_intent_ld, atomic_ld, payload_ld,
                           user_ldflags, link_extra);
        // Same expression, same operands, one substitution: `-stdlib=libc++`
        // is the only C++-only token that reaches this line. `-static` and
        // `-latomic` are NOT C++ decisions and stay.
        f.ldC = std::format("{}{}{}{}{}{}{}{}{}", full_static,
                            link_toolchain_flags_c, b_flag, runtime_dirs,
                            link_intent_ld, atomic_ld, payload_ld,
                            user_ldflags, link_extra);
    }

    // ── The target side comes from the graph, so the HOST's link is wrong ──
    //
    // THE BRANCHES ABOVE DESCRIBE A LINK AGAINST A PAYLOAD. `link_shape` now
    // routes a target outside the host's own family to the generic branch, but
    // the Apple and PE lines still describe the host platform's payload, and
    // each answer describes a link there: an SDK path, a deployment target, a loader search
    // path, this host's `libatomic`. Every one of them is right when the target
    // is the host or is served by a payload, and wrong when the C library, the
    // C++ runtime and the platform are packages in the dependency graph.
    //
    // ONLY THE THIRD BRANCH EVER CONSUMED `link_toolchain_flags`, WHICH IS
    // WHERE `--target=` LIVES. So a cross build over openkal linked correctly
    // from a Linux host and would have handed a Mach-O or an ELF to a linker
    // told nothing about the target from a macOS or a Windows one. The measured
    // shape of that failure is on record from the PE case, which reached it a
    // different way:
    //
    //     ld.lld: error: obj/…/types.m.o: unknown file type      (× 30)
    //
    // ⇒ Applied LAST and by REPLACEMENT, exactly as the freestanding block
    // below is and for the same reason it is: what came before is not merely
    // unnecessary but wrong, and appending to it would leave the outcome
    // depending on the driver's flag ordering rather than on a decision.
    //
    // AND IT REPLACES A SPECIAL CASE RATHER THAN ADDING ONE. The PE branch
    // above carried its own copy of this for one format; this covers PE, Mach-O
    // and ELF, on every host, with the predicate stated once.
    //
    // What survives, and why each one is not the host's:
    //   full_static          the contract table's, keyed on the target's FORMAT
    //   link_toolchain_flags `--target=`, `--no-default-config`, `-fuse-ld=lld`
    //   link_intent_ld       what the user asked to build (exe/shared/static)
    //   user_ldflags         the manifest's own words
    //   link_extra           `-flto` / `-s`, profile decisions
    //
    // What does not: `b_flag` (this host's binutils), `runtime_dirs` and the
    // `-rpath` beside them (this host's payload directories — measured on a
    // Mach-O link as `-Wl,-rpath,…/lib/x86_64-unknown-linux-gnu`, which ld64
    // accepts and writes into the image), `payload_ld`, `atomic_ld`.
    //
    // AND THE CONDITION IS THE C LIBRARY, NOT THE SYSTEM. Everything the
    // replacement drops is a way of reaching the PAYLOAD's C library, so a
    // build whose C library still comes from the payload must not enter here
    // — however much of the rest of its target side the graph supplies. See
    // the note beside `Layer::prebuilt` in mcpp.targetside, which records what
    // this got wrong and what it cost.
    if (!isFreestandingTarget && !plan.targetSide.cAbi.prebuilt()) {
        // ASSEMBLED HERE RATHER THAN TAKEN FROM `link_toolchain_flags`,
        // BECAUSE THAT STRING IS ONLY POPULATED WHEN THE PAYLOAD HAS A CONFIG
        // FILE (`isClangWithCfg`). The Linux payload ships one and the Windows
        // payload does not, so on a Windows host the replacement emitted no
        // `--target=` at all and clang chose its own default:
        //
        //     lld-link: error: obj/mcpplibs_openkal-linux/src/env.o:
        //       unknown file type                                    (× many)
        //
        // ELF objects handed to lld's MSVC driver. `--target=` is not a
        // property of whether a config file exists; it is the whole content of
        // "which machine is this for".
        std::string graphLd = crossTarget;
        if (isClangWithCfg) graphLd += " --no-default-config";
        // NO C LIBRARY MEANS NO C LIBRARY'S STARTUP FILES EITHER.
        //
        // A hosted target whose C-ABI layer is absent is a real shape, not an
        // incomplete one: a program that calls the platform interface directly
        // — a kernel, a loader, anything that wants the smallest surface it can
        // have — depends on the platform implementation and nothing above it.
        //
        // The driver does not know that. Told to emit for a hosted triple it
        // supplies `crt1.o`, `crti.o`, the gcc startup objects and a dynamic
        // linker, all of them the HOST's, and the hermetic link check reports
        // them one by one:
        //
        //     /lib/x86_64-linux-gnu/crti.o (outside the sandbox)
        //     /usr/lib/gcc/x86_64-linux-gnu/13/crtbeginS.o (outside the sandbox)
        //     /lib64/ld-linux-x86-64.so.2 (outside the sandbox)
        //
        // Measured, and the report names the symptom rather than the cause: the
        // payload is not missing, it is being asked for something this program
        // does not have. The platform package supplies the entry point (its
        // `standalone` feature says so); what the driver must be told is to
        // stop supplying one of its own.
        //
        // `-static` for the same reason, and it is not a policy choice. A
        // dynamic executable names an interpreter in its program headers and
        // the loader resolves its imports at run time; with no C library there
        // is nothing to resolve and no interpreter that belongs to this
        // program. Left off, the driver writes the HOST's:
        //
        //     /lib64/ld-linux-x86-64.so.2 (outside the sandbox)
        //
        // — the one line that survived after `-nostdlib` removed the startup
        // objects, measured.
        if (plan.targetSide.cAbi.absent()) graphLd += " -nostdlib -static";
        // Names a FAMILY; the driver picks the flavour from the target, which
        // is the one part of the selection that is still ours to make.
        //
        // Only for a driver that has lld. A graph-supplied target side does not
        // imply clang — the same packages compiled by gcc are the intended
        // second consumer — and `-fuse-ld=lld` handed to a gcc that was not
        // built with it fails at the link with a message about a missing
        // linker rather than about the choice made here.
        if (plan.toolchain.compiler == mcpp::toolchain::CompilerId::Clang)
            graphLd += " -fuse-ld=lld";

        // AND NO SYSROOT IS THE HOST'S ROOT (#696).
        //
        // The payload link above passes `--sysroot=<subos>`; this replacement
        // passes none, and a clang with no sysroot derives its library search
        // from `/` and, on x86_64, from the host's GCC installation. `-nostdlib`
        // removes the startup files and default libraries but not those
        // directories, so a `-l` the graph did not answer was looked up on the
        // build machine. Measured with clang 22.1.8: `-lm` linked glibc's
        // `s_fmaximum.o` into an x86_64-linux-musl static image on Ubuntu 24.04,
        // and failed on aarch64-linux-musl because glibc's `libm.a` is an x86_64
        // linker script. An empty directory owned by the build is the sysroot
        // that holds nothing of the host's; the C library package answers the
        // names musl answers from libc with its own empty archives.
        //
        // ELF only, and clang only: that is the measured case. PE links through
        // the MinGW driver have the same shape and wait for an inventory of the
        // import libraries they resolve from a host MinGW today; Mach-O keeps
        // the SDK as its declared platform anchor.
        if (plan.toolchain.compiler == mcpp::toolchain::CompilerId::Clang
            && targetObjectFormat == mcpp::build::dist::Format::Elf) {
            graphLd += " --sysroot=" + escape_path(graph_link_sysroot(plan.outputDir));
            f.graphLinkIsolated = true;
        }

        // AND THE TARGET'S OWN ANCHOR SURVIVES THE REPLACEMENT.
        //
        // Everything this branch rebuilds describes the PAYLOAD — its `-B`, its
        // startup objects, its loader — and a graph-supplied C library is
        // exactly what replaces those. `platformAnchor` is the part that does
        // not: on Darwin it is `-isysroot <SDK>` plus the deployment floor,
        // which describe the target OS and are needed however libc arrives.
        //
        // Measured 2026-08-25 without it, on openkal-musl over openkal-macos:
        //
        //     ld64.lld: error: library not found for -lSystem
        //     ld64.lld: error: undefined symbol: clock_gettime_nsec_np
        //
        // — the failure the macOS branch's own comment predicts, caused by this
        // branch discarding the line that prevents it. Empty everywhere else,
        // so no other target's link line moves.
        f.ld = std::format("{}{}{}{}{}{}", full_static, graphLd, platformAnchor,
                           link_intent_ld, user_ldflags, link_extra);
        f.ldC = f.ld;   // no C++ runtime token on this line

        // AND THE SECOND CHANNEL, WHICH THE REPLACEMENT ABOVE DOES NOT REACH.
        //
        // `ldRuntimeFallback` carries `-Wl,-rpath` into this host's subos
        // library view, and it is appended per unit rather than through `f.ld`.
        // Measured on a native openkal build, whose target side is entirely
        // from the graph:
        //
        //     unit_ldflags = -nostdlib++ -Wl,-rpath,…/registry/subos/default/lib
        //
        // It did no harm there, because a program built over these packages
        // links statically and the tag never reaches the image — `readelf -d`
        // reports no dynamic section at all. That is luck rather than design:
        // the path names directories on the machine that built the artifact,
        // and the moment one of these targets produces a dynamic image it is a
        // load-time reference to a directory the target machine does not have.
        //
        // Cleared for the same reason the freestanding block below clears it:
        // a search path belongs to whoever supplies the libraries, and here
        // that is the dependency graph.
        f.ldRuntimeFallback.clear();
        f.ldRuntimeProviders.clear();
    }

    // ── Freestanding: the target has no OS, so most of the above is wrong ──
    //
    // Applied LAST and by REPLACEMENT rather than woven in above, for two
    // reasons. First, every hosted link decision made so far is not merely
    // unnecessary here but actively wrong — crt files, a dynamic linker, the
    // C++ runtime, loader search paths — and appending `-nostdlib` to a line
    // that already carries them leaves the outcome depending on the driver's
    // flag ordering rather than on a decision anyone made. Second, keeping it
    // to one block means the hosted path above is untouched: a target that is
    // not freestanding takes exactly the code it took before.
    //
    // What is NOT decided here: the linker script, the startup objects and the
    // C library. Those are BOARD facts and belong to a BSP package; the engine
    // carries only their ordering, which is the one thing a `build.mcpp`
    // cannot express (`link-search`/`link-lib` are unordered, and there is no
    // verbatim ldflag directive — deliberately).
    if (isFreestandingTarget) {
        if (auto spec = mcpp::freestanding::resolve(
                *mcpp::toolchain::triple::parse(plan.toolchain.targetTriple))) {
            const auto prefix = mcpp::freestanding::compile_prefix(
                *spec, ninja_command_word, plan.toolchain.targetCxxRuntime, plan.toolchain.hostedC);
            f.cxx += prefix;
            f.cc  += prefix;
            f.as  += mcpp::freestanding::assemble_prefix(*spec, ninja_command_word);

            // ── The target's C library, from the TARGET, not from a package ──
            //
            // A hosted target never made anyone write this down: musl rides
            // inside its gcc payload and glibc arrives through PayloadPaths.
            // Bare metal pins a generic clang, which carries no target libc,
            // and until this the gap leaked outward — every board-support
            // package and every library had to declare
            // `[xlings] deps = ["xim:picolibc-riscv@1.8.12"]`, which bound
            // each of them to one libc, one ISA and one version of both.
            //
            // What the engine supplies is exactly the libc's LOCATION. Which
            // objects to start with, which linker script, which libraries —
            // `-lcrt0-semihost` versus a UART crt0 — remain board decisions
            // and stay in the board package. Location is a target fact;
            // selection is a board fact.
            // Compile side: the target's C headers. Link side is NOT here —
            // it goes into LinkInputs below, because the freestanding link
            // line is replaced wholesale and anything added to f.ld here is
            // discarded.
            if (!plan.toolchain.base.multilibInclude.empty()) {
                const auto flag =
                    " -isystem " + ninjaEsc(plan.toolchain.base.multilibInclude);
                f.cxx += flag; f.cc += flag; f.as += flag;
            }

            mcpp::freestanding::LinkInputs in;
            // Absolute path, not `-fuse-ld=lld`: the name resolves through
            // PATH and finds GNU ld on any machine with binutils earlier on
            // it, which then dies with 'unrecognised emulation mode'.
            // Reproduced on this toolchain 2026-08-19.
            in.lld = mcpp::freestanding::resolve_lld(plan.toolchain.binaryPath);
            in.sysrootLib = plan.toolchain.base.multilibLib;
            // `--no-default-config` FIRST, and it is not hygiene.
            //
            // The llvm payload ships bin/clang++.cfg with an unconditional
            // `-Wl,--dynamic-linker=…/ld-linux-x86-64.so.2`, a host `-L` and
            // host `-isystem`s — none of it guarded by target. Replacing the
            // link line without carrying the bypass forward hands those flags
            // back to the driver, and the result is not a link error: it is a
            // RISC-V firmware image with an x86-64 PT_INTERP baked in, which
            // links clean and reports success. Measured, on this very change,
            // before this line existed.
            // TWO SHAPES, AND WHICH ONE IS A PROPERTY OF THE TARGET'S ROW.
            //
            // With an `lldEmulation` the compiler driver is bypassed entirely,
            // because for that target it would hand the link to a host `g++`
            // that cannot take our linker's path — see the column's comment in
            // mcpp.freestanding.target. `--no-default-config` is then not
            // needed either: the payload's clang config file is a DRIVER
            // config, and nothing here runs the driver.
            std::string fsLd;
            // A PLATFORM'S `link.driver = "compiler"` IS HONOURED ON EVERY ROW
            // (mcpp#911 G4): the compiler driver then links, adding the start
            // files and libraries it knows for the target, where the row alone
            // would call ld.lld with its emulation.
            const bool platformCompilerDriver = plan.platform.fields.link.driver.set
                && plan.platform.fields.link.driver.value == "compiler";
            if (!spec->lldEmulation.empty() && !platformCompilerDriver) {
                f.ldDriver = in.lld;
                fsLd = mcpp::freestanding::link_flags_direct(*spec, in, ninjaEsc);
            } else {
                fsLd = isClangWithCfg ? " --no-default-config" : "";
                fsLd += mcpp::freestanding::link_flags(*spec, in, ninjaEsc, ninja_command_word);
            }
            f.ld  = fsLd + user_ldflags;
            f.ldC = f.ld;
            // Nothing hosted survives: these carry payload/sysroot/-B flags
            // that name a C library this target does not have.
            f.sysroot.clear();
            f.bFlag.clear();
            f.ldRuntimeFallback.clear();
            f.ldRuntimeProviders.clear();
            f.linkage = "static";
            // WHEN THE LINKER IS DRIVEN DIRECTLY, EVERY REMAINING DRIVER
            // FLAG IS AN ERROR RATHER THAN A NO-OP. Measured on the first
            // attempt, where two survived the freestanding replacement and
            // reached `ld.lld`:
            //
            //     ld.lld: error: unknown argument '-nostdlib++'
            //     ld.lld: error: unknown argument '-Wl,--disable-new-dtags'
            //
            // The first is the per-role C++ runtime contract; the second is the
            // loader tag, which names a dynamic-section entry an image with no
            // loader does not have. Both are meaningful to a compiler driver
            // and meaningless here, so they are cleared rather than translated.
            if (!f.ldDriver.empty()) {
                for (auto& r : f.ldStdlibByRole)  r.clear();
                for (auto& r : f.ldStdlibCByRole) r.clear();
            }
        }
    }

    // ── A target whose loader supplies the system: the layer rules ──
    //
    // The compile keeps the hosted header model of a graph-supplied C library
    // (`-nostdlibinc`, above); the C++ headers are withheld unless the graph
    // supplies them too, because the payload's were configured for its own
    // operating system.
    if (const auto ot = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple);
        ot && ot->loader_supplies_os()) {
        std::string w;
        if (!plan.targetSide.cxx.fromGraph()) w += " -nostdinc++";
        // A PROGRAM WITH NO C LIBRARY IS A FREESTANDING C ENVIRONMENT, in the
        // standard's sense: nothing defines `strlen`, so the compiler must not
        // turn a loop into a call to it. Measured: `--release` of an image
        // that defines only `memcpy` and `memset` was refused by `okld check`
        // for importing `strlen`, which `-O2` had synthesised.
        if (plan.targetSide.cAbi.absent()) w += " -ffreestanding";
        f.cxx += w;
        f.cc  += w;
        f.as  += w;
    }

    // ── THE PLATFORM'S CONVENTIONS (SPEC-013 §2.5, §4.5) ──
    //
    // Its flags come before every unit's own, so a package adds to a
    // convention and cannot remove one. A platform that links with `ld.lld`
    // itself (`[platform.link] driver = "lld"`, an ok image) gets the link it
    // states, by replacement, after every hosted decision, for the reason the
    // freestanding block gives: the artifact has no loader path, no crt files
    // and no system library of the toolchain's, and what it holds is the
    // graph's, reached through the graph's own `-L`/`-l`.
    {
        auto const& p = plan.platform;
        // Each element one word, quoted for the shell and `$` doubled for
        // ninja, as every other word of a command is.
        auto words = [](const std::vector<std::string>& v) {
            std::string out;
            for (auto const& w : v) out += " " + ninja_command_word(w);
            return out;
        };
        f.cc  += words(p.flags.cflags);
        f.cxx += words(p.flags.cxxflags);
        f.as  += words(p.flags.asmflags);
        if (p.fields.link.driver.value == "lld") {
            f.ldDriver = mcpp::freestanding::resolve_lld_any(plan.toolchain.binaryPath);
            // What the dependencies state of their libraries, as on a driver's
            // line (design 2026-12-25, M15). No run path: the image's loader
            // has none to read.
            auto intent = plan.linkIntent;
            // By the words the manifest states, which the flags of a build's contract leave out of the line: read there,
            // a library beside the project was reported as missing and linked all the same.
            intent.libraries = libraries_at_hand(plan, mcpp::manifest::flag_words(plan.manifest.buildConfig.ldflags));
            f.ld  = words(without_libraries(p.fields.link.flags.value, plan.answeredLibraries))
                  + words(without_libraries(p.flags.ldflags, plan.answeredLibraries))
                  + render_link_intent_flags(intent, LinkIntentFlavor::ElfLinker, false)
                  + user_ldflags;
            // The row's emulation first, as for a bare-metal row (E1).
            if (auto spec = mcpp::freestanding::hosted_spec(plan.toolchain.targetTriple))
                for (auto const& w : mcpp::freestanding::row_link_words(*spec)) f.ld = " " + w + f.ld;
            // `lld` and `lld-link` are the same program, which chooses its
            // flavour from its name or from `-flavor`; a payload that ships
            // one of them and not `ld.lld` is asked for the ELF linker
            // explicitly.
            if (f.ldDriver.stem() != "ld.lld") f.ld = " -flavor gnu" + f.ld;
            if (compressDebug) f.ld += " --compress-debug-sections=zlib";
            f.ldC = f.ld;
            f.sysroot.clear();
            f.bFlag.clear();
            f.ldRuntimeFallback.clear();
            f.ldRuntimeProviders.clear();
            f.linkage = "static";
            // The words of a run-time that is built already name its files;
            // every other cell of the table speaks to a compiler driver.
            if (!plan.builtRuntime.present()) {
                for (auto& r : f.ldStdlibByRole)  r.clear();
                for (auto& r : f.ldStdlibCByRole) r.clear();
            }
        } else {
            f.ld  += words(p.flags.ldflags);
            f.ldC += words(p.flags.ldflags);
        }
        // A linker script the platform states: `-T` is the linker's own flag,
        // and both drivers pass it through.
        if (p.fields.link.script.set) {
            const auto t = " -T " + escape_path(p.fields.link.script.value);
            f.ld  += t;
            f.ldC += t;
        }
    }

    // A BASE PACKAGE'S RUN-TIMES (design 2026-11-10 E5).
    f.ld  += base_link_words(true);
    f.ldC += base_link_words(false);

    // THE LINKER NAMED BY ITS ADDRESS (SPEC-020 §9; mcpp#755, `tools = { ld =
    // ... }`), AFTER EVERY SHAPE HAS BUILT ITS LINE.
    //
    // It was appended inside the Linux clang branch, the only one that consumes
    // `link_toolchain_flags`: on macOS the stated linker entered the fingerprint
    // -- the fast path declined when the wrapper changed -- and took no part in
    // the link, with nothing said (measured in the toolchain lab on macos-15,
    // where `build.ninja` held no `--ld-path`). The words belong to the driver,
    // not to a platform, so they are added once here, for every shape, in the
    // form the target's route reads (`linker_words`): `--ld-path` alone reached
    // neither the MSVC route nor wasm, which reported it unused.
    //
    // Clang only: the fact is set for a clang tree (a gcc toolchain that states
    // `ld` is refused where the declaration is read). A line that runs the
    // linker itself (`ldDriver`, a platform's direct link) is run by it.
    if (plan.toolchain.compiler == mcpp::toolchain::CompilerId::Clang && !plan.toolchain.linker.empty()) {
        if (!f.ldDriver.empty()) {
            f.ldDriver = plan.toolchain.linker;
        } else {
            std::string words;
            for (auto const& w : mcpp::toolchain::linker_words(plan.toolchain, escape_path)) words += " " + w;
            f.ld  += words;
            f.ldC += words;
        }
    }
    // THE DRIVER SEES ITSELF BY THE PATH IT WAS STARTED BY (SPEC-020 §9), on
    // every line it runs, whichever shape built the line: the compile words
    // carry it from `host_compile_tokens` where a shape reads them, and a
    // shape that builds its own line (freestanding, a graph-supplied target
    // side) is given it here. A line the linker runs itself takes no driver
    // word.
    for (auto const& w : mcpp::toolchain::driver_self_words(plan.toolchain)) {
        const auto word = " " + w;
        for (auto* line : {&f.cxx, &f.cc, &f.as})
            if (!line->contains(word)) *line += word;
        if (f.ldDriver.empty())
            for (auto* line : {&f.ld, &f.ldC})
                if (!line->contains(word)) *line += word;
    }

    // THE LINKER'S OWN REPORT (SPEC-004 §8.1, mcpp#931). What the flags name
    // is known when the graph is written; what the linker finds by searching
    // (`-l`, a script's `INPUT`) is known only to the linker, which writes it
    // as a compiler writes its dependency file. Asked of the linker this
    // line runs, on an ELF target: ld64, wasm-ld, lld-link and link.exe
    // write no make rules (LLVM 23.1.3).
    if (!isMsvcDialect && targetObjectFormat == mcpp::build::dist::Format::Elf) {
        const bool direct = !f.ldDriver.empty();
        std::vector<std::string> argv { direct ? f.ldDriver.string() : f.cxxBinary.string() };
        for (auto const& w : link_selection_words(f.ld)) argv.push_back(w);
        // A link that names a dependency file of its own keeps it: GNU ld and
        // ld.lld write one file, the last named, and the engine's option would
        // follow the project's words. The engine then asks for no report, and
        // the link's record holds only the files its words name.
        const bool own = std::ranges::any_of(linkWords, [](const std::string& w) {
            return w.contains("--dependency-file");
        });
        if (mcpp::toolchain::linker_reports_inputs(argv, direct,
                                                   mcpp::toolchain::compiler_env(plan.toolchain))) {
            if (!own)
                f.linkReport = direct ? " --dependency-file=$out.d" : " -Wl,--dependency-file=$out.d";
            else
                mcpp::diag::degraded("build/link-report",
                    "[build] ldflags names its own --dependency-file, so the link records no report "
                    "of what the linker read",
                    "a library the linker finds by searching (-L, -l) relinks the program only when a "
                    "word of the link names it",
                    "remove --dependency-file from [build] ldflags to have mcpp record the link's inputs");
        }
    }

    return f;
}

CompileFlags compute_flags(const BuildPlan& plan) {
    return compute_flags_impl(plan, true);
}

CompileFlags compute_build_contract_flags(const BuildPlan& plan) {
    return compute_flags_impl(plan, false);
}

}  // namespace mcpp::build
