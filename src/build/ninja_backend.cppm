// mcpp.build.ninja — Ninja-backed implementation of Backend.
//
// Layout produced under plan.outputDir = target/<triple>/<fp>/:
//   build.ninja
//   gcm.cache/std.gcm           (symlink/copy of plan.stdBmiPath)
//   gcm.cache/<module>.gcm      (created by GCC during compile)
//   obj/<unit>.o
//   obj/std.o                   (symlink/copy of plan.stdObjectPath)
//   bin/<target>
//
// All compile commands are run with cwd = plan.outputDir, so GCC's implicit
// gcm.cache/ lookup finds both std and our package modules.

export module mcpp.build.ninja;

import std;
import mcpp.build.backend;
import mcpp.manifest;
import mcpp.targetside;
import mcpp.build.plan;
import mcpp.diag;
import mcpp.toolchain.detect;
import mcpp.build.refusal;
import mcpp.toolchain.model;
import mcpplibs.os.platform;
import mcpp.build.record;     // what a build ran, edge by edge (design 2026-11-20 §5.6)
import mcpplibs.os.fs;          // the usage file's spelling for the executor
import mcpp.ui;
import mcpp.log;
import mcpp.build.progress;

export namespace mcpp::build {

class NinjaBackend final : public Backend {
public:
    std::string_view name() const override {
        return "ninja";
    }

    std::expected<BuildResult, BuildError> build(const BuildPlan& plan,
                                                 const BuildOptions& opts) override;
};

// Factory for this backend implementation.
std::unique_ptr<Backend> make_ninja_backend();

// What a command writes when a drive failed. Under a report the failed step's
// package line and diagnostics were written as it failed, and `message`
// would repeat them; what remains is the advice that reads the whole output.
// Without one, both are written now. One function for `build`, `test` and
// `pack`, whose drives are reported alike (pack drive and selection design
// 2026-10-01, A2).
void report_failed_drive(const BuildError& error);

// Writes the module maps the plan's units name (pack drive and selection
// design 2026-10-01, B1) into the plan's build directory: what the backend
// does before a drive, and what `mcpp emit build-database` does for the
// database it prints, whose argument lists name these files.
void write_module_maps(const BuildPlan& plan);

// The ninja mcpp runs for a toolchain: the sandbox-local ninja beside the
// toolchain when there is one, else `ninja` from PATH. One answer for the
// engine's own builds and for the build information (#734 E2).
std::string ninja_program_for(const mcpp::toolchain::Toolchain& tc);
std::string ninja_not_found_advice(const mcpp::toolchain::Toolchain& tc);

// Helper exposed for testing / debugging
std::string emit_ninja_string(const BuildPlan& plan);
// THE COPIES A BUILD NO LONGER PLACES ARE REMOVED (design 2026-11-16 §4.1). A
// file that stops matching a deploy glob leaves its edge, and ninja does not
// remove the output of an edge that is gone, so the copy would stay beside the
// program and in its runtime environment. `placed.list`, beside build.ninja,
// holds the destinations of the previous graph; one that is not among
// `placed` now is removed when it is a file inside `outputDir`.
// `stateDir` holds the plan's list of what it placed (`placed.list`).
void sweep_stale_placements(const std::filesystem::path& outputDir,
                            const std::vector<std::filesystem::path>& placed,
                            const std::filesystem::path& stateDir);
// The same, and when the plan places two or more files beside its programs,
// the placement list the one `stage_list` edge reads (#734 E4), for the caller
// to write as `<outputDir>/placements.list`. Empty when there is no such edge.
// `placed`, when given, receives every destination placed beside a program,
// relative to the output directory (the stale-copy sweep reads it).
std::string emit_ninja_string(const BuildPlan& plan, std::string* placements,
                              mcpp::build::progress::Attribution* attribution = nullptr,
                              std::vector<std::filesystem::path>* placed = nullptr);
std::string filter_ninja_output(std::string_view output,
                                std::span<const std::string> commandPrefixes);
// What a failed build that named no failed step says (mcpp#945): the filtered
// output, or, when the filter leaves nothing, the last lines ninja printed as
// they are -- never a bare "build failed".
// `exitCode` and `ninjaProgram` state how ninja itself ended, where no step
// is named: its status or the signal that ended it, and whether the program
// is the pinned ninja (the one with the correction of ninja-build/ninja#2662).
std::string failure_diagnostics(std::string_view output,
                                std::span<const std::string> commandPrefixes,
                                int exitCode = 0, std::string_view ninjaProgram = {});
// How a ninja that named no failed step ended, one line; empty for status 0.
std::string ninja_exit_note(int exitCode, std::string_view ninjaProgram);

// One ninja run read line by line into its build's report (build progress
// design 2026-09-29, §6.1). `argv` must not carry `--quiet`: the status lines
// are the report's clock. A failed step is reported when ninja prints it: its
// package's line, `error: build failed` once per command, and the step's
// diagnostics filtered as `filter_ninja_output` filters them (every line
// under `verbose`, which also prints each step as `[f/t] <command>`).
struct NinjaRun {
    int         exitCode   = 0;
    bool        timedOut   = false;
    std::string output;             // every line ninja wrote
    bool        reported   = false; // a failed step was reported as it failed
};
NinjaRun run_ninja_reporting(const std::vector<std::string>& argv,
                             std::vector<std::pair<std::string, std::string>> env,
                             std::chrono::milliseconds deadline,
                             mcpp::build::progress::Build& progress,
                             bool verbose,
                             std::span<const std::string> commandPrefixes,
                             mcpp::build::progress::PassKind kind =
                                 mcpp::build::progress::PassKind::Work,
                             const std::function<bool()>& shouldStop = {});

// The goal of the scan pass (build wall-time plan, W2): the dyndep file of
// every unit whose scan waits on no action. Present in build.ninja when the
// graph scans such a unit.
inline constexpr std::string_view kScannedGoal = "_mcpp_scanned";

// The step record of a plan (design §6.3): how the plan names its packages,
// and which package each statement of `attribution` is for.
mcpp::build::progress::Record step_record(const BuildPlan& plan,
                                          const mcpp::build::progress::Attribution& attribution);

// The link flags one executable's `windows_subsystem` / `windows_entry` render
// to (#618). Empty on every object format other than PE, and for the pair of
// defaults. `sep` is `LinkStyle::SeparateLinker`, as for `pe_link_flag`.
// Exported so each row of the rendering table is stated as a unit test.
std::vector<std::string> windows_executable_link_flags(const BuildPlan& plan, bool sep,
                                                       std::string_view subsystem,
                                                       std::string_view entry);

// The link flags an image's `start` symbol renders to (design 2026-10-26
// §24.4 item 9): the ELF entry, and a definition of `__mcpp_start` AS that
// symbol, which turns the linkers' "cannot find entry symbol" warning -- an
// image that links and begins at address 0 -- into an error ("symbol not
// found"). ld.lld, the linker of every freestanding row, has no
// `--require-defined`; `--defsym` with an undefined operand is an error in
// both lld and GNU ld, and costs one absolute alias in the symbol table.
// `direct` is a link driven by `ld.lld` itself rather than by the compiler
// driver. Empty for an empty symbol. Exported so each spelling is a unit test.
std::vector<std::string> start_link_flags(std::string_view start, bool direct);

// Emitter self-check: every ninja rule's command must begin with a program.
//
// Exported so the invariant can be stated against hand-written manifests as
// well as generated ones — the interesting cases (a rule referencing a
// variable nothing defines) are ones `emit_ninja_string` is supposed never to
// produce, so a test that could only reach it through a BuildPlan could not
// assert the checker works. Returns the diagnostic, or nullopt when every
// rule is well-formed. See the definition for why this is not the more
// obvious "no undefined variables" check.
std::optional<std::string> check_rule_commands_name_a_program(
        const std::string& manifest);

// Advice appended to a failed build whose linker output names a replaceable
// function nothing in the graph defines. Empty when there is nothing to add.
//
// The case this exists for reads as a toolchain fault and is not one. A
// freestanding target has no compiled `libc++`, so `operator new` is simply
// absent; the moment a project uses `std::vector` the link fails naming a
// mangled symbol from a header deep inside the standard library, and nothing
// in that message says which package supplies it or that the answer is one
// manifest line. Measured: `undefined symbol: operator new(unsigned long)`
// referenced from `__libcpp_allocate` in `__new/allocate.h`.
std::string link_failure_advice(std::string_view output);

// Design 2026-10-26 §24.4 item 10: the note for a link that failed because an
// image's entry symbol is defined by nothing it links (`start_link_flags`'s
// `--defsym` operand). `statements` are the plan's link units' symbols and
// the statements that named them; empty on the fast path, which then names
// the three places a `start` may come from instead of the one it came from.
std::string start_failure_advice(
    std::string_view output,
    const std::vector<std::pair<std::string, std::string>>& statements);

// The C library said in its manifest which facilities it does not supply, and
// the link has just named one of them (design 2026-09-20 §5.7.5). Both
// linkers' spellings, as `link_failure_advice` above.
//
// WHY THIS IS WORTH A NOTE RATHER THAN LEFT TO THE LINKER. `undefined
// reference to 'fork'` is a true statement and a useless one: it says a symbol
// is missing without saying whether that is a defect, a missing dependency or
// a deliberate limit of the environment this program was built for. The
// manifest already distinguishes those; this reads it back.
std::string c_abi_absent_facility_advice(
    std::string_view output, std::string_view cAbiName,
    const std::vector<mcpp::targetside::CAbiAbsentEntry>& absent);

// THE SAME ADVICE ON BOTH PATHS, WHICH IS WHY THE LIST IS WRITTEN DOWN.
//
// A build reports failure through two channels: this one, which has a plan,
// and the fast path (`mcpp.build.execute`), which deliberately has none. An
// advice attached to only one of them appears or not depending on whether
// build.ninja happened to be up to date, which is the same decision in two
// places wearing a different hat. The plan writes the list beside build.ninja;
// the fast path reads it back and calls the same function.
//
// It is a plain file rather than a field in an existing record because the
// fast path's whole purpose is to read as little as possible: this one is
// opened only after a build has already failed.
void write_c_abi_absent_sidecar(
    const std::filesystem::path& outputDir, std::string_view cAbiName,
    const std::vector<mcpp::targetside::CAbiAbsentEntry>& absent);

// `{name, absent}` read back, or an empty pair when no build wrote one.
std::pair<std::string, std::vector<mcpp::targetside::CAbiAbsentEntry>>
read_c_abi_absent_sidecar(const std::filesystem::path& outputDir);

// WHETHER THE C LIBRARY CAME FROM THE DEPENDENCY GRAPH, for the same two
// channels. `graph_c_library_isolation_advice` explains a missing header by the
// graph's C library closing the host's search; a native build on a managed C
// library also carries `-nostdlibinc` (mcpp.toolchain.linkmodel), so the token
// alone no longer says where the C library came from. The plan knows, writes
// `{name, coordinate}` here when the answer is the graph, and removes the file
// otherwise; the fast path gives the note only when the file is present.
void write_graph_c_library_sidecar(const std::filesystem::path& outputDir,
                                   const mcpp::targetside::Layer& cAbi);

// `{name, coordinate}` read back, or nullopt when the C library is not the graph's.
std::optional<std::pair<std::string, std::string>>
read_graph_c_library_sidecar(const std::filesystem::path& outputDir);

// mcpp#662: the compile-side sibling of `link_failure_advice`, same shape —
// text-matched against RAW ninja output (command lines included; the caller
// must not pass the filtered form), returning advice to APPEND, never
// rewriting what the compiler said.
//
// The case this exists for: a graph-supplied C library closes the compiler's
// own search of the host's copy (`-nostdlibinc`, mcpp.toolchain.hostflags),
// and a package that only ever compiled because a host header filled a gap
// the graph did not now fails determinstically, naming a header the reader
// has never asked for and no decision mcpp made:
//
//     fatal error: 'io.h' file not found
//
// Read on its own this looks like a broken build — the header used to be
// found. The advice names WHY it no longer is and what changed, without
// touching the compiler's own line.
//
// Two conditions, both read from `output` so this needs no BuildPlan: the
// compile command mcpp itself assembled carries `-nostdlibinc` (the token
// that says THIS unit's C library came from the graph — see hostflags.cppm),
// and the compiler's own report contains `file not found`. Neither alone is
// enough: `-nostdlibinc` with no such error is an unrelated failure, and
// `file not found` with no `-nostdlibinc` is an ordinary missing header that
// has nothing to do with the target side.
//
// `cAbiName` / `cAbiCoordinate` (interfaceName / impl of `TargetSide::cAbi`,
// e.g. "musl" / "openkal-musl@0.3.5") name the library precisely when the
// caller has resolved a `BuildPlan` to read them from (the ordinary build
// path). Both empty is a degraded but still correct note — the fast
// re-ninja path (execute.cppm's `run_ninja_fast`) skips `prepare` entirely
// and has no `TargetSide` to read; the two conditions above still hold, so
// it still knows it IS this shape, only not the library's name.
std::string graph_c_library_isolation_advice(std::string_view output,
                                             std::string_view cAbiName = {},
                                             std::string_view cAbiCoordinate = {});

// #696: the note for a link over a graph-supplied C library that asked for a
// library the graph does not supply.
//
// Such a link carries an empty sysroot (`kGraphLinkSysrootDir`), so the host's
// library directories no longer answer a `-l`: a build that used to link
// because `/usr/lib` held a `libm.a` now fails with the linker's own
// `unable to find library -lm`, which read on its own names neither the graph
// nor the change. Two conditions, both read from `output`: the failing command
// carries the graph sysroot, and the linker reported an unanswered `-l`. For
// the names musl answers from libc itself, the note names the openkal-musl
// release that ships musl's empty archives for them.
std::string graph_link_library_advice(std::string_view output,
                                      std::string_view cAbiName = {},
                                      std::string_view cAbiCoordinate = {});

// #690 (design record F7): the note for a dependency that compiled only because
// its consumer's include directories used to reach it.
//
// The root's `[build] include_dirs` were broadcast to every unit in the graph
// until mcpp 2026.9.25.1; a dependency that included a header it never declared
// compiled as long as the consumer happened to provide one. That dependency now
// fails with an ordinary missing-header error, which on its own reads as a
// broken package. The note names the directory in which the header does exist
// and the rule that changed.
//
// Same shape as the advice above: text-matched against RAW ninja output and
// appended, never rewriting what the compiler said. It fires only when both
// hold: the compiler reported a missing header (gcc `fatal error: X: No such
// file or directory`, clang `fatal error: 'X' file not found`, cl.exe `C1083:
// Cannot open include file: 'X'`), and a regular file named X exists under one
// of `rootIncludeDirs` (absolute paths: the root's `include_dirs` and
// `include_dirs_after`; `private_include_dirs` is a subset of the former).
std::string consumer_include_scope_advice(
    std::string_view output,
    const std::vector<std::filesystem::path>& rootIncludeDirs);

// The root's include directories as the advice above needs them: expanded and
// absolute. Written beside build.ninja so the fast path, which has no plan,
// gives the same note (see `write_c_abi_absent_sidecar` for why both channels
// must).
std::vector<std::filesystem::path> root_include_dirs_of(const BuildPlan& plan);
void write_consumer_include_sidecar(const std::filesystem::path& outputDir,
                                    const std::vector<std::filesystem::path>& dirs);
std::vector<std::filesystem::path>
read_consumer_include_sidecar(const std::filesystem::path& outputDir);

// The compiler cap of the generation a capped graph runs in, beside
// build.ninja and not in it (e2e 861): the fast path replays the graph
// without a plan and opens its generation with this cap. Removed when the
// graph runs no compiler through the capped executor; 0 when absent.
void write_compiler_cap_sidecar(const std::filesystem::path& outputDir, int cap);
int read_compiler_cap_sidecar(const std::filesystem::path& outputDir);
// The memory threshold the plan resolved (design 2026-11-20 §5.5), beside the
// cap: the fast path replays the graph without a plan and states it to the
// executors as the full path does.
void write_memory_threshold_sidecar(const std::filesystem::path& outputDir, std::uint64_t bytes);
std::uint64_t read_memory_threshold_sidecar(const std::filesystem::path& outputDir);
// The unit cache the plan states (design 2026-11-20 §5.3), as the variables the
// compiler executor reads: nothing when the build uses no global cache. Kept
// beside build.ninja for the fast path, which has no plan.
void write_unit_cache_sidecar(const std::filesystem::path& outputDir, const std::filesystem::path& cacheDir,
                              const std::vector<std::filesystem::path>& roots);
std::vector<std::pair<std::string, std::string>> read_unit_cache_sidecar(const std::filesystem::path& outputDir);

// SPEC-019 §9: what the entries of the register acted on, beside build.ninja
// (`buildopt-applied.tsv`), for the tip a failure gives. The plan writes it;
// the fast path, which has no plan, reads it as well.
void write_buildopt_sidecar(const BuildPlan& plan);
// After a failed run, in either path: says, as a tip of the failed run, how to
// check whether an entry is the cause, when an entry acted on the step that
// failed. `ninjaOutput` is the run's raw output.
// `stateDir` is the plan's directory (the output directory when the plan has
// none of its own), where the statement and the step record are.
void report_buildopt_failure(const std::filesystem::path& outputDir, const std::filesystem::path& stateDir,
                             std::string_view ninjaOutput);

// #693 (M4): whether a Ninja reads build.ninja in the encoding mcpp writes it.
//
// mcpp writes the file in UTF-8: every path in it has a UTF-8 spelling
// (`try_narrow`), and every other string is UTF-8 by construction. Ninja 1.11
// and later read it in their process code page and report which with
// `-t wincodepage` (`Build file encoding: UTF-8` or `ANSI`). `reported` is that
// output; `processCodePage` is mcpp's own (65001 for UTF-8), which decides the
// advice. Empty when Ninja reads UTF-8 or when `reported` names no encoding;
// otherwise the refusal, naming the Ninja.
std::optional<std::string> ninja_encoding_mismatch(std::string_view reported,
                                                   unsigned processCodePage,
                                                   std::string_view ninjaProgram);

// Where this engine is: the absolute path the emitter writes into build.ninja
// for the `$mcpp` rules and the `__action` wrapper. It is exported so that the
// record of a build (`.build_cache`) states the engine by the same function the
// graph does; two spellings of "where am I" would be one decision derived twice.
std::filesystem::path mcpp_exe_path();

} // namespace mcpp::build

module :private;

import mcpp.freestanding.linkline;
import mcpp.source_kind;
import mcpp.build.distribution;
import mcpp.build.graph_shape;
import mcpp.build.link_line;
import mcpp.build.loader_contract;
import mcpp.build.flags;
import mcpp.build.hermetic;
import mcpp.build.runtime_validation;
import mcpp.runtime.elf;
import mcpp.build.compile_commands;
import mcpp.build.cmdlimits;
import mcpp.build.advice;
import mcpp.dyndep;
import mcpp.pm.compat.registry;
import mcpp.modgraph.p1689;
import mcpp.modgraph.glob;
import mcpp.toolchain.dialect;
import mcpp.build.depfile;          // the prefix of the lines cl.exe's record is given in
import mcpp.toolchain.provider;
import mcpp.toolchain.registry;
import mcpp.toolchain.triple;   // shared_soname_flag decides by TARGET, not host
import mcpp.toolchain.target_rows;   // the row's companions (N33)
import mcpp.toolchain.fingerprint;   // hash_string: a platform seal's digest
import mcpp.toolchain.msvc_coroutines;
import mcpp.provider;
import mcpp.provider.select;
import mcpp.provider.roots;
import mcpp.buildopt.keep;
import mcpp.buildopt.advice;
import mcpp.buildopt.registry;
import mcpp.home.files;          // plan-locks: whether another plan holds its lock
import mcpp.modgraph.graph;
import mcpplibs.os.windows;
import mcpp.invocation;
import mcpp.effects;
import mcpp.build.unit_cache; // the variables of the unit cache (design 2026-11-20 §5.3)
import mcpp.runtime.launch_env;
import mcpp.build.command_line;
import mcpp.run;
import mcpp.build.action_progress;
import mcpp.build.schedule.detach_codegen;

namespace mcpp::build {

std::filesystem::path mcpp_exe_path() {
    return mcpp::invocation::self_exe_path();
}

namespace {

// The engine a step of `plan`'s graph starts: the build directory's link
// (mcpp.build.graph_engine), which is a program in both of mcpp's forms; this
// engine's own path where the planner named none.
std::filesystem::path graph_engine_of(const BuildPlan& plan) {
    return plan.engine.empty() ? mcpp_exe_path() : plan.engine;
}


// U+FEFF in UTF-8. The response files of the MSVC tools begin with it (#693).
constexpr std::string_view kUtf8ByteOrderMark = "\xEF\xBB\xBF";

// Whether the plan's compiler names an imported module's BMI as MSVC does
// (`/reference <name>=<path>`), and so reads an argument file by MSVC's rules.
bool msvc_module_spelling(const BuildPlan& plan) {
    const auto prefix = mcpp::toolchain::bmi_traits(plan.toolchain).moduleFileUsePrefix;
    return !prefix.empty() && prefix.back() == ' ';
}

// The text of a module map's argument file (B1). clang reads it by GNU rules on
// every host (#247), one argument per line, where a word holding a space or a
// quote is written in double quotes with `\` and `"` escaped; the paths are
// written with forward slashes, so a backslash does not occur. MSVC reads it
// by its own rules (`shell_quote_arg` on a Windows host) and needs the byte
// order mark to read a path that is not ASCII (#693). Its arguments come in
// pairs, `/reference` and `<name>=<path>`, and each pair is one line: cl.exe
// does not take an option's value from the next line of a command file
// (`D8004: '/reference' requires an argument`, measured on windows-2025).
std::string module_map_arguments(const std::vector<std::string>& arguments, bool msvc) {
    std::string out = msvc ? std::string(kUtf8ByteOrderMark) : std::string{};
    if (msvc) {
        for (std::size_t i = 0; i + 1 < arguments.size(); i += 2)
            out += arguments[i] + " " + mcpp::build::shell_quote_arg(arguments[i + 1]) + "\n";
        return out;
    }
    for (auto const& a : arguments) {
        if (a.find_first_of(" \t\"'\\") == std::string::npos) {
            out += a;
        } else {
            out += '"';
            for (char c : a) {
                if (c == '"' || c == '\\') out += '\\';
                out += c;
            }
            out += '"';
        }
        out += '\n';
    }
    return out;
}

std::string escape_ninja_path(const std::filesystem::path& p) {
    // Ninja escapes: $ → $$, : → $:, space → $ (with leading space).
    // For simplicity we wrap in case-by-case.
    //
    // generic_string(): ninja node names must be forward-slash even on
    // Windows (#247). rspfile_content = $in copies node names verbatim into
    // a response file that gcc/clang/GNU ar tokenize GNU-style, where
    // backslash is an ESCAPE character — `obj\cli.o` would arrive as
    // `objcli.o`. Every Windows consumer of these strings (CreateProcess
    // path resolution, cl.exe/link.exe, `mcpp stage`, ninja itself)
    // accepts forward slashes; POSIX output is byte-identical.
    std::string s = p.generic_string();
    std::string out;
    for (char c : s) {
        if (c == '$')
            out += "$$";
        else if (c == ':')
            out += "$:";
        else if (c == ' ')
            out += "$ ";
        else
            out.push_back(c);
    }
    return out;
}

// A program as the first word of a `command = ` line, bound to a variable
// (`cxx = …`). The value is not a node name: ninja hands it to the shell (or to
// CreateProcess) as text, so it is quoted for the host and only `$` is escaped
// for ninja. `escape_ninja_path` here turned a space into a literal space, and
// a home at `/tmp/mc probe/home` ran `/tmp/mc` (#832).
std::string ninja_tool_word(const std::filesystem::path& p) {
    return ninja_command_word(p.generic_string());
}

std::string escape_flag_path(const std::filesystem::path& p) {
    // generic_string() for the same reason node names use it (#247): on
    // Windows these -I/-idirafter paths are copied verbatim into a response
    // file (#261), which the drivers tokenize GNU-style, where backslash is
    // an ESCAPE character — a path like C:\src\inc would lose its separators.
    // Every Windows consumer accepts forward slashes; POSIX is unchanged.
    auto s = p.generic_string();
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == ' ' || c == '$' || c == ':')
            out.push_back('$');
        out.push_back(c);
    }
    return out;
}

bool is_nasm_source(const CompileUnit& cu) {
    return cu.kind == mcpp::SourceKind::NasmAsm;
}

std::string local_include_flags(const CompileUnit& cu,
                                const mcpp::toolchain::CommandDialect& d) {
    const bool nasmUnit    = is_nasm_source(cu);
    const bool msvcDialect = d.includePrefix == std::string_view("/I");
    std::string flags;
    for (auto const& inc : cu.localIncludeDirs) {
        // #331: this used to hardcode `-I` and apply only ninja's `$`
        // escaping — no shell quoting — while the global channel in
        // flags.cppm quoted properly. Same manifest include_dirs, two
        // derivations, and a directory with a space in it split into
        // separate shell words on this path only. Both channels now go
        // through mcpp::build::include_token.
        //
        // Generic form is REQUIRED here and only here: on Windows ninja
        // copies $local_includes into a response file (#261), which the
        // drivers tokenize GNU-style — a backslash there is an escape
        // character, inside quotes as well, so `C:\src\inc` would lose its
        // separators and every dependency header would go missing.
        flags += ' ';
        flags += mcpp::build::include_token(d, inc, {},
                                            mcpp::build::PathForm::Generic);
    }
    // D17 (mcpp#1095): a dependency's and a layer's headers are system
    // headers, after every `-I` and in the order they were gathered (the
    // dependencies', then the layers'). cl.exe spells them `/external:I`
    // and silences them with `/external:W0`; NASM has no such attribute.
    if (!cu.localIncludeDirsSystem.empty() && msvcDialect && !nasmUnit) flags += " /external:W0";
    for (auto const& inc : cu.localIncludeDirsSystem) {
        std::string_view pfx = nasmUnit ? "-I" : (msvcDialect ? "/external:I" : "-isystem");
        flags += ' ';
        flags += mcpp::build::include_token(d, inc, pfx, mcpp::build::PathForm::Generic);
    }
    // #249: after-dirs are searched AFTER the toolchain's system dirs
    // (-idirafter, gcc+clang), so a dep source root that contains a file
    // named like a standard header (ffmpeg's VERSION vs libc++'s <version>
    // on case-insensitive macOS) can't shadow it, while its real headers
    // are still found. Appended after the -I entries — the flag's
    // semantics, not its position, carry the priority; the ordering is
    // just for readability. Two degradations, both safe because only the
    // C/C++ frontends have a system-header chain to protect:
    //   • cl.exe has no -idirafter → plain /I at the END of the list
    //     (clang targeting MSVC uses the gnu dialect and gets the real flag);
    //   • nasm_object edges share $local_includes but NASM would parse
    //     `-idirafter<p>` as its `-i` option with value `dirafter<p>` —
    //     a silently wrong search dir — so nasm units get plain -I.
    for (auto const& inc : cu.localIncludeDirsAfter) {
        std::string_view pfx =
            nasmUnit ? "-I" : (msvcDialect ? "/I" : "-idirafter");
        flags += ' ';
        flags += mcpp::build::include_token(d, inc, pfx,
                                            mcpp::build::PathForm::Generic);
    }
    return flags;
}

// A unit's compile-flag list on its edge. Each element is read into words and
// each word is quoted for the host (flags.cppm::ninja_flag_list), so what the
// compiler receives does not depend on whether ninja hands the line to `sh` or
// to CreateProcess, and the compile databases list the same words without
// re-reading any command line (#655). The two shapes that needed the verbatim
// paste below keep their meaning under the word reading: a packed element
// (compat.lua's `-include mcpp_lua_platform_config.h`) is two words, and a
// define with a space arrives as one quoted word from `flag_element`.
std::string join_compile_flags(const std::vector<std::string>& flags) {
    return ninja_flag_list(flags);
}

// A link unit's flag list. Its elements are rendered text, not manifest
// elements: the engine writes them already quoted and escaped for ninja and
// the host (`-Wl,-rpath,'$$ORIGIN'`), so they are pasted as they are. Reading
// them as words would quote the quotes and double the `$$` (measured on the
// first implementation: the edge carried `'-Wl,-rpath,$$$$ORIGIN'` and the
// closure check refused the program with `libwrap.so not found`).
std::string join_link_flags(const std::vector<std::string>& flags) {
    // mcpp#234: a manifest `defines = ["T=long long"]` arrives as the single
    // element `-DT=long long` (pushed whole by apply_glob_flags) — a space
    // that is genuinely PART of one argv token. Joining with a bare space let
    // the shell split it into two words (`-DT=long` + `long`) once ninja
    // handed the command line to the shell, so a define value with a space
    // must be shell-quoted.
    //
    // But quote ONLY that case. Every OTHER flag element is passed through
    // verbatim, because two other kinds of element legitimately contain a
    // space that MUST stay a token boundary, and quoting them breaks the build:
    //   • raw descriptor flags pack multiple argv tokens into one string
    //     (compat.lua's `-include mcpp_lua_platform_config.h` — the space
    //     separates `-include` from its argument; quoting made gcc see one
    //     malformed arg → "No such file"; broke aarch64/macos/windows builds);
    //   • mcpp-generated link flags are already shell-quoted + ninja-escaped
    //     (`-Wl,-rpath,'$$ORIGIN'` — single quotes stop shell $-expansion,
    //     `$$` is ninja's literal `$`); re-quoting baked a literal `'$ORIGIN'`
    //     into RUNPATH so dependency .so's next to the exe couldn't resolve.
    // The `defines` channel is the ONLY producer of a `-D`/`/D`-prefixed token
    // whose space is intra-value, so gate the quoting on exactly that shape.
    std::string out;
    for (auto const& flag : flags) {
        out += ' ';
        const bool defineWithSpace =
            (flag.starts_with("-D") || flag.starts_with("/D"))
            && flag.find(' ') != std::string::npos;
        out += defineWithSpace ? shell_quote_arg(flag) : flag;
    }
    return out;
}

// The name a shared library RECORDS about itself, which is not the same thing as
// the file it is written to.
//
// Two corrections here, and each was load-bearing:
//
//  * It is decided by the TARGET, not by `#if defined(__APPLE__)` on the host.
//    A Linux host cross-linking a PE shared library was emitting
//    `-Wl,-soname,` — accepted by mingw's ld and meaningless in a PE, which is
//    the quiet kind of wrong. Same class of defect as `target_output` had.
//  * On Mach-O the flag is emitted even with no `soname` declared. A dylib's
//    default install name is the path it was LINKED at, so a package built in
//    /tmp/build-xyz records /tmp/build-xyz and cannot be relocated — which is
//    every distributed dylib. `@rpath/<file>` is the only default that travels.
//  * On ELF likewise (#634 A4): a library linked without `-soname` carries no
//    DT_SONAME, and bionic enforces one from API level 23 ("Missing SONAME").
//    The default is the output file name, which is the name every consumer
//    already records in DT_NEEDED because it links with `-l<name>`. It is a
//    DEFAULT and not a declaration, so it is `shared_soname_default` below and
//    reaches the link BEFORE `$ldflags`: the linker takes the last `-soname`,
//    and a name a project passes through `[build] ldflags` or
//    `mcpp::link_flag` has to keep winning, as it did when there was no
//    default (e2e 220 names its library that way). A declared `soname` keeps
//    its value, its position and its alias.
// Whether a PE link speaks the MSVC ABI. Asked of the target triple, and of the
// compiler's own answer only when there is no triple; `pe_link_flag` below says
// why the compiler binary is the wrong question. One definition, so the import
// library and the subsystem cannot address two different linkers.
bool pe_msvc_abi(const BuildPlan& plan) {
    const auto t = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple);
    return t ? t->is_msvc_env() : mcpp::toolchain::is_msvc_target(plan.toolchain);
}

// A PE link flag, spelled for the TARGET ABI and wrapped for the driver.
//
// NOT a dialect-table entry, and Windows CI is why. Clang targeting the MSVC
// ABI speaks the GNU DIALECT while driving lld-link, so a dialect-keyed spelling
// handed it `-Wl,--out-implib,` and lld-link answered `warning: ignoring unknown
// argument '--out-implib'` followed by `could not open '…lib': no such file`.
// Three flags in this PR made the same mistake — `-fPIC`, the import library,
// and `/DEF:` — and the mistake is always the same one: asking which COMPILER
// when the question is which TARGET.
//
// `sep` is `LinkStyle::SeparateLinker`, i.e. link.exe invoked directly, where
// the flag needs no `-Wl,` wrapper. Everything else goes through a compiler
// driver.
std::string pe_link_flag(const BuildPlan& plan, bool sep,
                         std::string_view msvcForm, std::string_view gnuForm,
                         std::string_view path)
{
    if (!pe_msvc_abi(plan)) return std::string(gnuForm) + std::string(path);
    auto flag = std::string(msvcForm) + std::string(path);
    return sep ? flag : "-Wl," + flag;
}

// The platform links with `ld.lld` itself (`[platform.link] driver = "lld"`):
// a flag is the linker's own spelling, not the driver's `-Wl,` form.
bool links_with_lld(const BuildPlan& plan) {
    return plan.platform.fields.link.driver.value == "lld";
}

std::string shared_soname_flag(const LinkUnit& lu, const BuildPlan& plan) {
    if (lu.kind != LinkUnit::SharedLibrary) return "";
    const auto t = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple);
    // WHICH FLAG SPELLING, ASKED OF THE OBJECT FORMAT DIRECTLY rather than of
    // an `os` string: the prior `os == "macos"` fell through to the ELF
    // branch (`-Wl,-soname`, a GNU ld/BFD flag ld64 does not accept) for
    // iOS, whose `os` is `ios`.
    const bool pe    = t ? t->is_pe()     : (mcpplibs::os::host() == mcpplibs::os::platform::windows);
    const bool macho = t ? t->is_mach_o() : (mcpplibs::os::host() == mcpplibs::os::platform::macos);
    // PE records no such name: a DLL is found by the filename in the importing
    // module's import table, and there is nothing to override.
    if (pe) return "";
    const std::string name = lu.soname.empty()
        ? lu.output.filename().string() : lu.soname;
    if (macho) return "-Wl,-install_name,@rpath/" + name;
    // A platform that links with `ld.lld` itself takes the bare flag.
    if (links_with_lld(plan)) return lu.soname.empty() ? "" : "-soname " + lu.soname;
    return lu.soname.empty() ? "" : "-Wl,-soname," + lu.soname;
}

// The ELF default SONAME, for a shared library that declares none: its output
// file name. See the comment above `shared_soname_flag` for why it is a
// separate variable placed before `$ldflags`. A wasm row refuses a shared
// target before a link is planned, so a non-PE, non-Mach-O triple here is ELF.
std::string shared_soname_default(const LinkUnit& lu, const BuildPlan& plan) {
    if (lu.kind != LinkUnit::SharedLibrary || !lu.soname.empty()) return "";
    const auto t = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple);
    const bool pe    = t ? t->is_pe()     : (mcpplibs::os::host() == mcpplibs::os::platform::windows);
    const bool macho = t ? t->is_mach_o() : (mcpplibs::os::host() == mcpplibs::os::platform::macos);
    if (pe || macho) return "";
    if (links_with_lld(plan)) return "-soname " + lu.output.filename().string();
    return "-Wl,-soname," + lu.output.filename().string();
}

// WHICH SYMBOLS A SHARED LIBRARY PUBLISHES, rendered per platform from one
// neutral list.
//
// The default on both platforms is "everything": ELF gives symbols default
// visibility, and PE gets an auto-generated .def listing every symbol
// (mcpp.build.coff_exports, CMake's WINDOWS_EXPORT_ALL_SYMBOLS semantics).
// Declaring `exports` narrows that, which is what a runtime with a stable ABI
// and a plugin loaded beside its rivals both need -- an ICD that exports its
// internals collides with the loader and with the other ICDs in the process.
//
// THREE RENDERINGS OF ONE STATEMENT, and that is the reason this is a manifest
// key rather than three flag lists in three `[target.<os>]` blocks. It is the
// same shape `[runtime]` already established for link intent.
//
// The file is written into the build directory rather than read from the
// package, because the inline form has no file to read and because a version
// script's syntax is not what the author wrote.
std::string exports_file_contents(const LinkUnit& lu, std::string_view os) {
    std::string out;
    // Which SYMBOL-TABLE SYNTAX, which is a property of the object format:
    // iOS links with the same ld64 and the same leading-underscore Mach-O
    // symbol table as macOS, so it takes this branch too rather than the
    // GNU version-script one below, which ld64 does not parse.
    if (os == "macos" || os == "ios") {
        // One symbol per line. Mach-O symbols carry a leading underscore that
        // the C++ source never writes, so it is added here -- the author names
        // the symbol, not the object format's spelling of it.
        for (auto const& p : lu.exportPatterns) out += "_" + p + "\n";
        return out;
    }
    // PE (MSVC ABI): the patterns themselves, one per line, read by the `.def`
    // edge (`mcpp coff-def --exports-file`), which narrows the discovered
    // symbols to them. The linker is given the resulting `.def`, not this file.
    if (os == "windows") {
        for (auto const& p : lu.exportPatterns) out += p + "\n";
        return out;
    }
    // ELF version script. One anonymous version node: naming versions is a
    // separate capability (symbol VERSIONING, `foo@@LIB_1.0`) that cannot be
    // stated neutrally, and a package needing it writes the map itself and
    // passes it with `[build] ldflags`.
    out = "{\n  global:\n";
    for (auto const& p : lu.exportPatterns) out += "    " + p + ";\n";
    out += "  local:\n    *;\n};\n";
    return out;
}

// The flag that names the file. PE is absent on purpose: there the export set
// is the `.def`, which lu.defFile already declares and the def-generating step
// writes from the discovered symbols narrowed to these patterns
// (`--exports-file`), rather than a second flag on the link line.
std::string exports_flag(const LinkUnit& lu, std::string_view os,
                         const std::filesystem::path& file) {
    if (lu.kind != LinkUnit::SharedLibrary || lu.exportPatterns.empty()) return "";
    if (os == "windows") return "";
    // iOS alongside macOS, matching `exports_file_contents`: same linker,
    // same flag. Leaving it out sent an iOS shared-library link a GNU
    // `--version-script` for a Mach-O symbol list, which ld64 rejects.
    if (os == "macos" || os == "ios")
        return "-Wl,-exported_symbols_list," + file.generic_string();
    return "-Wl,--version-script=" + file.generic_string();
}

// Write only when the bytes would actually change.
//
// One of these files is a BUILD INPUT: `obj/mcpp_ios_init.c`, the generated
// initializer-ordering TU (#336, macOS static libc++ only). It was rewritten on
// every drive, so its mtime moved on every drive, so ninja recompiled it on
// every build — including no-op ones. That is one object, but `mcpp test`
// drives the backend once per test, and the symptom read as "the split module
// schedule is not incremental" on macOS while being invisible on Linux, where
// the shim does not exist.
void write_file(const std::filesystem::path& p, std::string_view content) {
    std::error_code ec;
    if (std::filesystem::file_size(p, ec) == content.size() && !ec) {
        std::ifstream is(p, std::ios::binary);
        std::string prev((std::istreambuf_iterator<char>(is)), {});
        if (prev == content) return;
    }
    std::filesystem::create_directories(p.parent_path());
    std::ofstream os(p);
    os << content;
}

bool dyndep_mode_enabled() {
    // M4 #7: dyndep is now the default. Set MCPP_NINJA_DYNDEP=0 to opt
    // OUT and fall back to the static-deps emission path.
    const auto v = mcpp::invocation::get("MCPP_NINJA_DYNDEP");
    if (!v)
        return true;
    std::string_view sv(*v);
    return !(sv == "0" || sv == "off" || sv == "false");
}

bool is_c_source(const mcpp::build::CompileUnit& cu) {
    return cu.kind == mcpp::SourceKind::C;
}

bool is_gas_source(const mcpp::build::CompileUnit& cu) {
    return cu.kind == mcpp::SourceKind::GasAsm;
}

// TUs the P1689 module scan must skip: C-family and assembly units cannot
// contain `import`/`module` declarations, and feeding them to the scanner
// would route them through the C++ frontend.
bool is_scan_exempt(const mcpp::build::CompileUnit& cu) {
    return mcpp::is_scan_exempt(cu.kind);
}

std::string ltrim_copy(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
        s.remove_prefix(1);
    return std::string(s);
}

bool is_ninja_progress_line(std::string_view line) {
    if (line.size() < 5 || line.front() != '[') return false;
    std::size_t i = 1;
    if (i >= line.size() || !std::isdigit(static_cast<unsigned char>(line[i])))
        return false;
    while (i < line.size() && std::isdigit(static_cast<unsigned char>(line[i]))) ++i;
    if (i >= line.size() || line[i] != '/') return false;
    ++i;
    if (i >= line.size() || !std::isdigit(static_cast<unsigned char>(line[i])))
        return false;
    while (i < line.size() && std::isdigit(static_cast<unsigned char>(line[i]))) ++i;
    return i < line.size() && line[i] == ']';
}

bool starts_with_any(std::string_view line,
                     std::span<const std::string> prefixes) {
    for (auto& prefix : prefixes) {
        if (!prefix.empty() && line.starts_with(prefix))
            return true;
    }
    return false;
}

bool contains_any(std::string_view line,
                  std::span<const std::string> needles) {
    for (auto& needle : needles) {
        if (!needle.empty() && line.find(needle) != std::string_view::npos)
            return true;
    }
    return false;
}

std::vector<std::string> command_prefixes(const CompileFlags& flags,
                                          const BuildPlan& plan) {
    std::vector<std::string> prefixes;
    auto add = [&](const std::filesystem::path& p) {
        if (p.empty()) return;
        // The echoed command line spells the program as the graph does,
        // quoted when the path needs it (`ninja_tool_word`).
        for (auto s : {p.string(), shell_quote_arg(p.generic_string())})
            if (std::find(prefixes.begin(), prefixes.end(), s) == prefixes.end())
                prefixes.push_back(std::move(s));
    };
    add(flags.cxxBinary);
    add(flags.ccBinary);
    add(flags.arBinary);
    add(plan.scanDepsPath);
    // mcpp itself drives the dyndep and stage_file rules; its echoed command
    // line is noise, while the message it prints on failure is the diagnostic
    // we want to keep.
    add(mcpp_exe_path());
    add(graph_engine_of(plan));
    return prefixes;
}

bool is_command_line(std::string_view trimmed,
                     std::span<const std::string> commandPrefixes) {
    if (starts_with_any(trimmed, commandPrefixes)) return true;

    if (trimmed.starts_with("env ")
        && (trimmed.find("LD_LIBRARY_PATH=") != std::string_view::npos
            || trimmed.find("DYLD_LIBRARY_PATH=") != std::string_view::npos
            || contains_any(trimmed, commandPrefixes))) {
        return true;
    }

    if ((trimmed.starts_with("cmd /c ") || trimmed.starts_with("if [ "))
        && contains_any(trimmed, commandPrefixes)) {
        return true;
    }

    return false;
}

std::optional<std::pair<std::string, std::string>>
runtime_env_for_dirs(const std::vector<std::filesystem::path>& dirs) {
    auto key = mcpp::runtime::launch_env::runtime_library_path_key();
    auto value = mcpp::runtime::launch_env::prepend_path_list(key, dirs);
    if (key.empty() || value.empty()) return std::nullopt;
    return std::pair{std::move(key), std::move(value)};
}

// ── mcpp#534: which actions gate compilation, and what the gate is called ──
//
// Both the emitter and the post-emit self-check need these, and they are the
// same question asked twice — so they are functions, not two lambdas that
// happen to agree today. The whole defect being fixed here was a second
// derivation of an ordering decision drifting away from the first.

// `Object` outputs are link inputs and `Artifact` inputs are link outputs, so
// ninja's file dependencies already order both. `Source` may produce a header,
// which is never an edge input, a `Check` gates compilation exactly when it
// says it does — the `blocking` flag, which nothing read before mcpp#534 — and
// a `Prepare` (mcpp#702) gates it UNCONDITIONALLY: the build reads its
// declared directory by directory (`include_dir`, `link_search`,
// `runtime_search_dir`), which a compile edge cannot express as a file
// dependency any more than a `Source` header can, so it needs the same
// order-only edge every time, with no opt-in flag of its own.
bool action_precedes_compilation(const mcpp::manifest::BuildAction& a) {
    return a.role == mcpp::manifest::BuildAction::Role::Source
        || (a.role == mcpp::manifest::BuildAction::Role::Check && a.blocking)
        || a.role == mcpp::manifest::BuildAction::Role::Prepare;
}

// The objects and BMIs the build fills the global cache with, by one name an
// explicit goal set includes (`append_goal_phony`). Not a path, the same
// contract as `kGoalPhony`.
constexpr std::string_view kFillsPhony = "mcpp-cache-fills";

// A phony per package. Not a path — ninja resolves it in the build dir, and no
// rule produces a file by this name (same contract as `kGoalPhony`).
std::string action_phony_name(std::string_view pkg) {
    std::string s = "mcpp-actions-";
    for (char c : pkg)
        s += (std::isalnum(static_cast<unsigned char>(c)) || c == '.'
              || c == '_' || c == '-') ? c : '_';
    return s;
}

// Packages whose `prepare` action gates every LINK edge in the plan, not only
// their own compile edges (mcpp#702, design §5.4 P). `plan.linkIntent` — and
// therefore the `$ldflags` every link rule interpolates, `runtime_search_dir`
// included — is ONE value merged from every package's LinkGlobal directives
// (`resolve_runtime_contract`, plan.cppm), read by every link unit in this
// plan alike: the declaring package's own link, and the link of every package
// that depends on it, which in mcpp's flat per-plan merge is indistinguishable
// from "every link unit this plan emits". A directory a `prepare` action
// populates therefore has to exist before ANY such link runs, not only the
// declaring package's. File-scope for the same reason
// `action_precedes_compilation`/`action_phony_name` are: the emitter and
// `check_action_ordering` ask the identical question.
// What a unit's LINK edge writes. Under a platform with seal steps (SPEC-013
// §4.6) the link writes beneath `obj/platform/` and a `platform_seal` edge
// publishes the artifact's own name; that edge reads no `$ldflags` and is not a
// link. File-scope because the emitter and `check_action_ordering` must name the
// same edge: the guard once took the seal edge for the link and refused every ok
// image whose graph declares a `prepare` action.
std::filesystem::path link_edge_output(const BuildPlan& plan, const LinkUnit& lu) {
    if (plan.platform.fields.link.seal.empty() || lu.kind == LinkUnit::StaticLibrary)
        return lu.output;
    auto unsealed = std::filesystem::path("obj/platform") / lu.output.relative_path();
    unsealed += ".unsealed";
    return unsealed;
}

std::set<std::string> packages_with_prepare_actions(const BuildPlan& plan) {
    std::set<std::string> pkgs;
    for (auto const& a : plan.actions)
        if (a.role == mcpp::manifest::BuildAction::Role::Prepare
            && !a.packageName.empty() && !a.outputs.empty())
            pkgs.insert(a.packageName);
    return pkgs;
}

}  // namespace

// WHAT `windows_subsystem` AND `windows_entry` RENDER TO (#618).
//
// On the MSVC ABI both flags are written whenever either key differs from its
// default. link.exe and lld-link infer each from the other when one is absent:
// with no `/SUBSYSTEM:` the subsystem follows the entry function the objects
// define (WinMain selects WINDOWS), and with no `/ENTRY:` the CRT startup
// follows the subsystem (WINDOWS selects WinMainCRTStartup, which a portable
// `int main()` does not satisfy). Stating both removes both inferences. The
// entry is the CRT startup symbol and never the program's function, because
// `/ENTRY:main` links and skips CRT initialisation, static constructors
// included.
//
// On the GNU ABI the driver owns both decisions: `-mwindows` selects the GUI
// subsystem, and `-municode` selects mingw-w64's wide startup, which calls
// `wmain`, or `wWinMain` through the runtime library. A narrow `WinMain` needs
// neither, because the runtime library supplies a `main` that calls it.
std::vector<std::string> windows_executable_link_flags(const BuildPlan& plan, bool sep,
                                                       std::string_view subsystem,
                                                       std::string_view entry) {
    const auto t = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple);
    const bool pe = t ? t->is_pe() : (mcpplibs::os::host() == mcpplibs::os::platform::windows);
    if (!pe) return {};
    const bool gui = subsystem == "windows";
    const std::string_view fn = entry.empty() ? std::string_view("main") : entry;
    if (!gui && fn == "main") return {};
    std::vector<std::string> out;
    if (pe_msvc_abi(plan)) {
        auto spell = [sep](std::string flag) { return sep ? flag : "-Wl," + flag; };
        out.push_back(spell(gui ? "/SUBSYSTEM:WINDOWS" : "/SUBSYSTEM:CONSOLE"));
        out.push_back(spell(std::format("/ENTRY:{}CRTStartup", fn)));
        return out;
    }
    if (gui) out.push_back("-mwindows");
    if (fn == "wmain" || fn == "wWinMain") out.push_back("-municode");
    return out;
}

// THE NAMES A HOST ENTERS AN IMAGE BY (mcpp#982). An `exports` entry without a
// wildcard is an exact name: the host (a Java process, a loader asking for
// `PyInit_x`, a plugin host) looks it up by that name, and an image that does
// not define it fails when it is looked up, after the build. A pattern narrows
// what is published and may match nothing; an exact name that matches nothing
// is a missing definition.
//
// Read from the image's dynamic symbol table after the link, on the object
// format whose linker takes a version script without asking whether its
// names exist (ELF; ld64 refuses an exported name nothing defines, and the PE
// `.def` is written from the symbols the objects define).
//
// COMPAT(unmatched-exact-export): such a name was dropped without a word
// before 2026.11.27.1. Until the row's floor it is reported, and from the floor
// it fails the build.
// WHAT EACH LINK READ (SPEC-004 §8.1), as ninja keeps it: the link's dependency
// file is read into `.ninja_deps` and removed, so it is asked of ninja, once,
// for the artifacts a build is about to validate. An artifact whose link
// reports nothing is absent.
mcpp::build::runtime_validation::LinkInputs
link_inputs(const BuildPlan& plan, const std::string& ninjaProgram,
            const mcpp::build::runtime_validation::ArtifactSnapshot& artifacts) {
    mcpp::build::runtime_validation::LinkInputs out;
    if (artifacts.empty() || ninjaProgram.empty()) return out;
    std::vector<std::string> argv{ninjaProgram, "-C", plan.outputDir.string(), "-f", plan.graphFile, "-t", "deps"};
    for (auto const& [artifact, _] : artifacts) {
        std::error_code ec;
        auto rel = std::filesystem::relative(artifact, plan.outputDir, ec);
        if (!ec && !rel.empty()) argv.push_back(rel.generic_string());
    }
    if (argv.size() == 7) return out;
    auto r = mcpp::run::capture_stdout(argv);
    if (r.exit_code != 0) return out;
    // `<target>: #deps N, deps mtime T (VALID)` and then the inputs, indented.
    std::vector<std::filesystem::path>* at = nullptr;
    for (auto const lineRange : std::views::split(std::string_view(r.output), '\n')) {
        std::string_view line(lineRange);
        if (line.empty()) { at = nullptr; continue; }
        if (line.front() != ' ') {
            const auto colon = line.find(": #deps");
            at = colon == std::string_view::npos ? nullptr
               : &out[(plan.outputDir / std::string(line.substr(0, colon))).lexically_normal()];
            continue;
        }
        if (!at) continue;
        while (!line.empty() && line.front() == ' ') line.remove_prefix(1);
        std::filesystem::path p{std::string(line)};
        at->push_back(p.is_absolute() ? p : plan.outputDir / p);
    }
    return out;
}

// A SHARED IMAGE THAT ASKS FOR THE STATIC TLS BLOCK (mcpp#907). An object
// compiled for the initial-exec TLS model marks the library `DF_STATIC_TLS`.
// Loaded with the program at start-up it works; loaded by `dlopen` later, the
// loader serves its thread-local storage from what is left of the static
// block, and a library larger than that is refused at that moment ("cannot
// allocate memory in static TLS block"). How much is left is the row's loader's
// fact (`dlopen-static-tls`); a row that states none is not checked. Which way
// the image will be loaded is not known at the link, so it is reported; an
// image whose exact `exports` say a host enters it by name (a plugin, a Python
// extension, a JNI library) is one that `dlopen` loads, and is refused
// (`static-tls-image`).
std::optional<std::string> refuse_static_tls_image(const BuildPlan& plan) {
    std::uint64_t surplus = 0;
    if (auto t = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple))
        if (auto const* row = mcpp::toolchain::target::find_row(t->str()); row && row->dlopenStaticTls > 0)
            surplus = static_cast<std::uint64_t>(row->dlopenStaticTls);
    if (surplus == 0) return std::nullopt;
    for (auto const& lu : plan.linkUnits) {
        if (lu.kind != LinkUnit::SharedLibrary) continue;
        auto facts = mcpp::runtime::elf::inspect_elf_runtime(plan.outputDir / lu.output);
        if (!facts || !facts->staticTls || facts->tlsSize <= surplus) continue;
        const bool entered = std::ranges::any_of(lu.exportPatterns, [](auto const& p) {
            return p.find_first_of("*?[") == std::string::npos;
        });
        const auto what = std::format(
            "{} uses the initial-exec TLS model for {} bytes of thread-local storage (DF_STATIC_TLS), and "
            "the loader of {} serves an image loaded by dlopen {} bytes of it",
            lu.output.filename().string(), facts->tlsSize, plan.toolchain.targetTriple, surplus);
        const auto help = std::string(
            "compile its objects with -ftls-model=global-dynamic (the model for code of a shared "
            "library), or keep less in `thread_local`");
        if (entered) {
            mcpp::build::refusal::record(mcpp::build::refusal::Code::StaticTlsImage);
            return std::format("{}; its `exports` name the symbols a host loads it to call.\n"
                               "       help: {}", what, help);
        }
        mcpp::diag::degraded("build/static-tls", what,
                             "a program that loads it at start-up runs; dlopen refuses it", help);
    }
    return std::nullopt;
}

// An exact `exports` name the image does not define (mcpp#982), read from the
// image's dynamic symbol table. The reader reads ELF; another container gives
// no table, and nothing is claimed about it (ld64 refuses such a name itself).
void report_unmatched_exact_exports(const BuildPlan& plan) {
    auto const* d = mcpp::pm::compat::find_deprecation("unmatched-exact-export");
    for (auto const& lu : plan.linkUnits) {
        if (lu.kind != LinkUnit::SharedLibrary) continue;
        std::vector<std::string> exact;
        for (auto const& p : lu.exportPatterns)
            if (p.find_first_of("*?[") == std::string::npos) exact.push_back(p);
        if (exact.empty()) continue;
        auto symbols = mcpp::runtime::elf::inspect_dynamic_symbols(plan.outputDir / lu.output);
        if (!symbols) continue;   // not an ELF image this reader reads: nothing is claimed
        for (auto const& name : exact) {
            if (std::ranges::any_of(symbols->defined, [&](auto const& s) { return s.name == name; })) continue;
            const auto detail = std::format("[targets.{}] exports \"{}\"", lu.targetName, name);
            mcpp::pm::compat::record_use("unmatched-exact-export", lu.targetName, detail, true);
            if (d)
                mcpp::diag::warning(d->domain, std::format(
                    "{}: {} names a symbol the image does not define, so a host that looks it up does not "
                    "find it. Dropping it without a word is {}. Write {} instead.",
                    lu.output.filename().string(), detail, mcpp::pm::compat::deprecation_clause(*d),
                    d->canonical));
        }
    }
}

std::vector<std::string> start_link_flags(std::string_view start, bool direct) {
    if (start.empty()) return {};
    if (direct)
        return { "-e", std::string(start), std::format("--defsym=__mcpp_start={}", start) };
    return { std::format("-Wl,-e,{}", start), std::format("-Wl,--defsym=__mcpp_start={}", start) };
}

std::string start_failure_advice(
    std::string_view output,
    const std::vector<std::pair<std::string, std::string>>& statements) {
    // lld: "--defsym:1: symbol not found: <sym>"; GNU ld: "--defsym:1:
    // undefined symbol `<sym>' referenced in expression".
    auto missing = [&](std::string_view symbol) {
        return output.find(std::format("symbol not found: {}", symbol)) != std::string_view::npos
            || output.find(std::format("undefined symbol `{}' referenced in expression", symbol))
                   != std::string_view::npos;
    };
    std::string out;
    std::set<std::string> said;
    for (auto const& [symbol, statement] : statements)
        if (missing(symbol) && said.insert(symbol).second)
            out += std::format(
                "\nnote: the image is entered at `{}`, which nothing this program links defines.\n"
                "      It was named by {}. Define it (the startup code that\n"
                "      receives control), or state the symbol the startup code defines.\n",
                symbol, statement);
    if (!out.empty() || !statements.empty()) return out;
    constexpr std::string_view kMarker = "symbol not found: ";
    if (auto at = output.find(kMarker); at != std::string_view::npos
        && output.find("--defsym") != std::string_view::npos) {
        auto symbol = output.substr(at + kMarker.size());
        symbol = symbol.substr(0, symbol.find_first_of("\r\n "));
        out += std::format(
            "\nnote: the image is entered at `{}`, which nothing this program links defines.\n"
            "      It is named by the program's `start`, the `start` of the entry it\n"
            "      begins with, or a package's `mcpp:link-start`.\n", symbol);
    }
    return out;
}

std::string link_failure_advice(std::string_view output) {
    // Both linkers, both spellings. lld says "undefined symbol: X"; GNU ld says
    // "undefined reference to `X'". Matched on the operator's own name rather
    // than on a mangled form, because the mangling differs by ABI and the
    // demangled text is what both emit.
    static constexpr std::string_view kNew[] = {
        "undefined symbol: operator new",
        "undefined reference to `operator new",
    };
    bool missingNew = false;
    for (auto n : kNew)
        if (output.find(n) != std::string_view::npos) { missingNew = true; break; }
    if (!missingNew) return {};

    // NOT a version literal. The advice names a package and a feature, and
    // the feature is what pulls the implementation — so this line stays correct
    // across every release of that package. The version-bearing advice in the
    // `import std` message needed an e2e to keep it honest (tests/e2e/135);
    // this one is built so that it cannot go stale in the same way.
    return
        "\n"
        "note: nothing in this build defines `operator new`.\n"
        "      A freestanding target has no compiled libc++, so the allocating\n"
        "      parts of the standard library (vector, string, map, and the\n"
        "      default coroutine frame) link only once the program supplies an\n"
        "      allocator. The non-allocating parts — array, span, optional,\n"
        "      atomic, string_view, ranges — need nothing.\n"
        "\n"
        "      Activate the subset's allocator feature, which brings an\n"
        "      implementation with it:\n"
        "\n"
        "          [dependencies]\n"
        "          std-freestanding = { version = \"…\", features = [\"alloc-kal\"] }\n"
        "\n"
        "      To supply an allocator instead, define the twelve `operator new`\n"
        "      and `operator delete` overloads — including the four taking\n"
        "      `std::align_val_t`, which are the ones most often forgotten.\n";
}

namespace {
constexpr std::string_view kCAbiAbsentSidecar = ".mcpp-c-abi-absent";
}

void write_c_abi_absent_sidecar(
    const std::filesystem::path& outputDir, std::string_view cAbiName,
    const std::vector<mcpp::targetside::CAbiAbsentEntry>& absent) {
    const auto path = outputDir / kCAbiAbsentSidecar;
    std::error_code ec;
    if (absent.empty()) { std::filesystem::remove(path, ec); return; }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return;
    f << cAbiName << '\n';
    for (auto const& e : absent)
        f << mcpp::targetside::c_abi_absent_form_name(e.form) << '\t'
          << e.name << '\t' << e.note << '\n';
}

std::pair<std::string, std::vector<mcpp::targetside::CAbiAbsentEntry>>
read_c_abi_absent_sidecar(const std::filesystem::path& outputDir) {
    std::pair<std::string, std::vector<mcpp::targetside::CAbiAbsentEntry>> out;
    std::ifstream f(outputDir / kCAbiAbsentSidecar, std::ios::binary);
    if (!f) return out;
    std::getline(f, out.first);
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty()) continue;
        const auto a = line.find('\t');
        if (a == std::string::npos) continue;
        const auto b = line.find('\t', a + 1);
        if (b == std::string::npos) continue;
        auto form = mcpp::targetside::parse_c_abi_absent_form(line.substr(0, a));
        if (!form) continue;
        mcpp::targetside::CAbiAbsentEntry e;
        e.form = *form;
        e.name = line.substr(a + 1, b - a - 1);
        e.note = line.substr(b + 1);
        out.second.push_back(std::move(e));
    }
    return out;
}

namespace {
constexpr std::string_view kGraphCLibrarySidecar = ".mcpp-graph-c-library";
}

void write_graph_c_library_sidecar(const std::filesystem::path& outputDir,
                                   const mcpp::targetside::Layer& cAbi) {
    const auto path = outputDir / kGraphCLibrarySidecar;
    std::error_code ec;
    if (!cAbi.fromGraph()) { std::filesystem::remove(path, ec); return; }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (f) f << cAbi.interfaceName << '\t' << cAbi.impl << '\n';
}

std::optional<std::pair<std::string, std::string>>
read_graph_c_library_sidecar(const std::filesystem::path& outputDir) {
    std::ifstream f(outputDir / kGraphCLibrarySidecar, std::ios::binary);
    if (!f) return std::nullopt;
    std::string line;
    std::getline(f, line);
    const auto tab = line.find('\t');
    if (tab == std::string::npos) return std::pair{line, std::string{}};
    return std::pair{line.substr(0, tab), line.substr(tab + 1)};
}

namespace {
constexpr std::string_view kConsumerIncludeSidecar = ".mcpp-consumer-include-dirs";

// One path as a response file states it for GNU (`ar`, `llvm-ar`, the
// drivers) and for `lib.exe`: plain when it holds no separator or quote,
// otherwise in double quotes with `"` and `\` escaped. The paths are generic
// (`/`), so a Windows path carries no backslash to be read two ways.
std::string response_file_word(std::string_view path) {
    if (path.find_first_of(" \t\"'\\") == std::string_view::npos) return std::string(path);
    std::string out = "\"";
    for (char c : path) {
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    out.push_back('"');
    return out;
}

// A file whose content the plan decides, written beside itself and renamed,
// and only when its bytes differ: a consumer that depends on it does not run
// again for an equal plan.
void write_text_if_changed(const std::filesystem::path& file, const std::string& text) {
    if (std::ifstream in(file, std::ios::binary); in) {
        const std::string was{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        if (was == text) return;
    }
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    auto tmp = file;
    tmp += std::format(".{:x}.tmp", std::random_device{}());
    { std::ofstream(tmp, std::ios::binary | std::ios::trunc) << text; }
    std::filesystem::rename(tmp, file, ec);
    if (ec) std::filesystem::remove(tmp, ec);
}

// The header named by one compiler diagnostic line, or empty. Three spellings,
// one per driver family; anything else is not a missing-header report.
std::string missing_header_in(std::string_view line) {
    if (auto at = line.find("' file not found");
        at != std::string_view::npos && at > 0) {
        auto open = line.rfind('\'', at - 1);
        if (open != std::string_view::npos && open < at)
            return std::string(line.substr(open + 1, at - open - 1));
        return {};
    }
    // cl.exe, in every language: `<file>(<line>): fatal error C1083: <words>
    // <open><name><close>:<reason>`. The words, the quote marks, the space
    // around the colon and the reason are the installed language's
    // (`file: 'x.h': No such`, `文件: “x.h”: No such`, `include : 'x.h' : No
    // such`, `。'x.h':No such`); the location, the code and the place of the
    // name are not (design 2026-11-19 §20 T4): it is the quoted name that ends
    // where the last colon begins the reason, which names no colon.
    constexpr std::string_view kC1083 = "): fatal error C1083: ";
    if (auto at = line.find(kC1083); at != std::string_view::npos) {
        auto quoted = line.substr(at + kC1083.size());
        const auto reason = quoted.rfind(':');
        if (reason == std::string_view::npos) return {};
        quoted = quoted.substr(0, reason);
        while (!quoted.empty() && quoted.back() == ' ') quoted.remove_suffix(1);
        // The closing mark and the opening one it pairs with, in UTF-8.
        constexpr std::array<std::pair<std::string_view, std::string_view>, 6> kMarks{{
            {"'", "'"}, {"\"", "\""}, {"\xE2\x80\x9D", "\xE2\x80\x9C"}, {"\xE2\x80\x99", "\xE2\x80\x98"},
            {"\xE3\x80\x8D", "\xE3\x80\x8C"}, {"\xC2\xBB", "\xC2\xAB"}}};
        for (auto const& [close, open] : kMarks) {
            if (!quoted.ends_with(close)) continue;
            const auto inner = quoted.substr(0, quoted.size() - close.size());
            const auto start = inner.rfind(open);
            if (start == std::string_view::npos || start + open.size() >= inner.size()) return {};
            return std::string(inner.substr(start + open.size()));
        }
        return {};
    }
    constexpr std::string_view kGcc = "fatal error: ";
    constexpr std::string_view kEnoent = ": No such file or directory";
    auto at = line.find(kGcc);
    auto end = line.rfind(kEnoent);
    if (at != std::string_view::npos && end != std::string_view::npos
        && end > at + kGcc.size())
        return std::string(line.substr(at + kGcc.size(),
                                       end - at - kGcc.size()));
    return {};
}
}  // namespace

std::string consumer_include_scope_advice(
    std::string_view output,
    const std::vector<std::filesystem::path>& rootIncludeDirs) {
    if (rootIncludeDirs.empty()) return {};
    std::vector<std::pair<std::string, std::filesystem::path>> found;
    std::size_t pos = 0;
    while (pos <= output.size()) {
        auto nl = output.find('\n', pos);
        auto line = output.substr(pos, nl == std::string_view::npos
                                            ? std::string_view::npos : nl - pos);
        pos = nl == std::string_view::npos ? output.size() + 1 : nl + 1;
        auto header = missing_header_in(line);
        if (header.empty()) continue;
        if (std::ranges::any_of(found, [&](auto const& f) { return f.first == header; }))
            continue;
        for (auto const& dir : rootIncludeDirs) {
            std::error_code ec;
            if (std::filesystem::is_regular_file(dir / header, ec)) {
                found.emplace_back(header, dir);
                break;
            }
        }
    }
    if (found.empty()) return {};
    std::string named;
    for (auto const& [header, dir] : found)
        named += std::format("\n        '{}' in {}", header, dir.string());
    return std::format(
        "\n"
        "note: a header reported missing above exists in this project's own "
        "include directories:{}\n"
        "      Since mcpp 2026.9.25.1 a consumer's include directories no longer "
        "reach the\n"
        "      units of its dependencies: a package's `include_dirs` are its own "
        "private build\n"
        "      requirement. The dependency has to reach the header itself, "
        "through its own\n"
        "      `[build] include_dirs` or through a dependency that provides "
        "it.\n",
        named);
}

std::vector<std::filesystem::path> root_include_dirs_of(const BuildPlan& plan) {
    std::vector<std::filesystem::path> dirs;
    auto add = [&](const std::vector<std::filesystem::path>& entries) {
        for (auto const& inc : entries)
            for (auto& d : expand_manifest_include_entry(plan.projectRoot, inc))
                dirs.push_back(std::move(d));
    };
    add(plan.manifest.buildConfig.includeDirs);
    add(plan.manifest.buildConfig.includeDirsAfter);
    return dirs;
}

void write_consumer_include_sidecar(const std::filesystem::path& outputDir,
                                    const std::vector<std::filesystem::path>& dirs) {
    const auto path = outputDir / kConsumerIncludeSidecar;
    std::error_code ec;
    if (dirs.empty()) { std::filesystem::remove(path, ec); return; }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return;
    for (auto const& d : dirs) f << d.string() << '\n';
}

constexpr std::string_view kCompilerCapSidecar = ".mcpp-compiler-cap";

void write_compiler_cap_sidecar(const std::filesystem::path& outputDir, int cap) {
    const auto path = outputDir / kCompilerCapSidecar;
    std::error_code ec;
    if (cap <= 0) { std::filesystem::remove(path, ec); return; }
    std::ofstream(path, std::ios::binary | std::ios::trunc) << cap << '\n';
}

int read_compiler_cap_sidecar(const std::filesystem::path& outputDir) {
    std::ifstream f(outputDir / kCompilerCapSidecar, std::ios::binary);
    int cap = 0;
    return f >> cap && cap > 0 ? cap : 0;
}

constexpr std::string_view kMemoryThresholdSidecar = ".mcpp-memory-threshold";

void write_memory_threshold_sidecar(const std::filesystem::path& outputDir, std::uint64_t bytes) {
    std::ofstream(outputDir / kMemoryThresholdSidecar, std::ios::binary | std::ios::trunc) << bytes << '\n';
}

std::uint64_t read_memory_threshold_sidecar(const std::filesystem::path& outputDir) {
    std::ifstream f(outputDir / kMemoryThresholdSidecar, std::ios::binary);
    std::uint64_t bytes = 0;
    return f >> bytes ? bytes : 0;
}

constexpr std::string_view kUnitCacheSidecar = ".mcpp-unit-cache";

void write_unit_cache_sidecar(const std::filesystem::path& outputDir, const std::filesystem::path& cacheDir,
                              const std::vector<std::filesystem::path>& roots) {
    std::string text;
    if (!cacheDir.empty()) {
        text = mcpplibs::os::fs::utf8(cacheDir) + "\n";
        for (const auto& r : roots) text += mcpplibs::os::fs::utf8(r) + "\n";
    }
    std::ofstream(outputDir / kUnitCacheSidecar, std::ios::binary | std::ios::trunc) << text;
}

void write_buildopt_sidecar(const BuildPlan& plan) {
    namespace advice = mcpp::buildopt::advice;
    advice::Applied applied;
    std::map<std::string, advice::Fragment> fragments;
    // As the step record spells a source: with forward slashes, whatever the host.
    const auto spelled = [](const std::filesystem::path& p) {
        auto s = mcpplibs::os::fs::utf8(p);
        std::ranges::replace(s, '\\', '/');
        return s;
    };
    for (auto const& cu : plan.compileUnits) {
        const auto source = spelled(cu.source);
        if (!cu.writtenAs.empty()) {
            auto& f = fragments[spelled(cu.writtenAs)];
            f.written = spelled(cu.writtenAs);
            f.units.push_back(source);
        }
        if (!cu.imports.empty() && !cu.servedFromCache) applied.importers.push_back({source, cu.imports});
    }
    for (auto& [written, f] : fragments) applied.fragments.push_back(std::move(f));
    if (const auto* entry = mcpp::buildopt::registry::find(mcpp::buildopt::registry::kPrivateFragment))
        applied.fragmentCheck = std::string(plan.toolchain.compiler == mcpp::toolchain::CompilerId::GCC
                                            && !entry->checkGcc.empty() ? entry->checkGcc : entry->check);
    applied.sharedPlan = !plan.stateDir.empty();
    advice::write_applied(plan.state_dir(), applied);
}

void report_buildopt_failure(const std::filesystem::path& outputDir, const std::filesystem::path& stateDir,
                             std::string_view ninjaOutput) {
    namespace advice = mcpp::buildopt::advice;
    if (mcpp::buildopt::registry::standard_only()) return;
    const auto applied = advice::read_applied(stateDir);
    const auto kept = mcpp::buildopt::keep::kept(outputDir);
    if (applied.fragments.empty() && kept.empty() && !applied.sharedPlan) return;
    advice::Failed failed;
    failed.linked = advice::linker_failed(ninjaOutput);
    // Another plan whose lock is held now was building beside this one.
    if (applied.sharedPlan) {
        std::error_code ec;
        for (auto const& e : std::filesystem::directory_iterator(outputDir / "plans", ec))
            if (e.path() != stateDir && e.is_directory(ec)
                && !mcpp::home::FileLock::try_acquire(e.path(), ".mcpp-plan.lock"))
                failed.concurrentPlans = true;
    }
    // The step that failed, by the source it reads (the step record).
    if (const auto record = mcpp::build::progress::read_record(stateDir)) {
        for (auto const& outputs : advice::failed_outputs(ninjaOutput)) {
            for (auto const& o : outputs) {
                const auto step = record->step.find(mcpp::build::progress::normalise(o));
                if (step == record->step.end()) continue;
                if (const auto source = record->sources.find(step->second); source != record->sources.end())
                    failed.sources.push_back(source->second);
                break;
            }
        }
    }
    for (auto const& tip : advice::suspects(applied, kept, failed)) mcpp::diag::on_failure(tip.domain, tip.text);
}

std::vector<std::pair<std::string, std::string>> read_unit_cache_sidecar(const std::filesystem::path& outputDir) {
    std::ifstream f(outputDir / kUnitCacheSidecar, std::ios::binary);
    std::string dir, roots;
    if (!std::getline(f, dir) || dir.empty()) return {};
    for (std::string line; std::getline(f, line);) roots += line + "\n";
    return {{std::string(mcpp::build::unit_cache::kDirEnv), dir},
            {std::string(mcpp::build::unit_cache::kRootsEnv), roots}};
}

std::vector<std::filesystem::path>
read_consumer_include_sidecar(const std::filesystem::path& outputDir) {
    std::vector<std::filesystem::path> dirs;
    std::ifstream f(outputDir / kConsumerIncludeSidecar, std::ios::binary);
    if (!f) return dirs;
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) dirs.emplace_back(line);
    }
    return dirs;
}

std::string c_abi_absent_facility_advice(
    std::string_view output, std::string_view cAbiName,
    const std::vector<mcpp::targetside::CAbiAbsentEntry>& absent) {
    if (absent.empty()) return {};

    std::string named;
    for (auto const& e : absent) {
        // Only the `link` shape can appear here at all: the other two reach a
        // program at run time by construction, so matching them against a
        // link diagnostic would report a coincidence of spelling.
        if (e.form != mcpp::targetside::CAbiAbsentForm::Link) continue;
        // THE NAME MUST END WHERE THE DIAGNOSTIC'S NAME ENDS. `undefined
        // symbol: open` is a prefix of `undefined symbol: opendir`, so a
        // plain substring search explains a link failure with a row that has
        // nothing to do with it — and an explanation that is confidently
        // wrong is worse than the linker's own message. lld ends the name at
        // the line; GNU ld closes it with a quote.
        const std::string gnu = std::format("undefined reference to `{}'", e.name);
        bool matched = output.find(gnu) != std::string_view::npos;
        if (!matched) {
            const std::string lld = std::format("undefined symbol: {}", e.name);
            for (std::size_t at = output.find(lld); at != std::string_view::npos;
                 at = output.find(lld, at + 1)) {
                const auto after = at + lld.size();
                if (after >= output.size() || output[after] == '\n'
                    || output[after] == '\r' || output[after] == ' ') {
                    matched = true;
                    break;
                }
            }
        }
        if (!matched) continue;
        named += std::format("\n        {:<20} {}", e.name,
                             e.note.empty() ? "declared absent" : e.note);
    }
    if (named.empty()) return {};

    // ONE SUBSTITUTION FOR THE WHOLE PARENTHETICAL, not an opening paren and
    // a name from two separate conditionals. Written that way, the closing
    // paren was simply absent and every reader saw `(musl declares that it
    // does not supply ...`. The unit tests asserted `find("musl")`, which is
    // true of both spellings; it took running a real link to see it.
    const std::string who =
        cAbiName.empty() ? std::string{} : std::format(" ({})", cAbiName);
    return std::format(
        "\n"
        "note: the C library in this graph{} declares that it does not "
        "supply the following, and the link has just asked for it:{}\n"
        "      An absence stated in the manifest is a property of the "
        "environment this program was built for, not a defect in the build. "
        "A program that needs one of these needs a different C environment "
        "for this target.\n",
        who, named);
}

std::string graph_c_library_isolation_advice(std::string_view output,
                                             std::string_view cAbiName,
                                             std::string_view cAbiCoordinate) {
    if (output.find("-nostdlibinc") == std::string_view::npos) return {};
    if (output.find("file not found") == std::string_view::npos) return {};

    std::string library = !cAbiName.empty()
        ? (!cAbiCoordinate.empty() ? std::format("{} ({})", cAbiName, cAbiCoordinate)
                                    : std::string(cAbiName))
        : std::string("this target's C library");
    std::string predicateAbi = cAbiName.empty() ? std::string("<c-abi>")
                                                : std::string(cAbiName);

    return std::format(
        "\n"
        "note: {} comes from the dependency graph, and the host's own C "
        "library\n"
        "      headers are not searched (docs/22 'Adaptation To The Resolved "
        "Target Side').\n"
        "      A package that needs the header above has to adapt, either:\n"
        "\n"
        "        (a) to this C library, in the package's own descriptor:\n"
        "                [target.'cfg(c-abi = \"{}\")'.build]\n"
        "        (b) by bringing the platform headers it needs into the "
        "dependency graph as\n"
        "            its OWN dependency, private to itself (docs/06 'A "
        "platform SDK\n"
        "            dependency stays private') — rather than relying on a "
        "header this\n"
        "            machine happens to have installed.\n",
        library, predicateAbi);
}

std::string graph_link_library_advice(std::string_view output,
                                      std::string_view cAbiName,
                                      std::string_view cAbiCoordinate) {
    if (output.find(kGraphLinkSysrootDir) == std::string_view::npos) return {};
    constexpr std::string_view kUnfound = "unable to find library -l";
    std::vector<std::string> names;
    for (std::size_t at = output.find(kUnfound); at != std::string_view::npos;
         at = output.find(kUnfound, at + kUnfound.size())) {
        auto begin = at + kUnfound.size();
        auto end = begin;
        while (end < output.size() && !std::isspace(static_cast<unsigned char>(output[end])))
            ++end;
        std::string name(output.substr(begin, end - begin));
        if (!name.empty() && std::ranges::find(names, name) == names.end())
            names.push_back(std::move(name));
    }
    if (names.empty()) return {};

    std::string library = !cAbiName.empty()
        ? (!cAbiCoordinate.empty() ? std::format("{} ({})", cAbiName, cAbiCoordinate)
                                    : std::string(cAbiName))
        : std::string("this target's C library");
    std::string listed;
    for (auto const& n : names) {
        if (!listed.empty()) listed += ", ";
        listed += "-l" + n;
    }
    // The names musl's own `make install` answers with empty archives, because
    // libc holds everything they would hold.
    static constexpr std::array<std::string_view, 8> kMuslSubsumed = {
        "m", "rt", "pthread", "crypt", "util", "xnet", "resolv", "dl"};
    const bool allMusl = std::ranges::all_of(names, [](const std::string& n) {
        return std::ranges::find(kMuslSubsumed, n) != kMuslSubsumed.end();
    });
    const bool muslOrUnknown = cAbiName.empty() || cAbiName == "musl";

    std::string out = std::format(
        "\n"
        "note: {} comes from the dependency graph, and this link searches none of "
        "the host's\n"
        "      library directories (mcpp#696). The graph supplies no library for: "
        "{}\n"
        "      A library a package links has to reach the link through the graph, "
        "as a dependency\n"
        "      of the package that names it.\n",
        library, listed);
    if (allMusl && muslOrUnknown)
        out += "      These are names musl answers from libc itself: openkal-musl "
               "0.19.2 and later ship\n"
               "      the empty archives musl installs for them, so a graph with an "
               "older openkal-musl\n"
               "      needs its pin moved (openkal-llvm-runtime 0.15.2 and later carry "
               "it).\n";
    return out;
}

std::string ninja_exit_note(int exitCode, std::string_view ninjaProgram) {
    if (exitCode == 0) return {};
    std::string how;
    const auto status = static_cast<unsigned>(exitCode);
    // The status says which by its value: a process ended by an exception
    // exits with an NTSTATUS (0xC0000000 and above), and one ended by a signal
    // is reported as 128 plus the signal, as a shell reports it (mcpp.run).
    if (status >= 0xC0000000u) {
        const char* name = status == 0xC0000005u ? "access violation"
                         : status == 0xC0000374u ? "heap corruption"
                         : status == 0xC0000409u ? "stack buffer overrun"
                         : status == 0xC00000FDu ? "stack overflow" : "an exception";
        how = std::format("ninja ended with status 0x{:08X} ({})", status, name);
    } else if (exitCode > 128 && exitCode <= 128 + 64) {
        const int sig = exitCode - 128;
        const char* name = sig == 11 ? "SIGSEGV" : sig == 6 ? "SIGABRT" : sig == 7 ? "SIGBUS"
                         : sig == 9 ? "SIGKILL" : sig == 15 ? "SIGTERM" : sig == 4 ? "SIGILL"
                         : sig == 8 ? "SIGFPE" : "";
        how = std::format("ninja was ended by signal {}{}", sig,
                          *name ? std::format(" ({})", name) : std::string{});
    } else {
        how = std::format("ninja exited with status {}", exitCode);
    }
    // A ninja that is not the pinned one lacks the correction of
    // ninja-build/ninja#2662, whose symptom is this failure (mcpp#945).
    const auto pin = std::format("/{}/", mcpp::provider::kNinjaVersion);
    if (!ninjaProgram.empty()
        && std::filesystem::path(ninjaProgram).generic_string().find(pin) == std::string::npos)
        how += std::format("; it is `{}`, not the ninja mcpp pins ({}), which carries the "
                           "correction of ninja-build/ninja#2662",
                           ninjaProgram, mcpp::provider::kNinjaVersion);
    return how + "\n";
}

std::string failure_diagnostics(std::string_view output,
                                std::span<const std::string> commandPrefixes,
                                int exitCode, std::string_view ninjaProgram) {
    auto filtered = filter_ninja_output(output, commandPrefixes);
    if (filtered.find_first_not_of(" \t\r\n") != std::string::npos) return filtered;
    std::vector<std::string> lines;
    std::istringstream in{std::string(output)};
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto trimmed = ltrim_copy(line);
        if (trimmed.empty() || trimmed.starts_with("\x1b[0m@@mcpp ") || trimmed.starts_with("@@mcpp ")) continue;
        lines.push_back(std::move(line));
    }
    if (lines.empty())
        return "the build stopped with no output: ninja named no failed step and printed nothing\n"
               + ninja_exit_note(exitCode, ninjaProgram);
    constexpr std::size_t kTail = 40;
    std::string out = ninja_exit_note(exitCode, ninjaProgram)
                    + "ninja named no failed step; its last lines:\n";
    for (std::size_t i = lines.size() > kTail ? lines.size() - kTail : 0; i < lines.size(); ++i)
        out += "  " + lines[i] + "\n";
    return out;
}

std::string filter_ninja_output(std::string_view output,
                                std::span<const std::string> commandPrefixes) {
    std::string filtered;
    std::string line;
    std::istringstream in{std::string(output)};
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        auto trimmed = ltrim_copy(line);
        if (trimmed.starts_with("ninja: Entering directory")
            || trimmed.starts_with("ninja: build stopped")
            || is_ninja_progress_line(trimmed)
            // The report's status marker (build progress design 2026-09-29),
            // and a nested ninja's copy of it, its escape sequence stripped.
            || trimmed.starts_with("\x1b[0m@@mcpp ") || trimmed.starts_with("@@mcpp ")
            || is_command_line(trimmed, commandPrefixes)) {
            continue;
        }
        // Keep WHICH output failed. Dropping this line entirely (as we used to)
        // is why #311's report couldn't tell a BMI staging failure from a
        // compile error. Normalized to lowercase `failed:` so it reads as part
        // of mcpp's own diagnostics, and `[code=N]` is dropped as noise.
        if (trimmed.starts_with("FAILED:")) {
            auto target = ltrim_copy(trimmed.substr(std::string_view("FAILED:").size()));
            if (target.starts_with("[code=")) {
                if (auto close = target.find(']'); close != std::string::npos)
                    target = ltrim_copy(target.substr(close + 1));
            }
            while (!target.empty()
                   && std::isspace(static_cast<unsigned char>(target.back())))
                target.pop_back();
            if (target.empty()) continue;
            filtered += "failed: ";
            filtered += target;
            filtered.push_back('\n');
            continue;
        }
        filtered += line;
        filtered.push_back('\n');
    }
    return filtered;
}

NinjaRun run_ninja_reporting(const std::vector<std::string>& argv,
                             std::vector<std::pair<std::string, std::string>> env,
                             std::chrono::milliseconds deadline,
                             mcpp::build::progress::Build& progress,
                             bool verbose,
                             std::span<const std::string> commandPrefixes,
                             mcpp::build::progress::PassKind kind,
                             const std::function<bool()>& shouldStop) {
    NinjaRun run;
    for (auto& kv : progress.environment()) env.push_back(std::move(kv));
    progress.pass_begin(kind);
    // The lines after `FAILED:` up to the next status line are the failed
    // step's command and output; the lines after a status line alone are a
    // successful step's output, which only --verbose shows (as before).
    bool inFailure = false;
    auto on_line = [&](std::string_view line) {
        // A status line is the report's, not ninja's output: the advice and
        // the failure report read `output`, and must not see the markers.
        if (auto st = mcpp::build::progress::parse_status(line)) {
            inFailure = false;
            progress.status(*st);
            if (verbose)
                mcpp::ui::line(std::format("[{}/{}] {}", st->finished, st->total, st->text));
            return;
        }
        run.output.append(line).push_back('\n');
        auto trimmed = line;
        while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t'))
            trimmed.remove_prefix(1);
        if (trimmed.starts_with("FAILED:")) {
            inFailure = true;
            if (auto pkg = progress.failed(trimmed.substr(std::string_view("FAILED:").size())))
                mcpp::ui::error(pkg->empty() ? std::string("build failed")
                                             : std::format("build failed in {}", *pkg));
            run.reported = true;
        }
        if (inFailure) {
            if (verbose) mcpp::ui::block(line);
            else if (auto f = filter_ninja_output(line, commandPrefixes); !f.empty())
                mcpp::ui::block(f);
            return;
        }
        if (verbose) mcpp::ui::line(line);
    };
    // A ninja that cannot be started is reported through `on_line`, into the
    // output the failure report reads.
    const auto result=mcpp::run::execute(argv,{.env=env,.total=deadline,.on_line=on_line,.should_stop=shouldStop});
    run.exitCode=result.exit_code;run.timedOut=result.timed_out;
    progress.pass_end();
    return run;
}

mcpp::build::progress::Record step_record(const BuildPlan& plan,
                                          const mcpp::build::progress::Attribution& attribution) {
    std::vector<mcpp::build::progress::PackageInfo> declared;
    declared.reserve(plan.packages.size());
    for (auto const& p : plan.packages)
        declared.push_back({p.name, p.requested, p.subject, p.cachedUnits, 0, p.detail, p.source});
    // A compile's source is stated relative to its package's root, and the
    // profile's descriptor is the one `Finished` states on the full path, so
    // that the fast path states it too (build output design revision 3, §7.3).
    auto record = attribution.record(declared, plan.packageRoots);
    record.descriptor = profile_descriptor(plan.manifest.buildConfig);
    return record;
}

// The aggregate target for everything staged out of the global cache. Named
// with a leading underscore so it cannot collide with a module or target name
// (both of which are identifiers or paths).
constexpr std::string_view kStagedCacheGoal = "_mcpp_staged_cache";

std::string emit_ninja_string(const BuildPlan& plan) {
    return emit_ninja_string(plan, nullptr);
}

void sweep_stale_placements(const std::filesystem::path& outputDir,
                            const std::vector<std::filesystem::path>& placed,
                            const std::filesystem::path& stateDir) {
    namespace fs = std::filesystem;
    std::set<std::string> now;
    std::string text;
    for (auto const& d : placed) {
        const auto rel = d.is_absolute() ? d.lexically_normal().lexically_relative(outputDir) : d.lexically_normal();
        const auto line = rel.generic_string();
        if (line.empty() || line.starts_with("..")) continue;
        if (now.insert(line).second) text += line + "\n";
    }
    const auto listPath = stateDir / "placed.list";
    std::error_code ec;
    std::string old;
    if (fs::exists(listPath, ec)) {
        std::ifstream in(listPath, std::ios::binary);
        old.assign(std::istreambuf_iterator<char>(in), {});
    }
    if (old == text) return;
    std::istringstream lines(old);
    for (std::string line; std::getline(lines, line);) {
        if (line.empty() || now.contains(line) || line.starts_with("..")) continue;
        const auto stale = outputDir / fs::path(line);
        if (fs::is_regular_file(stale, ec)) fs::remove(stale, ec);
    }
    fs::create_directories(outputDir, ec);
    std::ofstream(listPath, std::ios::binary | std::ios::trunc) << text;
}

std::string emit_ninja_string(const BuildPlan& plan, std::string* placements,
                              mcpp::build::progress::Attribution* attribution,
                              std::vector<std::filesystem::path>* placed) {
    // dyndep requires P1689 scanning capability:
    //   GCC: built-in -fdeps-format=p1689r5
    //   Clang: external clang-scan-deps tool (same P1689 output format)
    //   (MSVC /scanDependencies is the future third driver — scanner design §3a)
    auto caps = mcpp::toolchain::capabilities_for(plan.toolchain);
    bool has_scanner = caps.has_builtin_p1689_scan || !plan.scanDepsPath.empty();
    bool dyndep = dyndep_mode_enabled() && has_scanner;
    auto traits = mcpp::toolchain::bmi_traits(plan.toolchain);
    // The module-edge shape, decided once in prepare (mcpp.build.schedule).
    // dyndep is a precondition: without it nothing declares BMIs as outputs, so
    // there is no BMI edge for importers to depend on.
    const bool splitBmi = plan.scheduleTag == "detach-codegen" && dyndep;
    // Ninja has extra slots for BMI publication and join edges. Ordinary
    // compilers must share the supervisors' semaphore rather than use that
    // larger slot count as their own concurrency bound.
    // Every capped graph (2026.11.7.1): the executor also registers each
    // compiler as a participant of the build's generation.
    // No number of compilers here: the generation carries the cap, so the
    // graph is the same whatever the job count (e2e 861).
    const std::string compilerPrefix = plan.scheduleCompilerCap > 0
        ? std::string("$mcpp __compiler-cap --sem $sched_dir --output $out --depfile $out.d -- ")
        : std::string{};
    // WHAT THE EXECUTOR READS FOR THE COMPILER (design 2026-11-19 §20): the
    // record of the files a compile read, when the compiler writes one that is
    // not a Make rule (cl.exe's `/sourceDependencies`, T1), and the encoding of
    // the text it writes, when that is not UTF-8 (`console`, T2). A GNU
    // toolchain's commands carry neither and are unchanged.
    const auto& readingDialect = mcpp::toolchain::dialect_for(plan.toolchain);
    const std::string recordWord =
        readingDialect.inputsRecord == std::string_view("source-dependencies")
            ? std::string(" --source-dependencies $out.json") : std::string{};
    const std::string textWord = readingDialect.textEncoding == std::string_view("utf-8")
        ? std::string{} : std::format(" --text {}", readingDialect.textEncoding);
    // A COMPILE WRITES PATHS OF ITS OWN ATTEMPT where the toolchain's outputs
    // are relocatable, and the executor publishes them (design 2026-11-19
    // §10.6): a compiler that outlives its build cannot rewrite a published
    // output. The C and C++ drivers, their assembler, and the dependency scans;
    // the NASM and resource compilers write in place, not having been measured.
    const auto relocation = mcpp::toolchain::output_relocation(plan.toolchain);
    const std::string relocateWord = relocation.relocatable
        ? std::format(" --relocate {}", relocation.auxNaming.empty() ? std::string_view("none") : relocation.auxNaming)
        : std::string{};
    const std::string driverPrefix = plan.scheduleCompilerCap > 0
        ? std::format("$mcpp __compiler-cap --sem $sched_dir --output $out --depfile $out.d{}{}{} -- ",
                      relocateWord, recordWord, textWord)
        : std::string{};
    const std::string scanPrefix = plan.scheduleCompilerCap > 0
        ? std::format("$mcpp __compiler-cap --sem $sched_dir --output $out --depfile $out.d{}{} -- ",
                      relocation.relocatable ? " --relocate none" : "", textWord)
        : std::string{};
    // The same executor for an edge that writes a BMI: it holds the previous
    // BMI while the compiler runs and puts it back when the new one is
    // equivalent (`mcpp.buildopt.keep`), which is what lets `restat` end the rebuild at
    // this edge. The executor does it, not a shell fragment of the command, so
    // every host has it (SPEC-018 §3); `$bmi_out` is empty on an edge of this
    // rule that provides no module, and the executor then keeps nothing.
    //
    // `--object`: `$out` is an object, kept when the compiler writes the bytes
    // it had, so that what archives or links it is not run (mcpp#946 O5). A
    // BMI edge of the two-phase schedule writes no object and names its BMI
    // as `$out`.
    auto bmi_keeping_prefix = [&](std::string_view bmi) {
        return plan.scheduleCompilerCap > 0
            ? std::format("$mcpp __compiler-cap --sem $sched_dir --output $out --depfile $out.d{}"
                          " --bmi \"{}\"{}{}{} -- ", bmi == "$out" ? "" : " --object", bmi, relocateWord,
                          recordWord, textWord)
            : std::string{};
    };
    const std::string objectPrefix = plan.scheduleCompilerCap > 0
        ? std::format("$mcpp __compiler-cap --sem $sched_dir --output $out --depfile $out.d --object{}{}{} -- ",
                      relocateWord, recordWord, textWord)
        : std::string{};
    // The other split shape. Clang publishes no BMI early — it writes the BMI
    // at the end of the compile — so the GCC trick of releasing the file
    // mid-compile has nothing to release. What clang has instead is a driver
    // mode that stops once the BMI exists, so the split is two INDEPENDENT
    // PROCESSES over the same source: one emits the BMI (fast; importers wait
    // only on this), one emits the object (slow; nobody waits on it).
    //
    // The object edge recompiles the source rather than reading the BMI back.
    // That is not a missed shortcut — see BmiTraits::bmiOnlyFlags: the BMI that
    // CAN be read back is clang's *full* BMI, which is ~2x larger and makes
    // clang 22.1.8 miscompile a downstream TU on mcpp's own graph. MEASURED on
    // src/build/prepare.cppm: BMI edge 1.67s, object edge 7.31s, against 7.35s
    // for the single edge — so ~22% more CPU buys a 4.4x shorter critical path,
    // and both outputs are byte-identical to the single-edge build's.
    const bool twoPhase = plan.scheduleTag == "two-phase" && dyndep
                       && !traits.bmiOnlyFlags.empty();
    const auto& dial = mcpp::toolchain::dialect_for(plan.toolchain);
    std::string out;
    auto append = [&](std::string s) {
        if (attribution) attribution->statement(s);
        out += std::move(s);
    };
    auto attribute = [&](std::string_view package) {
        if (attribution) attribution->owner(package);
    };

    append("# Auto-generated by mcpp v0.0.1. Do not edit by hand.\n");
    // #407: the graph declares which mode produced it, because three modes
    // write this one file and the fast path has to know what it is about to
    // replay. Must stay within the first few lines — see read_shape.
    append(mcpp::build::header_line(plan.graphShape, plan.scheduleTag,
                                    plan.accelOverridden,
                                    plan.packFormat, plan.requestTag) + "\n");
    append("ninja_required_version = 1.11\n\n");
    // The depfile's form, which an edge may replace (see `mmd_flag`).
    append("mmd = -MMD\n\n");
    // THE PLAN'S OWN STATE (design 2026-11-27 §3.7.1): ninja's log and
    // dependencies, the compilers' semaphore and the placement list, in the
    // plan's directory when it has one and in the configuration's otherwise,
    // where they always were (the evaluated commands are then unchanged).
    {
        const auto at = [&](std::string_view name) {
            return escape_ninja_path(plan.stateDir.empty() ? std::filesystem::path(name)
                                                           : plan.stateDir / name);
        };
        if (!plan.stateDir.empty()) append(std::format("builddir = {}\n", escape_ninja_path(plan.stateDir)));
        append(std::format("sched_dir = {}\nplacements_list = {}\n\n", at(".mcpp-sched"), at("placements.list")));
    }

    // All compile/link flags are computed once via flags.cppm.
    auto flags = compute_flags(plan);
    // A unit's own flags: its package's, then its package's `trim_paths` map
    // (mcpp#844), so that nothing outside the package's closure reaches it.
    auto unit_trim = [&](const CompileUnit& cu) -> std::string_view {
        if (cu.testUnit) return {};   // a test's own file keeps its paths
        auto it = flags.trimByPackage.find(cu.packageName);
        return it == flags.trimByPackage.end() ? std::string_view{} : std::string_view(it->second);
    };
    auto unit_cxx_flags = [&](const CompileUnit& cu) {
        return join_compile_flags(cu.packageCxxflags) + std::string(unit_trim(cu));
    };
    auto unit_c_flags = [&](const CompileUnit& cu) {
        return join_compile_flags(cu.packageCflags) + std::string(unit_trim(cu));
    };

    // Everything that has to sit beside the artifact: the runtime placement
    // resolver's one answer over the declared deploys, the runtime search
    // directories' DLLs and the toolset's C++ runtime (CompileFlags::
    // runtimeDeploy, mcpp.build.runtime_placement). Read ONCE, here, because
    // three places below consume the list -- the implicit dependency of each
    // executable, the copy edges, and `default` -- and a list that is complete
    // in two of them is a graph where the DLL is copied only when something
    // else happens to ask.
    const auto& deployFiles = flags.runtimeDeploy;

    // A workspace plan's link groups (workspace design 2026-09-29 §15): a
    // member's units link with the flags of the member's closure and take the
    // runtime files of that closure, computed by the same `compute_flags` from
    // a copy of the plan with the group's fields in place of the plan's.
    std::vector<CompileFlags> groupFlags;
    if (!plan.linkGroups.empty()) {
        BuildPlan view = plan;
        for (auto& g : view.linkGroups) {
            swap_link_group(view, g);
            groupFlags.push_back(compute_flags(view));
            swap_link_group(view, g);
        }
    }
    // Every file placed beside an artifact: the plan's own deploy set (a
    // workspace plan's virtual root has no program, so none), each group's,
    // and the graph-built shared libraries each group's units load.
    std::vector<BuildPlan::DeployFile> placedFiles;
    if (!plan.manifest.package.virtualRoot) placedFiles = deployFiles;
    for (std::size_t g = 0; g < groupFlags.size(); ++g) {
        if (plan.linkGroups[g].linkOnly) continue;
        for (auto const& d : groupFlags[g].runtimeDeploy) placedFiles.push_back(d);
        for (auto const& pl : plan.linkGroups[g].placements)
            placedFiles.push_back({{pl.source}, pl.dest});
    }
    if (placed)
        for (auto const& d : placedFiles) placed->push_back(d.dest);

    // ── A platform's link inputs and seal (SPEC-013 §4, §4.6) ──────────────
    //
    // An input the platform names is linked into every executable and shared
    // library: a file of the platform package, or the standard output of a
    // program saved under `obj/platform/<as>` by its own edge; an assembly
    // source is assembled for the target first, by the compiler and nothing
    // of the project's flags (the notes of an ok image are the case). The
    // seal steps run on the linked file, written beneath `obj/platform/`, and
    // only a file every step accepted is published under the artifact's name.
    auto const& pf = plan.platform;
    const bool platformLld  = pf.fields.link.driver.value == "lld";
    const bool platformSeal = !pf.fields.link.seal.empty();
    // A program a platform names, as the platform resolved it, or its name for
    // PATH at build time.
    auto platform_program = [&](const std::string& name) {
        auto it = pf.tools.find(name);
        return it == pf.tools.end() ? name : it->second;
    };
    std::vector<std::filesystem::path> platformInputs;
    if (!pf.fields.link.inputs.empty()) {
        const auto tt = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple);
        const bool clangDriver = plan.toolchain.compiler == mcpp::toolchain::CompilerId::Clang;
        append("rule platform_capture\n");
        append("  command = $mcpp platform-step capture --out $out -- $argv\n");
        append("  description = GEN $out\n\n");
        append("rule platform_asm\n");
        std::string self;
        for (auto const& w : mcpp::toolchain::driver_self_words(plan.toolchain)) self += w + " ";
        append(std::format("  command = $cc {}{}-c $in -o $out\n", self,
                           clangDriver && tt ? std::format("--target={} --no-default-config ",
                                                           tt->llvm_triple())
                                             : std::string{}));
        append("  description = AS $out\n\n");
        for (auto const& in : pf.fields.link.inputs) {
            std::filesystem::path src;
            if (!in.from.empty()) {
                src = std::filesystem::path("obj") / "platform" / in.as;
                std::string argv, implicitIn;
                for (std::size_t i = 0; i < in.from.size(); ++i) {
                    const auto word = i == 0 ? platform_program(in.from[0]) : in.from[i];
                    argv += " " + ninja_command_word(word);
                }
                if (auto it = pf.tools.find(in.from[0]); it != pf.tools.end())
                    implicitIn = " | " + escape_ninja_path(std::filesystem::path(it->second));
                append(std::format("build {} : platform_capture{}\n", escape_ninja_path(src), implicitIn));
                append("  argv =" + argv + "\n\n");
            } else {
                src = std::filesystem::path(in.file);
            }
            const auto ext = src.extension().string();
            if (ext == ".S" || ext == ".s") {
                auto obj = std::filesystem::path("obj") / "platform" / src.filename();
                obj.replace_extension(".o");
                append(std::format("build {} : platform_asm {}\n\n",
                                   escape_ninja_path(obj), escape_ninja_path(src)));
                platformInputs.push_back(std::move(obj));
            } else {
                platformInputs.push_back(std::move(src));
            }
        }
    }
    // The shared artifacts of this plan, which a seal step's `{needed}` names.
    std::set<std::filesystem::path> sharedOutputs;
    for (auto const& lu : plan.linkUnits)
        if (lu.kind == LinkUnit::SharedLibrary) sharedOutputs.insert(lu.output);
    if (platformSeal) {
        // The steps, one per line, words separated by a tab, beside the
        // configuration; their digest is part of the command, so a changed
        // step reseals.
        std::string steps;
        for (auto const& step : pf.fields.link.seal) {
            std::string line;
            for (std::size_t i = 0; i < step.size(); ++i) {
                if (i) line += '\t';
                line += i == 0 ? platform_program(step[0]) : step[i];
            }
            steps += line + "\n";
        }
        // IN THE COMMAND, HEX-ENCODED, NOT IN A FILE BESIDE IT: a file under
        // `obj/` is gone after `rm -rf obj`, and a build that does not plan
        // again (its graph is current) then ran the seal with no steps and
        // published the artifact unsealed. The command is the steps, so a
        // changed step reseals by the command's own change.
        static constexpr char kHex[] = "0123456789abcdef";
        std::string hex;
        for (unsigned char ch : steps) { hex += kHex[ch >> 4]; hex += kHex[ch & 15]; }
        append("seal_with =\n");
        append("rule platform_seal\n");
        append(std::format("  command = $mcpp platform-step seal --steps-hex {} -- $in $out $seal_with\n",
                           hex));
        append("  description = SEAL $out\n\n");
    }

    // ── The raw image a flasher takes ──────────────────────────────────────
    //
    // Only freestanding targets get this; a hosted binary is loaded by a
    // loader that wants the ELF.
    const auto fsObjcopy = mcpp::freestanding::resolve_objcopy(
        plan.toolchain.binaryPath, plan.toolchain.targetTriple);

    if (!fsObjcopy.empty()) {
        append("objcopy = " + ninja_tool_word(fsObjcopy) + "\n\n");
        // ── The raw image a flasher takes ──────────────────────────────────
        //
        // A SEPARATE EDGE with the ELF as its input, not a second output of
        // the link. A flat binary is produced by a different tool from a
        // finished ELF, and folding it into the link command would make the
        // two share one up-to-date check: touch a source, ninja relinks, and
        // whether the .bin is regenerated depends on the command happening to
        // run again rather than on a declared dependency. That is the shape
        // where an incremental build hands back a stale image.
        append("rule objcopy_bin\n");
        append("  command = $objcopy -O binary $in $out\n");
        append("  description = OBJCOPY $out\n\n");
    }

    bool need_c_rule = false, need_asm_rule = false, need_nasm_rule = false;
    for (auto& cu : plan.compileUnits) {
        if (is_c_source(cu))         need_c_rule = true;
        else if (is_gas_source(cu))  need_asm_rule = true;
        else if (is_nasm_source(cu)) need_nasm_rule = true;
    }

    // The macOS initializer-ordering shim (#336) is a C translation unit, so
    // it needs the C driver bindings even in a project with no .c sources.
    const bool need_ios_init_shim = flags.needsStreamInitShim;
    // The launcher (mcpp#755) prefixes the compiler in every rule that runs it;
    // a link through ccache is passed to the compiler unchanged.
    const std::string launch = flags.launcher.empty() ? std::string{}
        : ninja_tool_word(std::filesystem::path(flags.launcher)) + " ";
    // D29: THE TOOLCHAIN'S PRIVATE LIBRARIES ARE THE TOOLCHAIN'S. A managed
    // LLVM's library directories used to be put in ninja's environment as
    // LD_LIBRARY_PATH, so every `/bin/sh -c` ninja starts inherited them. A
    // shell that links libc++ (Android's bionic `sh`) then loaded the LLVM's,
    // built for glibc, and died before running anything:
    //   CANNOT LINK EXECUTABLE "/bin/sh": .../xim-x-llvm/23.1.3/lib/
    //     aarch64-unknown-linux-gnu/libc++.so is too small
    // (termux-docker, design 2026-10-10 §13). A managed payload's programs
    // carry their own search path (the RPATH xlings writes at install), so on
    // Linux the variable reaches no process ninja starts. A compiler without
    // one -- a toolchain named by path -- gets it on the tools alone, as an
    // `env` prefix. macOS keeps no such path at all
    // (`runtime_library_path_key`), Windows keeps its PATH.
    const std::string toolEnv = [&]() -> std::string {
        if (!(mcpplibs::os::host() == mcpplibs::os::platform::linux) || plan.toolchain.compilerRuntimeDirs.empty()) return {};
        if (auto facts = mcpp::runtime::elf::inspect_elf_runtime(flags.cxxBinary);
            facts && facts->searchPathTag != mcpp::runtime::elf::SearchPathTag::None)
            return {};
        return mcpp::build::command_line::clean_ld_library_path_prefix(
            plan.toolchain.compilerRuntimeDirs);
    }();
    append(std::format("cxx       = {}{}{}\n", toolEnv, launch, ninja_tool_word(flags.cxxBinary)));
    // The driver alone, for the dependency scan: `clang-scan-deps` reads its
    // argv[0] as the compiler (and the resource directory beside it), and a
    // launcher there is not one.
    append(std::format("cxx_driver = {}\n", ninja_tool_word(flags.cxxBinary)));
    append(std::format("cxxflags  = {}\n", flags.cxx));
    // ALWAYS emitted, for the reason `c_ldflags` is, 26 lines below — and the
    // two are referenced by the SAME rules. mcpp#426 recorded that reasoning
    // for one variable of `c_link`/`c_shared` and left the other conditional
    // on `need_c_rule || need_asm_rule || need_ios_init_shim` (asm_object
    // drives the C compiler too), which is a property of the COMPILE set and
    // says nothing about which LINK rules exist.
    //
    // mcpp#533 is what that cost. A package whose install was skipped has zero
    // compile units, so `need_c_rule` is false; its shared-library unit still
    // selects `c_shared`, `$cc` expands to nothing, and the shell is handed
    // `-shared` as a program name:
    //
    //   /bin/sh: 1: -shared: not found
    //
    // THIS IS NOT THE FIX FOR THAT, and must not be mistaken for one. It
    // makes the message name the linker instead of the shell; the defect is
    // that a link unit had no inputs, and `prepare.cppm` refuses that now. On
    // its own this line would only make the shared case quieter — and the
    // static case, which goes to `ar` and produces an empty archive with exit
    // 0, it does not touch at all. `check_undefined_ninja_variables` below is
    // what stops the class.
    append(std::format("cc        = {}{}{}\n", toolEnv, launch, ninja_tool_word(flags.ccBinary)));
    if (need_c_rule || need_ios_init_shim) {
        append(std::format("cflags    = {}\n", flags.cc));
    }
    if (need_asm_rule) {
        append(std::format("asmflags  ={}\n", flags.as));
    }
    if (need_nasm_rule) {
        append(std::format("nasm      = {}\n", ninja_tool_word(plan.nasmPath)));
        append(std::format("nasmfmt   = {}\n", plan.nasmFormat));
        append(std::format("nasmflags ={}\n", flags.nasm));
    }
    const bool need_rc_rule = !plan.resourceUnits.empty();
    if (need_rc_rule) {
        append(std::format("rc        = {}{}\n", toolEnv, ninja_tool_word(plan.rcPath)));
        std::string rcf;
        for (auto const& f : plan.rcFlags) { rcf += ' '; rcf += shell_quote_arg(f); }
        append(std::format("rcflags   ={}\n", rcf));
    }
    append(std::format("ldflags   ={}\n", flags.ld));
    // mcpp#426: the same line for a link unit with no C++ in it. ALWAYS
    // emitted, even when identical — `c_link` references `$c_ldflags`, and a
    // conditional definition would make an empty link line the failure mode on
    // exactly the toolchains where the two happen to agree.
    append(std::format("c_ldflags ={}\n", flags.ldC));

    // `ar` for cxx_archive.
    if (!flags.arBinary.empty()) {
        append(std::format("ar        = {}{}\n", toolEnv, ninja_tool_word(flags.arBinary)));
    } else {
        append("ar        = ar\n");
    }
    // Separate linker (link.exe) for the msvc dialect.
    const bool separateLinker =
        dial.linkStyle == mcpp::toolchain::CommandDialect::LinkStyle::SeparateLinker;
    if (separateLinker) {
        append(std::format("ld        = {}\n",
            flags.ldBinary.empty() ? std::string("link.exe")
                                   : ninja_tool_word(flags.ldBinary)));
    }
    // The linker itself, for a freestanding target whose compiler driver would
    // hand the link to a foreign one. Bound only when set, so a graph that does
    // not use it has no variable naming a tool it never runs.
    if (!flags.ldDriver.empty())
        append(std::format("ld_driver = {}{}\n", toolEnv, ninja_tool_word(flags.ldDriver)));
    // `$mcpp` is needed by stage_file in EVERY configuration (dyndep or not),
    // so the binding cannot live inside the `if (dyndep)` below.
    // The engine the planner chose for this directory (mcpp.build.graph_engine).
    append(std::format("mcpp      = {}\n",
                       ninja_tool_word(graph_engine_of(plan))));
    if (dyndep) {
        if (!plan.scanDepsPath.empty()) {
            append(std::format("scan_deps = {}{}\n", toolEnv, ninja_tool_word(plan.scanDepsPath)));
        }
    }
    append("\n");

    // Staging (cache → build dir) runs through mcpp itself instead of a
    // per-platform shell copy: it skips the write when the destination is
    // already equivalent, writes out-of-place + renames when it isn't, retries
    // transient sharing violations, and fails with a diagnostic that names the
    // likely holder. #311: `Copy-Item -Force` overwrote in place, so a std BMI
    // that clangd had memory-mapped failed the whole build with error 1224.
    // `restat = 1` is what makes the no-write path actually pay off — a skipped
    // stage must not dirty every importer of the staged BMI.
    // $verify is per-edge: empty (⇒ content comparison, the safe default) for
    // payloads whose bytes can change under an unchanged name — a rebuilt DLL
    // keeps its size, PE sections are page-padded — and `--verify size` for
    // BMIs and objects, which a language server may hold open.
    //
    // Reading the destination needs to OPEN it, and a holder may deny even that
    // (Windows CI: a MemoryMappedFile opened with FileShare.None →
    // ERROR_SHARING_VIOLATION on open, so content can't be compared and the
    // file can't be replaced either). Size comes from directory metadata, which
    // stays readable, so under `--verify size` a destination that cannot be
    // opened and has the source's size is taken as staged. One that can be
    // opened is compared by content under every mode (mcpp.build.stage).
    append("rule stage_file\n");
    append("  command = $mcpp stage $verify --output $out $in\n");
    append("  description = STAGE $out\n");
    append("  restat = 1\n\n");
    // #734 E4: every file a program's runtime needs beside it, placed by ONE
    // process. A process per file cost 4.5 s for 1270 files on a first
    // Windows build, against 0.5 s for one copying process. The list is a
    // file of the build directory, rewritten only when it changes, and an
    // input of the edge, so adding or removing an entry re-runs it; `restat`
    // keeps an unchanged destination's time stamp.
    append("rule stage_list\n");
    append("  command = $mcpp stage --list $placements_list\n");
    append("  description = STAGE $count files\n");
    append("  restat = 1\n\n");

    // P1: per-file dyndep rule. Converts one .ddi → .dd independently.
    //
    // `$bind` is per-edge, not per-graph: under two-phase only the units that
    // are actually SPLIT bind their record to the BMI. An implementation unit
    // or a plain .cpp still compiles in one edge whose output is the object,
    // and a `--target-bmi` there would name an edge nobody declared.
    //
    // `$module_map` names the unit's module map when it reaches a BMI below its
    // provider's directory (B1). Its value begins with the space that separates
    // it, so a unit without one has the command a plan of the root's modules
    // alone always had, in every graph: the rule's text was conditional on the
    // plan, and a unit of both the build's graph and the tests' (the program's
    // `main.cpp`) had two commands, so each command rescanned it after the
    // other.
    append(std::format(
        "rule cxx_dyndep\n"
        "  command = $mcpp dyndep --single --bmi-dir {} --bmi-ext {} $bind $expect$module_map --output $out $in\n"
        "  description = DYNDEP $out\n"
        "  restat = 1\n\n",
        traits.bmiDir, traits.bmiExt));

    // P2: cxx_module preserves BMI timestamps when interface is unchanged.
    // GCC always updates the .gcm timestamp even if content is identical.
    // We backup the BMI before compilation, compile, then restore the old
    // file if content is byte-identical. Combined with restat = 1 in the
    // dyndep file, this prevents cascading rebuilds when only the module
    // implementation changed (not the interface).
    //
    // $bmi_out is set per build edge to the BMI path (gcm.cache/<module>.gcm),
    // and ONLY on an edge whose unit actually provides a module.
    // Runtime library paths for private toolchain executables are scoped onto
    // the ninja subprocess instead of being emitted into each visible rule.
    //
    // `$module_output` AND `$module_lang` ARE PER-EDGE, AND THAT IS THE FIX
    // FOR A DEFECT THIS COMMENT USED TO DESCRIBE INSTEAD OF PREVENT.
    //
    // Both flags used to be rule-level constants built from the toolchain, so
    // every edge taking this rule got them whether or not it had a BMI. The
    // rule is chosen from the file's EXTENSION (`pick_rule`) and `$bmi_out` is
    // bound from what the SCAN found, so the two disagree whenever a
    // module-extension file provides no module — a `.cppm` holding an
    // implementation unit, or one whose declaration the scanner missed.
    //
    // What that produced, measured on clang 22.1.8:
    //   -fmodule-output=      empty value, accepted, exit 0, NO BMI WRITTEN;
    //                         the failure then surfaced at an unrelated
    //                         consumer as `module 'x' not found`.
    //   -x c++-module         an implementation unit compiled as an interface:
    //                         `missing 'export' specifier in module
    //                         declaration`. GCC's spelling is the plain
    //                         language, so the identical project built there
    //                         and not here.
    // The old comment on this spot read "If $bmi_out is empty (no module
    // provided), we just compile normally", which is what the two `[ -n ]`
    // guards below do for the BACKUP and the RESTORE. The flag between them
    // had no guard, and the sentence described a protection that was not
    // there.
    //
    // Binding both from the scan result puts the empty-flag state out of
    // reach by construction rather than by a shell test, and a shell test
    // could not have covered the Windows branch, which has no shell.

    // Command spellings come from the toolchain's CommandDialect (gnu vs
    // msvc); the rule *structure* is shared across compilers.
    // THE FILES A COMPILE READ COME FROM THE COMPILER'S RECORD FOR PROGRAMS
    // (mcpp#970, design 2026-11-19 §20 T1). cl.exe writes its JSON record
    // (`/sourceDependencies $out.json`), which the executor gives ninja as
    // lines of its own output, `kInputsPrefix` and a path each, read as
    // `deps = msvc` with that prefix: ninja's reader of a Make rule ends a name
    // at `'`, `&`, `;`, `^` or a backquote, which a Windows path may hold, and
    // takes the rest of such a line whole. Until 2026.11.19.1 these edges read
    // cl.exe's own `/showIncludes` lines: their prefix is a string of the
    // installed language and their paths text of the console's code page, so a
    // Visual Studio with only Chinese resources recorded no header at all, and
    // `VSLANG=1033` could not make it English.
    const bool msvcDialect = dial.id == std::string_view("msvc");
    const bool sourceRecord = dial.inputsRecord == std::string_view("source-dependencies");
    const std::string compile_tail = std::format(
        "{}{} $in {}$out",
        sourceRecord ? "/sourceDependencies $out.json " : "", dial.compileOnly, dial.outputObjPrefix);
    // mcpp#235: cxx_module/cxx_object had NO depfile at all on non-MSVC —
    // only cl.exe's edges tracked header deps (then via /showIncludes). So
    // editing a file #include'd inside a module's purview (or a plain
    // header pulled in by a .cpp) never invalidated the compile edge: the
    // P1689 scan already emits a `.dep`/`.d`-shaped list of textual
    // includes, but it was generated and discarded.
    //
    // Naively mirroring the nasm rule below (`-MD $out.d` + `deps = gcc` +
    // `depfile = $out.d`) does NOT work here: GCC's `-fmodules` bolts extra
    // "reversed" rules onto ANY -M*/-MF depfile for a TU that imports or
    // provides a module — e.g. for a module interface unit:
    //   obj/m.m.o gcm.cache/m.gcm: src/m.cppm src/vals.inc
    //   m.c++-module: gcm.cache/m.gcm
    //   .PHONY: m.c++-module
    //   gcm.cache/m.gcm:| obj/m.m.o
    // and for an importing TU:
    //   obj/main.o: src/main.cpp gcm.cache/std.gcm gcm.cache/m.gcm
    //   obj/main.o: m.c++-module std.c++-module
    //   CXX_IMPORTS += m.c++-module std.c++-module
    // Those extra records describe a Make-style dependency graph WITHIN the
    // depfile itself (e.g. gcm.cache/m.gcm "having its own inputs"), which
    // collides with gcm.cache/m.gcm already being a declared ninja-graph
    // OUTPUT of this same edge (`| gcm.cache/m.gcm`) — ninja's depfile
    // loader rejects that outright ("inputs may not also have inputs"),
    // confirmed empirically (e2e 118 failed the fresh build this way before
    // the filter below was added). GCC has no flag to suppress this.
    //
    // Fix: compile to a scratch `$out.d.raw`, then keep only the FIRST
    // record (target + its indented continuation lines — the plain textual
    // #include graph, which is all #235 needs) as `$out.d`; module BMI
    // deps stay tracked independently via the existing per-edge `dyndep`
    // binding, so dropping the reversed/module lines here loses nothing.
    // POSIX-only (`awk`): native Windows has no POSIX shell/toolset here
    // (see the existing "Windows: skip BMI restat optimization" branch
    // below), so a non-MSVC Windows toolchain keeps the pre-#235
    // behavior (no depfile) rather than depend on an unavailable filter —
    // cl.exe was unaffected either way (it had no -MMD).
    //
    // #257: these are TWO decisions, and 0.0.97 conflated them. Emitting a
    // depfile at all is the minimum correctness contract for textual include
    // tracking — without it, editing a file #include'd in a module purview
    // silently reuses a stale BMI. Stripping GCC's reversed make-rules is a
    // GCC-shaped detail of HOW that depfile arrives. Gating the first on the
    // second left Clang with no include tracking for four releases.
    //
    // Measured (bundled 20.1.7 / 22.1.8 vs gcc 16.1.0, module TU with a
    // purview #include):
    //   clang:  `x.o: x.cppm ops.inc`               — one plain rule
    //   gcc:    `x.o gcm.cache/x.gcm: x.cppm ops.inc`
    //           `x.c++-module: gcm.cache/x.gcm` + .PHONY + `gcm.cache/x.gcm:| x.o`
    // So Clang emits nothing the filter would need to remove, and the
    // conflated gate was protecting against a shape that does not exist.
    //
    // WHETHER A UNIT EMITS A GNU DEPFILE IS A PROPERTY OF THE COMPILER, NOT
    // OF THE HOST (the 2026-09-28 design, WS2). Until 2026.9.28.2 this read
    // `!(cl.exe) && !is_windows`, so every clang++ build on Windows -- the
    // default Windows row since #718 -- got no `-MMD`, and a header edit did
    // not rebuild the objects and BMIs that include it. Every GNU-dialect
    // compiler writes one now, on every host; only HOW GCC's filtered form
    // arrives depends on the host:
    //   * POSIX: the awk filter, in the same shell command, as before (so a
    //     POSIX build's commands are unchanged by the upgrade);
    //   * Windows: no shell to chain a filter in, so `mcpp depfile-filter`
    //     runs the compile itself and keeps the first record of the raw
    //     depfile (the same rule as the awk program).
    // cl.exe's record reaches the same Make rule through the executor (T1).
    const bool gnuDepfile = dial.inputsRecord == std::string_view("make");
    const bool needsGnuModuleFilter =
        gnuDepfile && plan.toolchain.compiler == mcpp::toolchain::CompilerId::GCC;
    // A C++ compile's depfile names the BMIs it read too, where the compiler needs to be told
    // (BmiTraits::moduleFileDepsFlag): ninja and the unit cache then read the imports from it.
    // `$mmd` is `-MMD`, and `-MD` on the edge of a unit whose system headers
    // include the project's own (CompileUnit::trackSystemHeaders, D17).
    const std::string mmd_flag =
        gnuDepfile ? (needsGnuModuleFilter ? std::string("$mmd -MF $out.d.raw ")
                                           : std::format("$mmd -MF $out.d{} ", traits.moduleFileDepsFlag))
                   : std::string{};
    const std::string mmd_filter =
        (needsGnuModuleFilter && !(mcpplibs::os::host() == mcpplibs::os::platform::windows))
        ? " && awk 'NR==1{print;next} /^[^ ]/{exit} {print}' "
          "\"$out.d.raw\" > \"$out.d\" && rm -f \"$out.d.raw\""
        : "";
    const std::string win_depfile_filter =
        (needsGnuModuleFilter && (mcpplibs::os::host() == mcpplibs::os::platform::windows))
        ? "$mcpp depfile-filter --raw $out.d.raw --out $out.d -- "
        : "";
    // The GNU driver writes the Make rule `$out.d`; the executor gives
    // cl.exe's record as lines of its output.
    auto append_cxx_deps = [&] {
        if (sourceRecord) {
            append("  deps = msvc\n");
            append(std::format("  msvc_deps_prefix = {}\n", mcpp::build::depfile::kInputsPrefix));
            return;
        }
        append("  deps = gcc\n");
        append("  depfile = $out.d\n");
    };
    // C and GAS units include headers too, and had no depfile on ANY
    // toolchain — the second half of the same asymmetry #257 reports. They
    // never carry module reversed-rules, so they need the flag but not the
    // filter.
    const std::string c_mmd_flag = gnuDepfile ? "$mmd -MF $out.d " : "";
    // #261: the flag payload of every compile/scan rule is unbounded — one
    // -I per dependency include dir — and on Windows ninja spawns through
    // CreateProcess, whose command line caps at 32767 chars. Route the
    // payload through a response file: the same mitigation the link rules
    // got in #247, for the same reason (there it was thousands of objects).
    //
    // Safe for every consumer: the gcc and clang drivers and cl.exe all
    // expand @file, and clang-scan-deps passes an @file in its post-`--`
    // command straight through to the driver (verified on the bundled
    // 20.1.7). nasm_object is deliberately NOT converted — NASM spells
    // response files `-@ file`, not `@file`, and its rule already sits
    // outside CommandDialect for that class of reason.
    //
    // POSIX keeps the inline form byte-identical: ARG_MAX is ample and an
    // inline command is far easier to re-run by hand when debugging.
    //
    // ONLY $local_includes goes in. Response-file content is tokenized
    // GNU-style, where backslash is an ESCAPE character, so every path that
    // moves off the command line must be forward-slashed — and the only
    // paths whose form this file controls are the -I/-idirafter entries it
    // builds via escape_flag_path(). $cxxflags carries paths produced
    // elsewhere (flags.cppm's -fprebuilt-module-path=, module-file mappings)
    // that are still native-separated; routing those through the rsp ate the
    // separators of the std.pcm path and broke every `import std;` on the
    // Windows CI leg. They stay inline, where a backslash is just a
    // character. Sufficient, too: the unbounded axis #261 is about is one -I
    // per dependency include dir, and the rest of the payload is bounded.
    // Also keyed on the msvc dialect, which only ever runs on Windows: it
    // makes the response-file shape reachable from a non-Windows test host,
    // the same over-approximation the link rules use (`separateLinker ||
    // is_windows`).
    const bool useCompileRsp = (mcpplibs::os::host() == mcpplibs::os::platform::windows) || msvcDialect;
    // A RESPONSE FILE OF THE PLAN'S OWN when the plan has a directory of its
    // own (design 2026-11-27 §3.7.1): ninja removes an edge's response file
    // once the edge ends, and two plans that run one edge at once -- a member
    // both select -- would otherwise remove the file the other's command is
    // about to read. The unit cache keys a response file by its content.
    const std::string rspFile = plan.stateDir.empty()
        ? std::string("$out.rsp") : std::format("$out.{}.rsp", plan.stateDir.filename().string());
    // THE BYTE ORDER MARK, FOR THE TOOLS THAT NEED ONE TO READ UTF-8 (#693).
    //
    // build.ninja is UTF-8, and Ninja copies `rspfile_content` into the
    // response file byte for byte. cl.exe, link.exe and lib.exe read a response
    // file as UTF-8 only when it begins with a byte order mark, and in the ANSI
    // code page otherwise. Measured on windows-latest (code page 1252, MSVC
    // 14.51): a UTF-8 file without the mark failed every non-ASCII case, with
    // it every case passed, including the same file written by Ninja, and ASCII
    // content passed both ways. The GNU drivers would read the mark as part of
    // the first argument, so it is written for the msvc dialect only; the link
    // rules below do the same for link.exe and lib.exe.
    // Both take the payload with its leading space, so callers read as
    // `command = $cxx{payload} ...` exactly like the inline form did.
    auto rsp_ref = [&](const std::string& payload) {
        return useCompileRsp ? " @" + rspFile : payload;
    };
    auto append_rspfile = [&](const std::string& payload) {
        if (!useCompileRsp) return;
        append(std::format("  rspfile = {}\n", rspFile));
        append(std::format("  rspfile_content ={}{}\n",
                           msvcDialect ? " " + std::string(kUtf8ByteOrderMark) : "", payload));
    };

    // Tell the driver, every time, that this TU is a module interface.
    //
    // The spelling is a property of the COMPILER FAMILY, not of the command
    // dialect — gcc and clang share the gnu dialect but need different values
    // — so it lives in BmiTraits. See the note there for the measurements
    // that rule out the alternative of tracking which suffix each driver
    // happens to know: that table expires with every compiler release, and
    // getting it wrong is SILENT (Clang hands an unrecognized suffix to the
    // linker, warns, and exits 0 having produced no BMI at all).
    const std::string module_src_flags{traits.moduleInterfaceLangFlag};
    // Rule-level, and correct here: every rule that reads this — cxx_module_bmi,
    // cxx_precompile, cxx_module_object — is reached only through a branch that
    // has already tested `cu.providesModule`, so the BMI path is never the empty
    // string on those edges. `cxx_module` is the one rule with no such guard,
    // and it takes `$module_output` per edge instead.
    const std::string module_output_flag = traits.needsExplicitModuleOutput
        ? std::string(traits.moduleOutputPrefix) + "$bmi_out" : "";
    append("rule cxx_module\n");
    if ((mcpplibs::os::host() == mcpplibs::os::platform::windows)) {
        const std::string payload = " $local_includes";
        append(std::format("  command = {}{}$cxx{} $cxxflags $unit_cxxflags"
                           " $module_output $module_lang {}{}\n",
                           win_depfile_filter, bmi_keeping_prefix("$bmi_out"), rsp_ref(payload), mmd_flag,
                           compile_tail));
        append_rspfile(payload);
        append_cxx_deps();
    } else {
        // `-x c++` / `-x c++-module` is POSITIONAL on GNU drivers: it must
        // precede `-c $in` (which compile_tail carries) or it applies to
        // nothing.
        //
        // The previous BMI used to be kept by this command itself -- `cp -p`
        // before the compiler, `$mcpp bmi-equal` and `mv` after it -- which a
        // host without a POSIX shell could not run, so the Windows rule above
        // had no cutoff at all. The comparison was never `cmp -s`: GCC stamps a
        // wall clock into the BMI, so a byte compare never reports "unchanged"
        // (measured: touching a module with 46 importers and no content change
        // cost 73.0 s before the comparison read the BMI, 0.22 s after).
        append(std::format("  command = "
               "{}$cxx $local_includes $cxxflags $unit_cxxflags"
               " $module_output $module_lang {}{}{}\n",
               bmi_keeping_prefix("$bmi_out"), mmd_flag, compile_tail, mmd_filter));
        append_cxx_deps();
    }
    append("  description = MOD $out\n");
    if (dyndep)
        append("  restat = 1\n");
    append("\n");

    if (splitBmi) {
        // Two edges driven by ONE compiler process. `$out` is the BMI here, so
        // the object path travels as `$obj_out`.
        //
        // The compiler command goes through a response file rather than the
        // command line: it is already joined and quoted for a shell, and
        // splitting it back into argv would mean reimplementing the shell's
        // rules — the assumption "one flag element == one argv token" has been
        // wrong in this file before.
        append("rule cxx_module_bmi\n");
        append(std::format("  command = $mcpp bmi-compile --bmi $bmi_out --slot $slot"
               " --self $mcpp --sem $sched_sem --object $obj_out"
               " --command-file $out.cmd --dep-from $scan_dep --dep-to $out.d{}\n", relocateWord));
        append(std::format(
            "  rspfile = $out.cmd\n"
            "  rspfile_content = $cxx $local_includes $cxxflags $unit_cxxflags{}{} {} $in {}$obj_out\n",
            module_output_flag, module_src_flags,
            dial.compileOnly, dial.outputObjPrefix));
        // THE SUPERVISOR OUTLIVES THIS EDGE, THE RSPFILE DOES NOT.
        //
        // ninja DELETES `$out.cmd` as soon as the edge finishes, and the edge
        // finishes when `bmi-compile` returns — which is the moment the BMI is
        // published, with the compiler still running under a detached
        // supervisor that was handed this same path.
        //
        // It is safe because of an ordering worth writing down: the supervisor
        // reads the file at start-up, and the BMI cannot appear until the
        // compiler it launched has produced one, so every SUCCESSFUL exit from
        // phase 1 is already downstream of that read.
        //
        // Phase 1 also has two exits that do NOT require the compiler to have
        // started — the no-supervisor grace and the hard limit. Both fail the
        // edge, so ninja does not proceed and a supervisor arriving afterwards
        // to a deleted file changes nothing. If a phase-1 exit is ever added
        // that reports SUCCESS without the compiler having started, this stops
        // holding: pass the command by value at that point, not by path.
        // The depfile is ADOPTED from the P1689 scan, not produced here.
        // MEASURED: the compiler's own -MMD file lands at 16.39s of a 16.55s
        // compile — AFTER the BMI is published at 2.36s — so this edge is over
        // before it exists. The scan's is equivalent for headers (compared on
        // real modules: the only prerequisites it lacks are `.gcm`, and those
        // are ninja's through dyndep). Copied rather than pointed at, because
        // ninja DELETES a depfile once it has folded it into .ninja_deps.
        append("  depfile = $out.d\n");
        append("  description = BMI $out\n");
        append("  restat = 1\n\n");

        append("rule cxx_module_obj\n");
        append("  command = $mcpp bmi-await --slot $slot --object $out\n");
        append("  description = OBJ $out\n");
        // The object is written by the detached compiler, so its mtime moves
        // outside this edge. Without restat ninja treats every join as having
        // changed its output and cascades into the link every time.
        append("  restat = 1\n\n");
    }

    if (twoPhase) {
        // Edge A — the BMI, and nothing else. `$out` is the BMI here.
        append("rule cxx_precompile\n");
        // The executor keeps the previous BMI as it does for `cxx_module`:
        // ninja's `restat` compares the output's MTIME, and a compiler that
        // rewrites an equivalent BMI still moves it. What ends the rebuild
        // here is putting the old file back.
        if ((mcpplibs::os::host() == mcpplibs::os::platform::windows)) {
            const std::string payload = " $local_includes";
            append(std::format(
                "  command = {}{}$cxx{} $cxxflags $unit_cxxflags{}{} {}$in {}$out\n",
                win_depfile_filter, bmi_keeping_prefix("$out"), rsp_ref(payload), traits.bmiOnlyFlags,
                module_src_flags, mmd_flag, dial.outputObjPrefix));
            append_rspfile(payload);
            append_cxx_deps();
        } else {
            append(std::format(
                "  command = "
                "{}$cxx $local_includes $cxxflags $unit_cxxflags{}{} {}$in {}$out\n",
                bmi_keeping_prefix("$out"), traits.bmiOnlyFlags, module_src_flags, mmd_flag,
                dial.outputObjPrefix));
            append_cxx_deps();
        }
        append("  description = BMI $out\n");
        append("  restat = 1\n\n");

        // Edge B — the object, compiled from the SAME SOURCE, with no
        // `-fmodule-output`: the BMI is edge A's output and two edges must not
        // write one file. Identical to cxx_object except for the language flag
        // that tells the driver this source is a module interface.
        append("rule cxx_module_object\n");
        if ((mcpplibs::os::host() == mcpplibs::os::platform::windows)) {
            const std::string payload = " $local_includes";
            append(std::format("  command = {}{}$cxx{} $cxxflags $unit_cxxflags{} {}{}\n",
                               win_depfile_filter, objectPrefix, rsp_ref(payload), module_src_flags,
                               mmd_flag, compile_tail));
            append_rspfile(payload);
            append_cxx_deps();
        } else {
            append(std::format(
                "  command = {}$cxx $local_includes $cxxflags $unit_cxxflags{} {}{}{}\n",
                objectPrefix, module_src_flags, mmd_flag, compile_tail, mmd_filter));
            append_cxx_deps();
        }
        append("  description = OBJ $out\n");
        append("  restat = 1\n\n");
    }

    append("rule cxx_object\n");
    if ((mcpplibs::os::host() == mcpplibs::os::platform::windows)) {
        const std::string payload = " $local_includes";
        append(std::format("  command = {}{}$cxx{} $cxxflags $unit_cxxflags {}{}\n",
                           win_depfile_filter, objectPrefix, rsp_ref(payload), mmd_flag,
                           compile_tail));
        append_rspfile(payload);
    } else {
        append(std::format(
            "  command = {}$cxx $local_includes $cxxflags $unit_cxxflags {}{}{}\n",
            objectPrefix, mmd_flag, compile_tail, mmd_filter));
    }
    append("  description = OBJ $out\n");
    append_cxx_deps();
    if (dyndep)
        append("  restat = 1\n");
    append("\n");

    if (need_c_rule) {
        append("rule c_object\n");
        const std::string payload = " $local_includes";
        append(std::format("  command = {}$cc{} $cflags $unit_cflags {}{}\n",
                           objectPrefix, rsp_ref(payload), c_mmd_flag, compile_tail));
        append_rspfile(payload);
        append("  description = CC $out\n");
        append_cxx_deps();
        if (dyndep)
            append("  restat = 1\n");
        append("\n");
    }

    if (need_asm_rule) {
        // GAS assembly (.S/.s) through the C driver: it preprocesses .S (cpp)
        // and assembles both, dispatching by extension. $asmflags is the
        // asm-safe flag subset (no -std / no -O — see flags.cppm).
        // TWO rules, split by case: the C driver preprocesses `.S` but not
        // `.s`. Asking for a depfile on a `.s` unit is not merely useless —
        // clang emits `argument unused during compilation: '-MMD'` for every
        // such file and writes nothing, and ninja's `deps = gcc` treats an
        // absent depfile as an error. So `.s` keeps the pre-#257 shape.
        const std::string payload = " $local_includes";
        append("rule asm_object\n");     // .S — preprocessed, tracks #include
        append(std::format("  command = {}$cc{} $asmflags $unit_asmflags {}{}\n",
                           driverPrefix, rsp_ref(payload), c_mmd_flag, compile_tail));
        append_rspfile(payload);
        append("  description = AS $out\n");
        append_cxx_deps();
        append("\n");

        append("rule asm_object_raw\n");  // .s — not preprocessed, no depfile
        append(std::format("  command = {}$cc{} $asmflags $unit_asmflags {}\n",
                           driverPrefix, rsp_ref(payload), compile_tail));
        append_rspfile(payload);
        append("  description = AS $out\n\n");
    }

    if (need_nasm_rule) {
        // NASM (.asm): its own fixed flag spelling — deliberately outside
        // CommandDialect. -MD/-MQ feed ninja's header tracking for %include.
        append("rule nasm_object\n");
        append(std::format("  command = {}$nasm -f $nasmfmt $local_includes $nasmflags "
               "$unit_asmflags -MD $out.d -MQ $out -o $out $in\n", compilerPrefix));
        append("  deps = gcc\n");
        append("  depfile = $out.d\n");
        append("  description = NASM $out\n\n");
    }

    if (need_rc_rule) {
        // Windows resources (mcpp#365). Two spellings, and the difference is
        // structural rather than cosmetic: GNU ld cannot consume a `.res`, so
        // windres is asked for a COFF object; link.exe and lld-link take a
        // `.res` directly, and rc.exe/llvm-rc produce nothing else.
        //
        // No depfile in either branch — neither tool can emit one (checked
        // against llvm-rc 22.1.8: /I, /D and no dependency output). What the
        // script pulls in is declared instead, from a scan of the .rc plus
        // [resources].extra-inputs, and lands on this edge as implicit inputs.
        append("rule rc_object\n");
        // The cl.exe toolchain's rc.exe writes its text as cl.exe does (T2).
        const std::string rcPrefix = plan.scheduleCompilerCap > 0
            ? std::format("$mcpp __compiler-cap --sem $sched_dir --output $out --depfile $out.d{} -- ",
                          plan.rcStyle == "msvc" ? textWord : std::string{})
            : std::string{};
        if (plan.rcStyle == "msvc")
            append(std::format("  command = {}$rc /nologo $rcflags /fo $out $in\n", rcPrefix));
        else
            append(std::format("  command = {}$rc -O coff $rcflags -o $out $in\n", rcPrefix));
        append("  description = RC $out\n\n");
    }

    // Link/archive/shared: driver-style (g++/clang++ are the linker) vs the
    // msvc dialect's separate link.exe/lib.exe. One emitter owns the rule
    // shape; `useRsp` decides whether $in is inlined or routed through a
    // response file (`$in → @$out.rsp` — the only `$i…` variable in any
    // link/archive command; revisit the first-match replace if a dialect
    // ever grows another).
    //
    // rsp is used ALWAYS, on every platform and every dialect. The objects of
    // one link edge are unbounded — an ecosystem package like opencv or ffmpeg
    // contributes thousands — and every way of spawning a command has a ceiling:
    //
    //   Windows   CreateProcess, 32 KiB command line (#247)
    //   POSIX     ninja spawns `sh -c "<whole command>"`, so the command is a
    //             SINGLE argv entry and hits MAX_ARG_STRLEN — 32 pages, 128 KiB
    //             — long before the 2 MiB ARG_MAX anyone would think to check.
    //
    // This used to read "POSIX keeps the inline form; ARG_MAX is ample and the
    // plain command is easier to reproduce by hand". Both halves were wrong.
    // ARG_MAX is the wrong limit, and it was never ample: measured on
    // mcpp-index's opencv-module, the inline link line was already 56 840 bytes
    // — 43% of a ceiling nothing was watching. mcpp#344 lengthened dependency
    // object paths (they now carry a per-package directory) and the same edge
    // reached 161 687 bytes, at which point ninja dies with
    //
    //     ninja: fatal: posix_spawn: Argument list too long
    //
    // naming no edge, no file and no cause. A build system may not have a
    // maximum project size that it discovers by crashing, and "how long is this
    // command" must not be a thing anyone has to keep in their head when
    // choosing an object path. clang/gcc drivers, link.exe, GNU ar and llvm-ar
    // all accept @rspfile, so there is one rule shape everywhere; the response
    // file sits next to the output and `cat`ing it beats reading a 160 KB line.
    // A LINKED ARTIFACT IS PUBLISHED WHOLE (design 2026-10-26 D22, E23).
    //
    // A process that starts a program while it is relinked used to see the
    // linker's work in progress: GNU ld unlinks and then writes in place, so
    // the name briefly holds a file that is not yet executable (EACCES,
    // measured 4 896 times in 25 relinks with four launchers), gold writes in
    // place (ETXTBSY), and macOS lets a running program's file be overwritten
    // (ENOEXEC). That is what `mcpp test` meets when another build of the
    // configuration relinks a test binary, and what makes it safe for an
    // execution to hold no lock. So, on POSIX, the linker writes
    // `<out>.tmp` and a rename -- atomic within one directory -- replaces the
    // name: a starter sees the old file or the new one (0 errors measured on
    // Linux and macOS). The SONAME and install name are set explicitly from
    // the final name (`soname_default`, `soname_flag`), so the temporary name
    // reaches no artifact.
    //
    // A PE image names itself after its output file (a DLL's export
    // directory), so a PE target is linked in place: from a POSIX host nothing
    // runs it, and on a Windows host `mcpp link-output` first moves the old
    // artifact aside -- Windows can rename, but not overwrite, a program that
    // runs (see cmd_link_output).
    //
    // A WebAssembly link is in place too. Emscripten names the files it writes
    // beside the output after the output (`app.js` and `app.wasm`), so a link
    // to `app.js.tmp` wrote no `app.wasm` and the implicit output the edge
    // declares was missing (mcpp-plugins' web-consumer, 2026.10.26.1). Nothing
    // on the build machine runs the artifact while it links.
    const bool inPlaceTarget = [&] {
        const auto t = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple);
        return t ? (t->is_pe() || t->is_wasm()) : (mcpplibs::os::host() == mcpplibs::os::platform::windows);
    }();
    // THE ROW'S COMPANIONS (design 2026-11-15 N33): removed before the link by
    // `link-output`, so one present afterwards is this link's. An earlier
    // link's `.wasm`, left beside a launcher linked with `-sSINGLE_FILE=1`,
    // was staged as the program's module.
    std::string companions;
    if (auto t = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple))
        if (auto const* row = mcpp::toolchain::target::find_row(t->str()))
            for (auto c : row->companions) companions += (companions.empty() ? "" : ",") + std::string(c);
    const std::string companionOption = companions.empty() ? std::string() : " --companions " + companions;
    // link.exe and lib.exe write their text as cl.exe does: `link-output`
    // decodes it where it reads it (design 2026-11-19 §20 T2).
    // An archive (`archive`) holds no permit and names its output as a word
    // of its own. On a POSIX host it is written whole under a temporary name
    // and renamed over the artifact, as a link is (design 2026-11-27 §3.7.1):
    // an archiver updates an archive in place, so two plans that archive one
    // library at once, or an archiver that is stopped, would leave a mix. A
    // lib.exe whose text is not UTF-8, and an archiver that reads no response
    // file, still run through `link-output`, which decodes the text or
    // expands the words.
    const std::string expandWord = flags.archiverTakesResponseFiles ? std::string{} : std::string(" --expand");
    auto publish_link = [&](std::string cmd, bool archive) {
        if ((mcpplibs::os::host() == mcpplibs::os::platform::windows)) {
            if (archive)
                return textWord.empty() && expandWord.empty()
                    ? cmd : "$mcpp link-output --output $out" + textWord + expandWord + " -- " + cmd;
            return "$mcpp link-output --output $out --aside" + companionOption + textWord + " -- " + cmd;
        } else {
            if (archive)
                return separateLinker
                    ? (textWord.empty() && expandWord.empty()
                           ? cmd : "$mcpp link-output --output $out" + textWord + expandWord + " -- " + cmd)
                    : "$mcpp link-output --output $out" + textWord + " --temporary" + expandWord + " -- " + cmd;
            if (!companions.empty() || !textWord.empty())
                return "$mcpp link-output --output $out" + companionOption + textWord + " -- " + cmd;
            if (inPlaceTarget) return cmd;
            if (cmd.find("-o $out") == std::string::npos) return cmd;
            // Through a directory of its own, `<dir>/.mcpp-link-<pid>/<file>` (cmd_link_output): one
            // command, so a permit around it is held until the artifact is in
            // place (2026.11.16.1; before it a shell sequence that renamed the
            // file after the linker's command had ended).
            return "$mcpp link-output --output $out --temporary -- " + cmd;
        }
    };
    {
        constexpr bool useRsp = true;
        // A LINK HOLDS A PERMIT AS A COMPILE DOES. Under the detached schedule
        // ninja is given six slots per compiler and the generation's semaphore
        // bounds the compilers, so every link a build reached at once ran at
        // once: a change that every test program links relinked mcpp's 26 tests
        // together, at 1 to 1.8 GB each, and a 16 GB machine ran out of memory.
        // A link takes a permit of the same semaphore, so compiles and links
        // together are what this machine runs at once; the graph still names no
        // number (e2e 861). An archive copies its members and holds none.
        const std::string linkPrefix = plan.scheduleCompilerCap > 0
            ? std::string("$mcpp __compiler-cap --sem $sched_dir --output $out -- ")
            : std::string{};
        auto link_rule = [&](std::string_view name, std::string cmd,
                             std::string_view desc) {
            // The linker's report of what it read (SPEC-004 §8.1): a link edge
            // depends on it as a compile edge depends on the compiler's.
            const bool reports = desc != "AR" && !separateLinker && !flags.linkReport.empty();
            if (reports) cmd += flags.linkReport;
            // The permit wraps the publication: the attempt's output is the
            // artifact in place when the command it holds exits.
            if (desc != "AR") cmd = linkPrefix + publish_link(std::move(cmd), false);
            else cmd = publish_link(std::move(cmd), true);
            append(std::format("rule {}\n", name));
            if (useRsp) {
                if (auto pos = cmd.find("$in"); pos != std::string::npos)
                    cmd.replace(pos, 3, "@" + rspFile);
                append(std::format("  command = {}\n", cmd));
                append(std::format("  rspfile = {}\n", rspFile));
                // `$in_newline`, not `$in`: ninja separates by newlines instead
                // of spaces. Routing the objects through a response file
                // removed the COMMAND-LINE ceiling but left a second one
                // nobody had reached yet — link.exe caps a response file's
                // LINE at 128 KiB:
                //
                //     fatal error LNK1170: line in command file contains
                //     135135 or more characters
                //
                // which is where mcpp-index's opencv-module landed on windows.
                // Same failure shape as the one above it: a build system may
                // not have a maximum project size it discovers by crashing.
                // Newline separation removes the last per-line bound — no
                // ceiling scales with the number of objects any more.
                //
                // Safe everywhere, so there is still one rule shape: GNU and
                // LLVM response-file parsing treat any whitespace as a
                // separator, newline included, and link.exe/lib.exe want
                // exactly this form.
                //
                // link.exe and lib.exe take the byte order mark that cl.exe
                // takes above (#693), and for the same reason.
                append(std::format("  rspfile_content = {}$in_newline\n",
                                   separateLinker ? kUtf8ByteOrderMark : ""));
            } else {
                append(std::format("  command = {}\n", cmd));
            }
            if (reports) append("  depfile = $out.d\n  deps = gcc\n");
            append(std::format("  description = {} $out\n\n", desc));
        };
        if (separateLinker) {
            link_rule("cxx_link",
                      "$ld /nologo /OUT:$out $in $ldflags $unit_ldflags",
                      "LINK");
            // lib.exe takes `/LTCG` for `/GL` objects, as CMake's IPO archive
            // rule passes it (2026.10.5.2).
            link_rule("cxx_archive", plan.manifest.buildConfig.lto
                          ? std::string("$ar /nologo /LTCG /OUT:$out $in")
                          : std::string(dial.archiveCmd), "AR");
            link_rule("cxx_shared",
                      "$ld /nologo /DLL /OUT:$out $implib_flag $def_flag "
                      "$in $ldflags $unit_ldflags",
                      "SHARED");
        } else if (platformLld) {
            // A PLATFORM THAT LINKS WITH `ld.lld` ITSELF (an ok image, SPEC 12.2):
            // its flags are the whole line, an executable is entered at the
            // symbol the platform states, and an artifact another loads has
            // its name and no entry. When the platform seals, each edge writes
            // beneath `obj/platform/` and the seal edge below publishes.
            const std::string entry = pf.fields.link.start.set
                ? std::format(" -e {}", pf.fields.link.start.value) : std::string{};
            link_rule("cxx_link",
                      "$ld_driver $ldflags $unit_ldflags" + entry + " -o $out $in", "LINK");
            link_rule("c_link",
                      "$ld_driver $c_ldflags $unit_ldflags" + entry + " -o $out $in", "LINK");
            link_rule("cxx_shared",
                      "$ld_driver $ldflags $soname_default $soname_flag $unit_ldflags -o $out $in",
                      "SHARED");
            link_rule("c_shared",
                      "$ld_driver $c_ldflags $soname_default $soname_flag $unit_ldflags -o $out $in",
                      "SHARED");
            link_rule("cxx_archive", std::string(dial.archiveCmd), "AR");
        } else if (!flags.ldDriver.empty()) {
            // THE LINKER, NOT THE DRIVER, AND THE OBJECTS COME LAST.
            //
            // A compiler driver accepts objects anywhere on the line and sorts
            // them out; `ld` resolves left to right, so a library named before
            // the object that needs it contributes nothing and the link fails
            // on a symbol that is present. This shape is only reached by a
            // freestanding target whose row carries an `lldEmulation`.
            link_rule("cxx_link",
                      "$ld_driver $ldflags $unit_ldflags -o $out $in", "LINK");
            link_rule("cxx_archive", std::string(dial.archiveCmd), "AR");
            link_rule("c_link",
                      "$ld_driver $c_ldflags $unit_ldflags -o $out $in", "LINK");
        } else {
            link_rule("cxx_link",
                      "$cxx $in -o $out $ldflags $unit_ldflags", "LINK");
            link_rule("cxx_archive", std::string(dial.archiveCmd), "AR");
            link_rule("cxx_shared",
                      "$cxx -shared $in -o $out $soname_default $ldflags $soname_flag "
                      "$implib_flag $def_flag $unit_ldflags",
                      "SHARED");
            // mcpp#426: a link unit with no C++ translation unit in it is
            // linked by the C driver. `g++` appends `-lstdc++` unconditionally,
            // and mcpp uses `--as-needed` in exactly one place (`-latomic`), so
            // a pure-C shared library came out with NEEDED libstdc++.so.6,
            // libm.so.6 and libgcc_s.so.1 against zero referencing symbols.
            // Measured with the C driver on the same object and the same
            // flags: libc.so.6, and nothing else.
            link_rule("c_link",
                      "$cc $in -o $out $c_ldflags $unit_ldflags", "LINK");
            link_rule("c_shared",
                      "$cc -shared $in -o $out $soname_default $c_ldflags $soname_flag "
                      "$implib_flag $def_flag $unit_ldflags",
                      "SHARED");
        }
    }

    // #336: one extra object, compiled from a generated C TU, whose only job
    // is to run first. Its own rule rather than the C rule above because it
    // has no includes (so no depfile machinery) and must not be perturbed by
    // whatever that rule grows next.
    //
    // THE CONFIGURATION'S, NOT A PLAN'S (design 2026-11-27 §3.7.1). The object
    // is below the configuration's directory and each plan keeps a ninja log
    // of its own, so a plan that had not built it built it again (measured on
    // macOS: `-p cli` after `--workspace` compiled it). `generator` takes an
    // object newer than its source as built without the plan's log: the
    // source is rewritten only when its bytes change, and the command is the
    // configuration's, which names the directory. Two plans that build it at
    // once each write a name of their own process and rename it, so a link
    // reads a whole object. The shim exists on macOS only, where ninja runs
    // the command through /bin/sh (`$$$$` is the shell's `$$`).
    if (need_ios_init_shim) {
        append("rule ios_init_object\n");
        append("  command = $cc $cflags -c $in -o $out.$$$$.tmp && mv -f $out.$$$$.tmp $out\n");
        append("  description = CC $out\n");
        append("  generator = 1\n\n");
    }

    // The auto-export edge. `mcpp coff-def` reads the same objects the link
    // consumes, so the DLL's surface cannot drift from what was compiled — and
    // it is an mcpp subcommand rather than a shell fragment because a generated
    // POSIX-shell command is skipped entirely on Windows, the only platform this
    // edge exists for.
    append("rule coff_def\n");
    append("  command = $mcpp coff-def --output $out --name $def_name $coff_args $in\n");
    append("  description = DEF $out\n\n");

    // A WINDOWS PROGRAM'S RUNTIME DLLS, PLACED AFTER ITS LINK (SPEC-007 R4.3).
    // A PE image has no run path, so a DLL in a runtime search directory
    // serves `mcpp run` (through `PATH`) and `mcpp pack`, and not a program
    // started by hand from the build directory. `mcpp place-dlls` reads the
    // program's import closure as `mcpp pack` does and publishes each DLL it
    // resolves in those directories beside the program. The names are not
    // known when this graph is written, because an action may populate the
    // directory, so the edge's output is a stamp and its depfile names the
    // DLLs it placed: a DLL replaced in its directory is placed again on the
    // next build. ELF and Mach-O keep their run paths, and a plan without
    // runtime search directories has no such edge.
    const bool placeRuntimeDlls = [&] {
        if (plan.linkIntent.runtimeSearchDirs.empty()) return false;
        const auto t = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple);
        return t ? t->is_pe() : (mcpplibs::os::host() == mcpplibs::os::platform::windows);
    }();
    if (placeRuntimeDlls) {
        std::string dirs;
        for (auto const& d : plan.linkIntent.runtimeSearchDirs)
            dirs += " " + ninja_command_word(d.string());
        append("rule place_dlls\n");
        // One destination, one writer (SPEC-007 R4.2/R4.3, #723): `place-dlls`
        // decides for itself which DLLs beside the program are another
        // writer's (see cmd_place_dlls), so the command line carries no list.
        // A list here changed whenever the plan's deploy set did -- and that
        // set reads runtime search directories a `prepare` action fills, so it
        // differs between the first plan and the second, and every build after
        // the first re-ran the placement (e2e 797).
        //
        // The C++ runtime's rule is passed as the contract gave it, with the
        // toolset's runtime directory: a name a `prepare` action brings into a
        // search directory after planning is decided by the same resolver
        // (mcpp.build.runtime_placement), not by search order. Both are
        // properties of the toolset and the contract, so the command stays the
        // same across the plans of one build.
        std::string crt = " --crt " + flags.runtimeCrtPolicy;
        if (flags.runtimeCrtPolicy != "system" && flags.runtimeCrtPolicy != "not-applicable"
            && !plan.toolchain.base.msvc.redistDir.empty())
            crt += " --toolset-crt " + ninja_command_word(plan.toolchain.base.msvc.redistDir.string());
        append("  command = $mcpp place-dlls --output $out --depfile $out.d" + crt
               + " $in" + dirs + "\n");
        append("  depfile = $out.d\n");
        append("  deps = gcc\n");
        append("  description = DLLS $in\n\n");
    }

    append("rule runtime_alias\n");
    if ((mcpplibs::os::host() == mcpplibs::os::platform::windows)) {
        // PE has no soname symlink, so the alias is a copy — and a copy of a
        // just-rebuilt DLL is exactly the hazard #311 is about (a program still
        // running from a previous `mcpp run` holds the old one). Route it
        // through the same staging primitive rather than a second in-place
        // PowerShell copy. Content-verified, so a same-size rebuild still
        // refreshes the alias.
        append("  command = $mcpp stage --output $out $in\n");
    } else {
        append("  command = mkdir -p $$(dirname $out) && rm -f $out && ln -s $$(basename $in) $out\n");
    }
    append("  description = ALIAS $out\n");
    if ((mcpplibs::os::host() == mcpplibs::os::platform::windows)) {
        append("  restat = 1\n");
    }
    append("\n");

    if (dyndep) {
        // Scan rule: produce P1689 .ddi for one TU.
        // GCC: built-in -fdeps-format=p1689r5 flags during preprocessing.
        // Clang: external clang-scan-deps tool with -format=p1689.
        append("rule cxx_scan\n");
        // The scan command is strictly LONGER than the compile command for
        // the same TU (it wraps it), so it carries the same unbounded
        // include payload through the same response file (#261).
        const std::string scanPayload = " $local_includes";
        if (msvcDialect) {
            // MSVC: compiler-integrated P1689 via /scanDependencies (scan
            // only — no codegen); /TP because our module units are .cppm.
            append(std::format("  command = {}$cxx_driver{} $cxxflags $unit_cxxflags "
                   "/scanDependencies $out /TP /c $in /Fo:$compile_target\n",
                   scanPrefix, rsp_ref(scanPayload)));
            // No $unit_lang here: /TP above already applies to every input,
            // and cl has no per-suffix recognition problem to fix — a module
            // interface is identified by /interface at COMPILE time, which
            // the scan does not do.
        } else if (plan.scanDepsPath.empty()) {
            // GCC path: compiler-integrated P1689 scanning.
            //
            // `-o` IS A FILE OF THE SCAN'S OWN. The driver creates it, empty,
            // whatever `-M` leaves it to write, and it used to be the unit's
            // object: every scan of a unit emptied the object the unit had.
            // Nothing read that object before its compile ran again, so
            // nothing failed -- and the compile then had no previous object
            // to find its output equal to (mcpp#946 O5). What the dyndep file
            // names is `-fdeps-target`.
            append(std::format("  command = {}\n", mcpp::modgraph::p1689::scan_command({
                .prefix = scanPrefix, .driver = "$cxx_driver" + rsp_ref(scanPayload),
                .flags = {"$cxxflags", "$unit_cxxflags"}, .lang = {"$unit_lang"}, .in = "$in", .out = "$out",
                .depsTarget = "$deps_target", .depFile = "$out.dep", .scratch = "$out.scan"})));
        } else {
            // Clang path: clang-scan-deps writes the P1689 JSON itself via -o
            // (LLVM 17+), like the GCC and MSVC branches above write theirs
            // via -fdeps-file= / /scanDependencies. Shell redirection would
            // force a `cmd /c` wrapper on Windows, and cmd.exe caps a command
            // line at 8191 chars — a quarter of the 32767 ninja gets from
            // CreateProcess — which any package with a large include-dir list
            // overruns (#261: 48 -I entries at a deep consumer path).
            append(std::format("  command = {}\n", mcpp::modgraph::p1689::scan_command({
                .prefix = scanPrefix, .driver = "$cxx_driver" + rsp_ref(scanPayload),
                .scanDeps = "$scan_deps", .flags = {"$cxxflags", "$unit_cxxflags"}, .lang = {"$unit_lang"},
                .in = "$in", .out = "$out", .compileTarget = "$compile_target"})));
        }
        append_rspfile(scanPayload);
        append("  description = SCAN $out\n\n");

        // Aggregate .ddi files into a Ninja dyndep file.
        append(std::format(
            "rule cxx_collect\n"
            "  command = $mcpp dyndep --bmi-dir {} --bmi-ext {} --output $out $in\n"
            "  description = COLLECT $out\n"
            "  restat = 1\n\n",
            traits.bmiDir, traits.bmiExt));
    }

    // Stage prebuilt std artifacts into the compiler-specific BMI cache.
    // A language server may hold these open, so they carry `--verify size`
    // (see the stage_file rule comment).
    // (ninja trims trailing whitespace in variable values, hence the space
//  lives in the rule's command string, not here)
    static constexpr std::string_view kHeldOpenVerify = "  verify = --verify size\n";
    // A BMI IS ONE NODE IN BOTH ITS SPELLINGS (mcpp#1015). A compiler that
    // finds BMIs through an absolute directory (`-fprebuilt-module-path=
    // <build dir>/pcm.cache`, absolute for compile_commands.json, flags.cppm)
    // names every BMI an importer read by that path in the depfile ninja keeps,
    // while the graph names the BMI below the build directory. ninja holds the
    // two spellings as two files, and the absolute one had no edge: it was read
    // when the build began and not again, so an importer of an importer whose
    // BMI the edit changed was compiled by the next build, which had no edit
    // (measured with clang 23.1.3: `c` edited, `b` kept its BMI, `main` was
    // compiled one build later). The edge that writes a BMI states the
    // absolute spelling as an implicit output too: ninja then knows one edge
    // writes both, and restat judges both by one file.
    auto also_absolute = [&](const std::filesystem::path& bmi) -> std::string {
        if (!traits.needsPrebuiltModulePath || bmi.empty() || bmi.is_absolute()) return {};
        return " " + escape_ninja_path((plan.outputDir / bmi).lexically_normal());
    };
    auto with_absolute = [&](const std::filesystem::path& bmi) -> std::string {
        const auto alias = also_absolute(bmi);
        return alias.empty() ? std::string{} : " |" + alias;
    };
    auto std_bmi_dst = mcpp::toolchain::staged_std_bmi_path(plan.toolchain, {});
    auto std_o_dst = std::filesystem::path("obj")
                   / std::format("std{}", dial.objExt);

    // #336 shim: source is written next to build.ninja by NinjaBackend::build.
    auto ios_init_src = std::filesystem::path("obj") / "mcpp_ios_init.c";
    auto ios_init_obj = std::filesystem::path("obj")
                      / std::format("mcpp_ios_init{}", dial.objExt);
    // Each statement is recorded with the package it is for (build progress
    // design 2026-09-29, §6.3); the shim is the build's own.
    attribute("");
    if (need_ios_init_shim) {
        append(std::format("build {} : ios_init_object {}\n",
                           escape_ninja_path(ios_init_obj),
                           escape_ninja_path(ios_init_src)));
        append("\n");
    }

    bool has_std_artifacts = !plan.stdBmiPath.empty() && !plan.stdObjectPath.empty();

    // WHICH LINK UNITS ACTUALLY NEED `std.o` (#416).
    //
    // `has_std_artifacts` only says "this toolchain has a prebuilt std module".
    // It was also the whole condition for appending `std.o` to every Binary,
    // TestBinary and SharedLibrary — so a link unit with no `import std`
    // anywhere in it still got the module's global initialiser linked in.
    //
    // THE TEST HAS TO BE TRANSITIVE. A unit that never writes `import std`
    // itself still needs the initialiser when a module it imports does; asking
    // only about the unit's own source is the same "the edge exists but nobody
    // depends on it" mistake as #405. So: reachability over the module graph.
    //
    // Getting it wrong UNDER-includes, and that fails loudly — `std.o` defines
    // exactly one symbol (`_ZGIW3std`, measured) and an importing TU references
    // it, so a missed unit is an undefined symbol at link time rather than a
    // silent miscompile.
    // The module map of each unit that reaches a BMI below its provider's
    // directory (pack drive and selection design 2026-10-01, B1), by
    // `CompileUnit::moduleScope`: module name -> BMI path, as the plan resolved
    // it.
    std::map<std::string, std::map<std::string, std::string, std::less<>>, std::less<>> scopeBmis;
    // Read as the dyndep step reads them: a GCC map names its repository
    // (`$root'), and its paths are below that (design 2026-10-26 part 2 §10.2).
    for (auto const& [key, scope] : plan.moduleScopes)
        scopeBmis[key] = mcpp::dyndep::parse_module_map(scope.content);
    std::unordered_map<std::string, std::vector<const CompileUnit*>> byModule;
    for (auto& cu : plan.compileUnits)
        if (!cu.providesModule.empty()) byModule[cu.providesModule].push_back(&cu);
    // The unit `importer`'s import of `name` means: the one provider, or the
    // one its module map names.
    auto provider_of = [&](const CompileUnit& importer,
                           const std::string& name) -> const CompileUnit* {
        auto it = byModule.find(name);
        if (it == byModule.end()) return nullptr;
        if (it->second.size() == 1) return it->second.front();
        auto sc = scopeBmis.find(importer.moduleScope);
        if (sc == scopeBmis.end()) return nullptr;
        auto m = sc->second.find(name);
        if (m == sc->second.end()) return nullptr;
        for (auto const* c : it->second)
            if (std::string(traits.bmiDir) + "/" + c->bmiFile == m->second) return c;
        return nullptr;
    };

    auto reaches_std = [&](const CompileUnit& start) {
        std::vector<const CompileUnit*> stack{&start};
        std::unordered_set<const CompileUnit*> seen;
        while (!stack.empty()) {
            const CompileUnit* cu = stack.back();
            stack.pop_back();
            for (auto& imp : cu->imports) {
                if (imp == "std" || imp == "std.compat") return true;
                auto const* next = provider_of(*cu, imp);
                if (next && seen.insert(next).second) stack.push_back(next);
            }
        }
        return false;
    };

    std::unordered_map<std::string, bool> objectNeedsStd;
    for (auto& cu : plan.compileUnits)
        objectNeedsStd[cu.object.generic_string()] = reaches_std(cu);

    auto unit_needs_std = [&](const LinkUnit& lu) {
        for (auto& o : lu.objects) {
            auto it = objectNeedsStd.find(o.generic_string());
            if (it != objectNeedsStd.end() && it->second) return true;
        }
        return false;
    };

    // mcpp#426: does this link unit contain any C++ at all?
    //
    // THE UNKNOWN CASE IS THE OPPOSITE OF `unit_needs_std`'s. That one treats
    // an object it cannot find as "does not need std" — a missing `std.o` is
    // recoverable. Here a wrong answer is an undefined-symbol link failure, and
    // objects produced by an `action` (prepare_actions) are NOT in
    // `plan.compileUnits` and have no declared language. Unknown ⇒ C++.
    //
    // No separate dependency walk is needed: a `kind = "lib"` dependency's
    // objects are appended into `lu.objects` by `append_package_objects`, so
    // their language is already known to the plan. A shared-library dependency
    // carries its own NEEDED and does not decide this unit's driver. The
    // answer is the plan's, because the refusal of a C++ shared library with
    // no C++ runtime asks the same question before this emitter runs (#641).
    auto unit_needs_cxx_runtime = [&](const LinkUnit& lu) {
        return mcpp::build::link_unit_holds_cxx(plan, lu);
    };
    // The standard library module is a dependency of the build: `std`.
    attribute("std");
    if (has_std_artifacts) {
        append(std::format("build {}{} : stage_file {}\n", escape_ninja_path(std_bmi_dst),
                           with_absolute(std_bmi_dst), escape_ninja_path(plan.stdBmiPath)));
        append(std::string(kHeldOpenVerify));
        append(std::format("build {} : stage_file {}\n", escape_ninja_path(std_o_dst),
                           escape_ninja_path(plan.stdObjectPath)));
        append(std::string(kHeldOpenVerify));
        append("\n");
    }

    bool has_std_compat = !plan.stdCompatBmiPath.empty() && !plan.stdCompatObjectPath.empty();
    auto compat_bmi_dst = std::filesystem::path(traits.bmiDir)
                        / std::format("std.compat{}", traits.bmiExt);
    auto compat_o_dst = std::filesystem::path("obj")
                      / std::format("std.compat{}", dial.objExt);
    // `std.compat` is built only when something imports it, so it belongs to
    // no package: a step that never runs would keep its package open (§3.2).
    attribute("");
    if (has_std_compat) {
        // std.compat.pcm depends on std.pcm — ensure std.pcm is staged first
        // so clang can resolve the transitive dependency when loading std.compat.pcm.
        append(std::format("build {}{} : stage_file {} | {}\n", escape_ninja_path(compat_bmi_dst),
                           with_absolute(compat_bmi_dst), escape_ninja_path(plan.stdCompatBmiPath),
                           escape_ninja_path(std_bmi_dst)));
        append(std::string(kHeldOpenVerify));
        append(std::format("build {} : stage_file {}\n", escape_ninja_path(compat_o_dst),
                           escape_ninja_path(plan.stdCompatObjectPath)));
        append(std::string(kHeldOpenVerify));
        append("\n");
    }

    // Aggregate target for everything staged out of the global cache. Named
    // with a leading underscore so it cannot collide with a module or target
    // name (both of which are identifiers or paths).
    constexpr std::string_view kStagedCachePhony = kStagedCacheGoal;

    auto bmi_path = [&traits](std::string_view name) {
        std::string s(traits.bmiDir);
        s += '/';
        for (char c : name)
            s.push_back(c == ':' ? '-' : c);
        s += traits.bmiExt;
        return s;
    };
    // The BMI a unit provides, where the plan placed it: below its package's
    // directory unless the root package provides it (B1).
    auto unit_bmi = [&](const mcpp::build::CompileUnit& cu) {
        return cu.bmiFile.empty() ? bmi_path(cu.providesModule)
                                  : std::string(traits.bmiDir) + "/" + cu.bmiFile;
    };
    // The BMI `cu`'s import of `name` means: its module map when it has one,
    // and the module's own name otherwise.
    auto import_bmi = [&](const mcpp::build::CompileUnit& cu, std::string_view name) {
        if (auto sc = scopeBmis.find(cu.moduleScope); sc != scopeBmis.end())
            if (auto it = sc->second.find(name); it != sc->second.end()) return it->second;
        return bmi_path(name);
    };

    // Rule selection is a pure function of the unit's KIND — never of its
    // extension. mcpp#272 fixed link-object collection while this stayed
    // extension-keyed, which routed a `.ixx` module interface to `cxx_object`:
    // the edge still DECLARED a BMI output (that line reads providesModule)
    // while the command line lost `-fmodule-output=`, so ninja asked for an
    // artifact the command was no longer told to produce.
    //
    // `.S` vs `.s` is the one extension test that survives, and deliberately:
    // it selects between two compile modes of ONE role (preprocessed or not),
    // which is not a role distinction.
    // The two flags a `cxx_module` edge takes from WHAT THE SCAN FOUND rather
    // than from the file's extension.
    //
    // `pick_rule` below answers "which rule shape", and an extension can answer
    // that: every module-extension file needs the module rule's depfile
    // handling and BMI-preservation machinery. It cannot answer "is this an
    // interface", because an implementation unit (`module M;`) is a legal
    // inhabitant of a `.cppm` and provides nothing. That second question is
    // answered here, once, from `cu.providesModule` — the same field `bmi_out`
    // is bound from, so the flag and the binding can no longer disagree.
    //
    // An implementation partition (`module M:part;`) writes a BMI but is not
    // an interface, and cl.exe is told so: `/internalPartition`, measured
    // (design 2026-10-10 §5.2) -- `/interface` on one is C3474 and no option
    // is C7621. Clang and GCC compile it as they compile an interface.
    auto module_edge_vars = [&](const mcpp::build::CompileUnit& cu) -> std::string {
        if (cu.providesModule.empty())
            return std::format("  module_lang ={}\n", traits.moduleImplLangFlag);
        std::string v = std::format("  module_lang ={}\n",
            cu.is_implementation_partition()
                ? traits.moduleImplPartitionLangFlag
                : traits.moduleInterfaceLangFlag);
        if (traits.needsExplicitModuleOutput)
            v += std::format("  module_output ={}{}\n", traits.moduleOutputPrefix,
                             unit_bmi(cu));
        return v;
    };

    auto pick_rule = [](const mcpp::build::CompileUnit& cu) -> std::string {
        if (cu.uses_module_rule()) return "cxx_module";
        switch (cu.kind) {
            case mcpp::SourceKind::ModuleInterface: return "cxx_module";
            case mcpp::SourceKind::C:               return "c_object";
            case mcpp::SourceKind::GasAsm:
                return cu.source.extension() == ".S" ? "asm_object"
                                                     : "asm_object_raw";
            case mcpp::SourceKind::NasmAsm:         return "nasm_object";
            default:                                return "cxx_object";
        }
    };

    // ── Cache-served units: stage edges instead of compile edges ────────
    //
    // A unit whose outputs are already in the global cache gets one stage_file
    // edge per artifact and is then skipped by every loop below — no scan edge,
    // no dyndep edge, no compile edge. Its outputs land at exactly the paths a
    // compile edge would have produced, so the link edges, the BMI implicit
    // inputs of consuming TUs and the runtime deployment edges are unchanged.
    //
    // This indirection is the whole point. The cache used to copy artifacts
    // into the build dir from inside prepare, leaving them declared as compile
    // edge outputs — and ninja treats an output with no command line in
    // .ninja_log as dirty ("command line not found in log"), so a fresh build
    // dir recompiled every one of them while the CLI printed "Cached". Making
    // the staging an edge is what gives ninja a record to compare against.
    //
    // `--verify size` for the same reason the std artifacts use it: a holder
    // may deny opening a staged BMI, and its size stays readable. The
    // destination is named by the module, not by the entry, so a readable one
    // is still compared by content: after an upgrade it holds the previous
    // version's BMI, often at the same size.
    //
    // ORDERING. Replacing a package's compile edges with stage edges also
    // removes the ordering those compile edges carried. A module partition is
    // the case that breaks: a consumer imports `pkg`, so its dyndep declares
    // `pkg`'s BMI and nothing else — the partition BMI `pkg:part` was reached
    // only because `pkg`'s own compile edge depended on it. With independent
    // stage edges, ninja may finish staging `pkg` and start the consumer while
    // `pkg:part` is still unstaged, and Clang then fails with
    // `failed to find module file for module 'pkg:part'`. (Observed on macOS
    // CI; Linux happened to win the race, which is exactly why this is stated
    // as an invariant rather than left to scheduling.)
    //
    // So every staged artifact becomes an ORDER-ONLY prerequisite of every edge
    // that is not itself staged. Order-only (`||`) is the right strength: the
    // real content dependencies are still declared where they always were (a
    // dyndep-supplied implicit input, or the static-mode implicit list), so a
    // changed BMI still invalidates its consumers — this adds sequencing, not
    // dirtiness. The cost is that a handful of copies finish before compilation
    // starts, which is what used to happen anyway when those units were built.
    //
    // The other direction. A staged BMI is read together with the BMIs of the
    // modules it imports, and one of those can be compiled HERE: a unit of the
    // package that its cache entry does not hold, such as a source the
    // package's build program writes below the consumer's target directory
    // (xpkg's `lua_stdlib`), or a module of a package that is not cached. The
    // consumer's dyndep names the staged BMI only, so the stage edge itself
    // waits for those BMIs, and a staged BMI that imports such a stage waits
    // for it in turn. Such a stage stays out of the aggregate: every compile
    // edge waits for the aggregate, and the compile the stage waits for is one
    // of them.
    std::string stagedOrderOnly;
    {
        const auto is_staged = [](const CompileUnit& cu) {
            return cu.servedFromCache && !cu.cachedObject.empty();
        };
        // Whether the BMI of `cu` exists only after a compile of this build:
        // it is compiled here, or it is staged and imports such a BMI.
        std::unordered_map<const CompileUnit*, bool> late;
        std::function<bool(const CompileUnit&)> after_a_compile =
            [&](const CompileUnit& cu) -> bool {
            if (!is_staged(cu)) return true;
            if (auto it = late.find(&cu); it != late.end()) return it->second;
            late[&cu] = false;          // module imports form no cycle
            bool waits = false;
            for (auto& imp : cu.imports)
                if (auto const* p = provider_of(cu, imp); p && after_a_compile(*p)) {
                    waits = true;
                    break;
                }
            return late[&cu] = waits;
        };
        std::vector<std::string> staged;
        for (auto& cu : plan.compileUnits) {
            attribute(cu.packageName);
            if (!is_staged(cu)) continue;
            auto obj = escape_ninja_path(cu.object);
            append(std::format("build {} : stage_file {}\n", obj,
                               escape_ninja_path(cu.cachedObject)));
            append("  verify = --verify size\n");
            staged.push_back(obj);
            if (!cu.providesModule.empty() && !cu.cachedBmi.empty()) {
                auto bmi = unit_bmi(cu);
                std::string waitsFor;
                for (auto& imp : cu.imports)
                    if (auto const* p = provider_of(cu, imp); p && after_a_compile(*p))
                        waitsFor += " " + import_bmi(cu, imp);
                append(std::format("build {}{} : stage_file {}{}\n", bmi, with_absolute(bmi),
                                   escape_ninja_path(cu.cachedBmi),
                                   waitsFor.empty() ? "" : " ||" + waitsFor));
                append("  verify = --verify size\n");
                if (waitsFor.empty()) staged.push_back(bmi);
            }
        }
        if (!staged.empty()) {
            // mcpp#405. A restored BMI carries its own imports, and `std` is
            // the one every index package has. When the CONSUMER does not
            // `import std` itself, no compile edge below names
            // `gcm.cache/std.gcm`, so the stage edge emitted above it has zero
            // consumers and ninja never runs it — the restored BMI then reads
            // `std.gcm: No such file or directory` / `Bad import dependency`,
            // an error that points nowhere near the cache.
            //
            // Cache MISS hides it: the dependency compiles locally, which puts
            // the std edge in the graph as a real prerequisite. So the first
            // project to build a package always works and every later one
            // fails, which reads as an upgrade regression.
            //
            // This aggregate is where it belongs: it exists precisely because
            // replacing compile edges with stage edges drops the ordering the
            // compile edges carried (see ORDERING above). The std BMI is that
            // same defect, one edge earlier — it was simply emitted before the
            // loop that fills `staged`.
            if (has_std_artifacts) staged.push_back(escape_ninja_path(std_bmi_dst));
            if (has_std_compat)    staged.push_back(escape_ninja_path(compat_bmi_dst));

            append("\n");
            // One phony aggregates them so each consuming edge names a single
            // prerequisite instead of repeating the whole list (mcpp#274: long
            // ninja lines are how a 50781-character command line blew past
            // cmd.exe's 8191 limit on Windows).
            append("build " + std::string(kStagedCachePhony) + " : phony");
            for (auto& s2 : staged) append(" " + s2);
            append("\n\n");
            stagedOrderOnly = " || " + std::string(kStagedCachePhony);
        }
    }

    // ── A package's generated inputs come before that package's compiles ────
    //
    // mcpp#534. The comment on the action block below used to claim ordering
    // needed no special handling, because "a Source action's outputs ARE the
    // compile edge's inputs". That holds for a generated TRANSLATION UNIT and
    // fails for a generated HEADER, which is never an edge input — it is
    // reached through `-I`, and the depfile that would record it does not
    // exist until a compile has already succeeded. Measured: an action whose
    // only output was a header had a node in the manifest that nothing could
    // reach, so ninja never ran it, and the compile read the zero-byte
    // placeholder `prepare_actions` leaves behind. Five consecutive builds,
    // same result — not a race, never run.
    //
    // PER PACKAGE, not per build. `include_dir` colours only the declaring
    // package's own TUs (docs/30-build-mcpp.md), so a generated header is
    // visible to exactly one package and a build-wide phony would encode a
    // dependency that does not exist. It would also land on the critical path
    // of a build whose wall clock IS its critical path.
    //
    // Same mechanism as the staged-cache phony above, for the same reason
    // (mcpp#274: one word per edge, not a list) — and deliberately the same
    // code path, so a future edge kind cannot pick up one and miss the other.
    //
    // `action_precedes_compilation` and `action_phony_name` are file-scope
    // functions rather than lambdas here, because `check_action_ordering`
    // asks the identical questions after the manifest is written.
    std::map<std::string, std::vector<std::string>> actionOutputsByPackage;
    for (auto const& a : plan.actions) {
        if (!action_precedes_compilation(a)) continue;
        if (a.packageName.empty()) continue;   // nothing to scope it to
        auto& outs = actionOutputsByPackage[a.packageName];
        for (auto const& o : a.outputs) outs.push_back(escape_ninja_path(o));
    }
    // The phony edges themselves are emitted after the action rules, below;
    // ninja resolves the whole manifest before building, so a forward
    // reference here is fine and keeps each block's emission local.
    const auto order_only_for = [&](const CompileUnit& cu) {
        auto it = actionOutputsByPackage.find(cu.packageName);
        if (it == actionOutputsByPackage.end() || it->second.empty())
            return stagedOrderOnly;
        auto phony = action_phony_name(cu.packageName);
        return stagedOrderOnly.empty() ? " || " + phony
                                       : stagedOrderOnly + " " + phony;
    };

    // Order-only suffix for every LINK edge (mcpp#702, design §5.4 P): the
    // phony of every package whose `prepare` action gates the whole plan's
    // link, per `packages_with_prepare_actions` above. `ar` never reads
    // `$ldflags`, so a static archive is not one of the edges this reaches —
    // applied at the link-unit loop below, keyed on `lu.kind`.
    std::string linkOrderOnly;
    for (auto const& pkg : packages_with_prepare_actions(plan))
        linkOrderOnly += " " + action_phony_name(pkg);

    if (dyndep) {
        // ── Phase 1: scan edges (one .ddi per TU). ──────────────────────
        // .ddi is placed beside the object so multi-version mangling can
        // namespace by package without producing two `build` rules with
        // the same `.ddi` output (mcpp#233: plan.cppm switches `cu.object`
        // from the flat `obj/<file>.o` to a path mirroring the source's
        // relative directory under a sanitized-package prefix whenever a
        // basename collides — `.ddi` follows that placement).
        // Skip .c files: they have no `import`s and don't need P1689 scan;
        // running them through cxx_scan would route them through g++ /
        // -fmodules which is exactly what C support is here to avoid.
        std::vector<std::string> ddi_paths;
        ddi_paths.reserve(plan.compileUnits.size());
        std::unordered_map<std::string, std::string> ddiOwner;
        std::unordered_map<std::string, std::string> ddiScope;   // ddi -> its unit's module map
        for (auto& cu : plan.compileUnits) {
            attribute(cu.packageName);
            if (cu.servedFromCache) continue;   // staged, never scanned
            if (is_scan_exempt(cu))
                continue;
            auto ddi = (cu.object.parent_path() / cu.source.filename()).string() + ".ddi";
            ddi_paths.push_back(ddi);
            ddiOwner[ddi] = cu.packageName;
            if (!cu.moduleScope.empty()) ddiScope[ddi] = cu.moduleScope;
            append(std::format("build {} : cxx_scan {}{}\n", escape_ninja_path(ddi),
                               escape_ninja_path(cu.source), order_only_for(cu)));
            // `-o` and `-fdeps-target` are DIFFERENT under the split shape and
            // must not share a variable. The scan writes a throwaway object to
            // `-o`, but the dyndep file has to bind the BMI edge — that is the
            // edge whose inputs are the imported BMIs.
            //
            // Pointing both at the BMI made the SCAN try to create
            // `gcm.cache/<mod>.gcm` before anything had made that directory:
            //   cc1plus: fatal error: opening output file gcm.cache/fx.unit_19.gcm
            // It survived on this repository only because gcm.cache already
            // existed there from an earlier build — a fresh project failed.
            append(std::format("  compile_target = {}\n", escape_ninja_path(cu.object)));
            append(std::format("  deps_target = {}\n",
                               splitBmi && !cu.providesModule.empty()
                                   ? unit_bmi(cu)
                                   : escape_ninja_path(cu.object)));
            if (auto includes = local_include_flags(cu, dial); !includes.empty())
                append(std::format("  local_includes ={}\n", includes));
            if (cu.trackSystemHeaders) append("  mmd = -MD\n");
            if (auto flags = unit_cxx_flags(cu); !flags.empty())
                append(std::format("  unit_cxxflags ={}\n", flags));
            // The scan has the same suffix-recognition problem as the compile:
            // a driver that does not know `.ixx` hands it to the linker and
            // reports success with no .ddi. But unlike the compile rule this
            // one is SHARED with implementation units, so the flag has to be
            // per-edge — telling a plain `.cpp` it is `c++-module` would make
            // Clang scan an implementation unit as an interface.
            //
            // The value is written WITHOUT its leading space and the
            // separator lives in the rule's command string above. Ninja
            // strips leading/trailing whitespace from a variable VALUE, so
            // `-MF $out.dep$unit_lang` concatenated into
            // `-MF foo.ddi.dep-x c++` and g++ then reported `c++` as a
            // missing linker input. Same trap the stage_file `verify`
            // variable documents a few hundred lines up.
            if (mcpp::produces_bmi(cu.kind)
                && !traits.moduleInterfaceLangFlag.empty()) {
                auto lang = traits.moduleInterfaceLangFlag;
                while (!lang.empty() && lang.front() == ' ')
                    lang.remove_prefix(1);
                append(std::format("  unit_lang = {}\n", lang));
            } else if (mcpp::needs_explicit_cxx_language(cu.source)
                       && !traits.moduleImplLangFlag.empty()) {
                // `build.mcpp`: an extension no driver knows (mcpp#797).
                auto lang = traits.moduleImplLangFlag;
                while (!lang.empty() && lang.front() == ' ')
                    lang.remove_prefix(1);
                append(std::format("  unit_lang = {}\n", lang));
            }
        }
        append("\n");

        // ── Phase 2: per-file dyndep (P1 optimization). ────────────────
        // Each .ddi → .dd independently, so modifying one source file only
        // invalidates that file's .dd and its compile edge, not all edges.
        // Map ddi path → dd path for Phase 3 reference.
        std::map<std::string, std::string> ddi_to_dd;
        // Plan-vs-ddi reconciliation (design 2026-07-08 scanner doc §3d):
        // scan_overrides units ALWAYS carry their planned (provides, imports)
        // on the dyndep edge — the compiler's own P1689 scan audits the
        // author's assertion, per TU, failing the edge on divergence.
        // MCPP_VERIFY_MODGRAPH=1 (read at generation time) extends the
        // check to every module unit.
        const bool verifyAll = [] {
            return mcpp::invocation::get("MCPP_VERIFY_MODGRAPH") == "1";
        }();
        std::map<std::string, std::string> ddi_expect;
        for (auto& cu : plan.compileUnits) {
            if (cu.servedFromCache) continue;
            if (is_scan_exempt(cu)) continue;
            if (!cu.scanOverridden && !verifyAll) continue;
            auto ddi = (cu.object.parent_path() / cu.source.filename()).string() + ".ddi";
            std::string exp;
            if (!cu.providesModule.empty())
                exp += std::format("--expect-provides {}", cu.providesModule);
            if (!cu.imports.empty()) {
                std::string csv;
                for (auto& m : cu.imports) {
                    if (!csv.empty()) csv += ",";
                    csv += m;
                }
                if (!exp.empty()) exp += " ";
                exp += std::format("--expect-imports {}", csv);
            }
            if (exp.empty()) exp = "--expect-none";
            ddi_expect[ddi] = std::move(exp);
        }
        // Which units get the split shape. Computed ONCE and consulted from
        // both loops below: the dyndep record and the edge it augments have to
        // agree on the target, and when they disagree ninja blames the edge
        // ("'…pcm' not mentioned in its dyndep file") rather than the record.
        std::set<std::string> two_phase_ddi;
        if (twoPhase) {
            for (auto& cu : plan.compileUnits) {
                if (cu.servedFromCache) continue;
                if (is_scan_exempt(cu)) continue;
                if (cu.providesModule.empty()) continue;
                if (!cu.uses_module_rule()) continue;
                two_phase_ddi.insert(
                    (cu.object.parent_path() / cu.source.filename()).string() + ".ddi");
            }
        }
        for (auto& ddi : ddi_paths) {
            attribute(ddiOwner[ddi]);
            auto dd = ddi + ".dd";   // e.g. obj/cli.cppm.ddi.dd
            ddi_to_dd[ddi] = dd;
            append(std::format("build {} : cxx_dyndep {}\n", dd, ddi));
            if (two_phase_ddi.contains(ddi))
                append("  bind = --split-module\n");
            if (auto at = ddiScope.find(ddi); at != ddiScope.end())
                if (auto sc = plan.moduleScopes.find(at->second); sc != plan.moduleScopes.end())
                    append(std::format("  module_map = $ --module-map {}\n",
                                       escape_ninja_path(sc->second.mapFile)));
            if (auto it = ddi_expect.find(ddi); it != ddi_expect.end())
                append(std::format("  expect = {}\n", it->second));
        }
        append("\n");

        // THE SCAN PASS'S GOAL (build wall-time plan, W2): the dyndep file of
        // every unit whose scan waits on no action. A scan waits on its
        // package's actions that precede compilation (`order_only_for`), and
        // a pass over those scans would hold every compile behind the longest
        // such action; they stay in the main pass.
        {
            std::string goal;
            for (auto& ddi : ddi_paths) {
                auto it = actionOutputsByPackage.find(ddiOwner[ddi]);
                if (it != actionOutputsByPackage.end() && !it->second.empty()) continue;
                goal += " " + ddi + ".dd";
            }
            if (!goal.empty())
                append(std::format("build {} : phony{}\n\n", kScannedGoal, goal));
        }

        // ── Phase 3: compile edges with per-file dyndep. ────────────────
        // Each compile edge references its OWN .dd file instead of a global one.
        // P2: module compile edges get a $bmi_out variable for BMI preservation.
        for (auto& cu : plan.compileUnits) {
            attribute(cu.packageName);
            if (cu.servedFromCache) continue;   // a stage_file edge owns these outputs
            std::string rule = pick_rule(cu);

            if (splitBmi && !cu.providesModule.empty() &&
                cu.uses_module_rule()) {
                const auto bmi  = unit_bmi(cu);
                const auto obj  = escape_ninja_path(cu.object);
                const auto slot = obj + ".sched";
                const auto ddi  = (cu.object.parent_path() / cu.source.filename())
                                      .string() + ".ddi";
                auto it = ddi_to_dd.find(ddi);
                if (it != ddi_to_dd.end()) {
                    std::string e = std::format("build {}{} : cxx_module_bmi {} | {}",
                                                bmi, with_absolute(bmi), escape_ninja_path(cu.source),
                                                it->second);
                    e += order_only_for(cu);
                    e += "\n  dyndep = " + it->second + "\n";
                    e += "  bmi_out = " + bmi + "\n";
                    e += "  obj_out = " + obj + "\n";
                    e += "  slot = " + slot + "\n";
                    e += "  scan_dep = " + escape_ninja_path(ddi) + ".dep\n";
                    e += "  sched_sem = $sched_dir\n";
                    if (auto inc = local_include_flags(cu, dial); !inc.empty())
                        e += "  local_includes =" + inc + "\n";
                    if (cu.trackSystemHeaders) e += "  mmd = -MD\n";
                    if (auto fl = unit_cxx_flags(cu); !fl.empty())
                        e += "  unit_cxxflags =" + fl + "\n";
                    append(std::move(e));
                    // The join. THE SOURCE IS AN INPUT, and the BMI is only an
                    // implicit one — the reverse of what this was.
                    //
                    // WITH THE BMI AS THE ONLY INPUT THIS EDGE GETS CLEANED
                    // BY THE VERY OPTIMISATION IT IS PART OF. The BMI edge sets
                    // `restat = 1`, and when the new BMI turns out equivalent
                    // `settle_bmi` puts the previous file back so its mtime does
                    // not advance — that is what stops the cascade to importers,
                    // and it is correct. But ninja's restat then cleans every
                    // edge whose only reason to be dirty was that output, and
                    // this edge was one: it was skipped, and the LINK with it.
                    //
                    // The unit's own object is a different question from the
                    // cascade. Editing a function body does not change a GCC
                    // BMI — bodies are not in it — so importers genuinely need
                    // no rebuild, while THIS unit's object genuinely does.
                    //
                    // Measured on a two-module repro (`export int leaf_value()
                    // { return 1; }` → `42`): the rebuild reported success in
                    // 0.02s having run 3 of 8 edges, and the binary still
                    // printed 1. No link error, no diagnostic — the detached
                    // compiler wrote the correct object a fifth of a second
                    // later, after ninja had already decided not to link it.
                    // On the generated fixture the same defect surfaces instead
                    // as `undefined reference to unit_19_value@fx.unit_19()`,
                    // which is the same skip in the case where the symbol did
                    // not exist beforehand.
                    //
                    // With the source as an input the edge has a reason to be
                    // dirty that restat cannot clean away, and the BMI stays as
                    // an implicit input so ninja still orders this after phase 1
                    // — `bmi-await` must not run before a compiler was started.
                    append(std::format("build {} : cxx_module_obj {} | {}\n  slot = {}\n",
                                       obj, escape_ninja_path(cu.source), bmi, slot));
                    continue;
                }
                // No dyndep file for this unit: fall through to the single-edge
                // shape rather than emitting a BMI edge nothing can order.
            }

            if (twoPhase && !cu.providesModule.empty() &&
                cu.uses_module_rule()) {
                const auto bmi = unit_bmi(cu);
                const auto obj = escape_ninja_path(cu.object);
                const auto ddi = (cu.object.parent_path() / cu.source.filename())
                                     .string() + ".ddi";
                auto it = ddi_to_dd.find(ddi);
                if (it != ddi_to_dd.end()) {
                    // Both edges read the same source and so need the same
                    // imported BMIs; `--split-module` made the .dd carry a
                    // record for each. They are otherwise INDEPENDENT — the
                    // object edge does not wait for the BMI edge, which is what
                    // lets codegen drift behind the front of the graph.
                    auto edge = [&](std::string_view rule, const std::string& out) {
                        std::string e = std::format("build {} : {} {} | {}",
                                                    out, rule,
                                                    escape_ninja_path(cu.source),
                                                    it->second);
                        e += order_only_for(cu);
                        e += "\n  dyndep = " + it->second + "\n";
                        if (auto inc = local_include_flags(cu, dial); !inc.empty())
                            e += "  local_includes =" + inc + "\n";
                        if (cu.trackSystemHeaders) e += "  mmd = -MD\n";
                        if (auto fl = unit_cxx_flags(cu); !fl.empty())
                            e += "  unit_cxxflags =" + fl + "\n";
                        append(std::move(e));
                    };
                    edge("cxx_precompile",    bmi + with_absolute(bmi));
                    edge("cxx_module_object", obj);
                    continue;
                }
            }

            std::string out_line = "build " + escape_ninja_path(cu.object);
            if (!cu.providesModule.empty()) {
                out_line += " | " + unit_bmi(cu) + also_absolute(unit_bmi(cu));
            }
            out_line += std::format(" : {} {}", rule, escape_ninja_path(cu.source));
            if (!is_scan_exempt(cu)) {
                auto ddi = (cu.object.parent_path() / cu.source.filename()).string() + ".ddi";
                auto it = ddi_to_dd.find(ddi);
                if (it != ddi_to_dd.end()) {
                    out_line += " | " + it->second;
                    out_line += order_only_for(cu);
                    out_line += "\n  dyndep = " + it->second;
                    // P2: set bmi_out for the copy_if_different logic in cxx_module.
                    if (!cu.providesModule.empty()) {
                        out_line += "\n  bmi_out = " + unit_bmi(cu);
                    }
                    out_line += "\n";
                    if (rule == "cxx_module") out_line += module_edge_vars(cu);
                } else {
                    out_line += order_only_for(cu) + "\n";
                }
            } else {
                out_line += order_only_for(cu) + "\n";
            }
            if (auto includes = local_include_flags(cu, dial); !includes.empty())
                out_line += "  local_includes =" + includes + "\n";
            if (cu.trackSystemHeaders) out_line += "  mmd = -MD\n";
            if (is_gas_source(cu) || is_nasm_source(cu)) {
                if (auto flags = join_compile_flags(unit_asm_flags(cu)); !flags.empty())
                    out_line += "  unit_asmflags =" + flags + "\n";
            } else if (is_c_source(cu)) {
                if (auto flags = unit_c_flags(cu); !flags.empty())
                    out_line += "  unit_cflags =" + flags + "\n";
            } else {
                if (auto flags = unit_cxx_flags(cu); !flags.empty())
                    out_line += "  unit_cxxflags =" + flags + "\n";
            }
            append(std::move(out_line));
        }
        append("\n");
    } else {
        // ── Static-deps mode (M3.2 and earlier). ────────────────────────
        for (auto& cu : plan.compileUnits) {
            attribute(cu.packageName);
            if (cu.servedFromCache) continue;   // a stage_file edge owns these outputs
            std::string rule = pick_rule(cu);

            std::string implicit;
            // C/asm files don't `import` modules; skip BMI implicit inputs.
            if (!is_scan_exempt(cu)) {
                for (auto& imp : cu.imports) {
                    if (imp == "std") {
                        if (has_std_artifacts)
                            implicit += " " + escape_ninja_path(std_bmi_dst);
                        continue;
                    }
                    if (imp == "std.compat") {
                        if (has_std_compat)
                            implicit += " " + escape_ninja_path(compat_bmi_dst);
                        else if (has_std_artifacts)
                            implicit += " " + escape_ninja_path(std_bmi_dst);
                        continue;
                    }
                    implicit += " " + import_bmi(cu, imp);
                }
            }

            std::string out_line = "build " + escape_ninja_path(cu.object);
            if (!cu.providesModule.empty()) {
                // Use implicit output (|) so $out only contains the .o file.
                // GCC writes BMI implicitly; Clang uses -fmodule-output=$bmi_out.
                out_line += " | " + unit_bmi(cu) + also_absolute(unit_bmi(cu));
            }
            out_line += std::format(" : {} {}", rule, escape_ninja_path(cu.source));
            if (!implicit.empty())
                out_line += " |" + implicit;
            out_line += order_only_for(cu);
            out_line += "\n";
            if (auto includes = local_include_flags(cu, dial); !includes.empty())
                out_line += "  local_includes =" + includes + "\n";
            if (cu.trackSystemHeaders) out_line += "  mmd = -MD\n";
            if (is_gas_source(cu) || is_nasm_source(cu)) {
                if (auto flags = join_compile_flags(unit_asm_flags(cu)); !flags.empty())
                    out_line += "  unit_asmflags =" + flags + "\n";
            } else if (is_c_source(cu)) {
                if (auto flags = unit_c_flags(cu); !flags.empty())
                    out_line += "  unit_cflags =" + flags + "\n";
            } else {
                if (auto flags = unit_cxx_flags(cu); !flags.empty())
                    out_line += "  unit_cxxflags =" + flags + "\n";
            }
            // Clang needs $bmi_out to emit -fmodule-output=$bmi_out
            if (!cu.providesModule.empty()) {
                out_line += "  bmi_out = " + unit_bmi(cu) + "\n";
            }
            if (rule == "cxx_module") out_line += module_edge_vars(cu);
            append(std::move(out_line));
        }
        append("\n");
    }

    // Windows resource units (mcpp#365). One edge per .rc; the output is
    // already in the consuming link unit's `objects`, so ninja sequences the
    // compile before the link with no help from us — and, unlike the `.res`
    // path smuggled through ldflags that this replaces, editing the icon or the
    // script now actually reaches the linker.
    for (auto const& ru : plan.resourceUnits) {
        attribute(ru.package);
        std::string implicit;
        for (auto const& in : ru.implicitInputs)
            implicit += " " + escape_ninja_path(in);
        append(std::format("build {} : rc_object {}{}\n",
            escape_ninja_path(ru.output),
            escape_ninja_path(ru.source),
            implicit.empty() ? std::string{} : " |" + implicit));
        if (!ru.flags.empty() && ru.flags != plan.rcFlags) {
            std::string rcf;
            for (auto const& f : ru.flags) { rcf += ' '; rcf += shell_quote_arg(f); }
            append(std::format("  rcflags ={}\n", rcf));
        }
    }
    if (!plan.resourceUnits.empty()) append("\n");

    // #622 A5: on `wasm32-emscripten` the link command is a single emcc
    // invocation that writes the named output (`<name>.js`, this plan's
    // artifact naming — see triple.cppm) AND, unless `-sSINGLE_FILE=1`,
    // `<name>.wasm` beside it in one run: a companion of the row (N33).

    // Each link unit's explicit inputs as its edge spells them, by its
    // build-dir-relative output: the object lists of design 2026-11-19 §8.2.
    std::map<std::string, std::vector<std::filesystem::path>> linkInsByOutput;
    // Link units
    for (auto& lu : plan.linkUnits) {
        attribute(lu.package);
        // A member's unit reads its link group's flags (§15); every other
        // unit reads the plan's.
        const auto& uflags = lu.linkGroup >= 0
            ? groupFlags[static_cast<std::size_t>(lu.linkGroup)] : flags;
        std::string ins;
        // The explicit inputs as the edge spells them, in link order: what
        // `${mcpp.objects:<name>}` lists (design 2026-11-19 §8.2).
        std::vector<std::filesystem::path> linkIns;
        auto add_in = [&](const std::filesystem::path& p) {
            ins += " " + escape_ninja_path(p);
            linkIns.push_back(p);
        };
        // FIRST, before every other object. Mach-O runs __init_offsets in
        // LINK order and has no priority-ordered init section, so "runs
        // before the user's global constructors" is spelled "is the first
        // input" — nothing else about this edge achieves it (#336).
        // ... and only into a unit that HOLDS a C++ runtime. The shim calls
        // libc++'s `ios_base::Init` constructor, so a unit linked without the
        // C++ runtime (a C-only shared library, whose line carries neither the
        // C++ driver nor libc++.a) has nothing to resolve it against: measured
        // on macos-15, `ld64.lld: error: undefined symbol:
        // std::__1::ios_base::Init::Init()` from this object, in a build whose
        // program is C++ and whose dependency's shared library is C (#646 F1's
        // fixture). The predicate is the one the link line itself uses.
        if (need_ios_init_shim && lu.kind != LinkUnit::StaticLibrary
            && unit_needs_cxx_runtime(lu))
            add_in(ios_init_obj);
        for (auto& o : lu.objects) {
            add_in(o);
        }
        // The platform's link inputs, in every executable and shared library
        // this plan links; with seal steps, the artifact is written beneath
        // obj/ and published by its own edge (above). Not beside the name:
        // what bin/ holds is what was published, and an unsealed file is not.
        const bool platformUnit = lu.kind != LinkUnit::StaticLibrary;
        if (platformUnit)
            for (auto const& in : platformInputs) add_in(in);
        const bool sealUnit = platformSeal && lu.kind != LinkUnit::StaticLibrary;
        const auto unsealed = link_edge_output(plan, lu);

        // mcpp#426. `separateLinker` (link.exe) takes no driver at all, so the
        // question does not arise there and the msvc rules are untouched.
        const bool cxxUnit = separateLinker || unit_needs_cxx_runtime(lu);
        // Both std objects are C++ translation units, so a unit that takes
        // either of them IS a C++ unit — asserted rather than assumed, because
        // the two predicates are computed independently.
        const bool takesStd = cxxUnit && has_std_artifacts && unit_needs_std(lu);
        // `std.compat.o` had no `unit_needs_std` narrowing at all: mcpp#416
        // fixed `std.o` and left its neighbour unconditional, which put a C++
        // TU's global initialiser into every link unit whose toolchain merely
        // HAD a prebuilt std.compat. Same predicate, same reason.
        const bool takesCompat = cxxUnit && has_std_compat && unit_needs_std(lu);

        std::string rule;
        switch (lu.kind) {
            case LinkUnit::Binary:
            case LinkUnit::TestBinary:
                if (takesStd)    add_in(std_o_dst);
                if (takesCompat) add_in(compat_o_dst);
                rule = cxxUnit ? "cxx_link" : "c_link";
                break;
            case LinkUnit::StaticLibrary:
                rule = "cxx_archive";   // `ar`: no driver, no runtime
                break;
            case LinkUnit::SharedLibrary:
                if (takesStd)    add_in(std_o_dst);
                if (takesCompat) add_in(compat_o_dst);
                rule = cxxUnit ? "cxx_shared" : "c_shared";
                break;
        }
        linkInsByOutput[lu.output.generic_string()] = linkIns;
        std::string implicit;
        for (auto& input : lu.implicitInputs) {
            implicit += " " + escape_ninja_path(input);
        }
        if (lu.kind != LinkUnit::StaticLibrary)
            for (auto const& input : uflags.ldFileInputs)
                implicit += " " + escape_ninja_path(input);
        // Windows runtime-DLL deployment: an executable takes an ORDER-ONLY
        // dependency on each staged dep DLL (bin/<dll>), so ninja copies them
        // beside the .exe whenever the .exe is built. Order-only rather than
        // implicit, because the linker never reads a deployed DLL: it links
        // the import library. As an implicit input, a DLL that changed, or a
        // deploy entry that a later plan added (a runtime search directory an
        // action populated after the first plan), relinked a program whose
        // link inputs had not changed. Empty on RPATH platforms (no *.dll
        // deps), so other targets are unaffected.
        //
        // A workspace plan places no deploy set of its own (its root has no
        // program; see `placedFiles`), and the group of a program shipped
        // through `artifacts` places none either, so such a program waits for
        // none: it is placed in the members' product directories with their
        // deploy sets.
        std::string orderOnly;
        if (lu.kind == LinkUnit::Binary || lu.kind == LinkUnit::TestBinary) {
            const bool placesDeploy = lu.linkGroup >= 0
                ? !plan.linkGroups[static_cast<std::size_t>(lu.linkGroup)].linkOnly
                : !plan.manifest.package.virtualRoot;
            if (placesDeploy)
                for (auto const& d : uflags.runtimeDeploy)
                    orderOnly += " " + escape_ninja_path(d.dest);
            if (lu.linkGroup >= 0)
                for (auto const& pl : plan.linkGroups[static_cast<std::size_t>(lu.linkGroup)].placements)
                    orderOnly += " " + escape_ninja_path(pl.dest);
        }

        // The import library is a SECOND output of this edge, declared as an
        // implicit output (`build dll | implib : …`). Not a separate edge: one
        // command writes both, and a second edge claiming to produce the implib
        // would run the link twice and race with itself. Not undeclared either —
        // the consumer links it, so without a producer ninja stops with "no
        // known rule to make it" naming a file this very command writes.
        std::string implicitOut;
        if (!lu.importLibrary.empty())
            implicitOut = " | " + escape_ninja_path(lu.importLibrary);
        // THE ROW'S COMPANIONS ARE NOT DECLARED OUTPUTS (design 2026-11-15
        // N33): the `.wasm` Emscripten writes beside the launcher is absent
        // under `-sSINGLE_FILE=1`, and a declared output the link did not
        // write failed a clean pack and relinked every time. The link edge
        // removes them first (`link-output --companions`), so a companion
        // present after the link is this link's.
        // The link map, DECLARED rather than merely written. It is produced by
        // a flag on the link command, so it cannot be its own edge — a second
        // edge claiming to produce it would run the link twice. Declaring it
        // as an implicit output is what makes ninja regenerate a deleted map
        // and clean it with everything else; without the declaration it exists
        // only as a side effect that nothing tracks.
        if (!fsObjcopy.empty()
            && (lu.kind == LinkUnit::Binary || lu.kind == LinkUnit::TestBinary)) {
            auto map = lu.output; map += ".map";
            implicitOut += (implicitOut.empty() ? " | " : " ")
                         + escape_ninja_path(map);
        }

        // The `.def` edge, emitted BEFORE the link that consumes it.
        //
        // Its inputs are this unit's objects — the same list the link gets — so
        // the exported surface is a function of what was compiled and cannot
        // drift from it. It is an ordinary explicit input to the link rather
        // than an implicit one: the linker reads it, so ninja should rebuild the
        // DLL when it changes.
        //
        // `exports` narrows the discovered symbols on this edge: the patterns
        // are written beside the objects and are an input of the edge, so a
        // changed list regenerates the `.def`. `--required` when a link unit
        // of this plan consumes the import library, which an empty export
        // surface does not produce.
        if (!lu.defFile.empty()) {
            std::string defIns;
            for (auto const& o : lu.objects) defIns += " " + escape_ninja_path(o);
            std::string coffArgs;
            std::string defImplicit;
            if (mcpp::toolchain::is_clang(plan.toolchain)) {
                const auto& compiler = plan.toolchain.binaryPath;
                const auto nm = compiler.parent_path()
                    / ((mcpplibs::os::host() == mcpplibs::os::platform::windows) ? "llvm-nm.exe" : "llvm-nm");
                auto cxxArg = mcpp::modgraph::try_narrow(compiler);
                auto nmArg = mcpp::modgraph::try_narrow(nm);
                if (!cxxArg || !nmArg)
                    throw std::runtime_error("the selected LLVM tools have no UTF-8 spelling");
                coffArgs += " --llvm-cxx " + ninja_command_word(*cxxArg)
                    + " --llvm-nm " + ninja_command_word(*nmArg)
                    + " --llvm-target " + ninja_command_word(plan.toolchain.targetTriple);
            }
            if (!lu.exportPatterns.empty()) {
                const auto rel = std::filesystem::path("obj") / (lu.targetName + ".exports.gen");
                std::error_code mkec;
                std::filesystem::create_directories((plan.outputDir / rel).parent_path(), mkec);
                write_file(plan.outputDir / rel, exports_file_contents(lu, "windows"));
                coffArgs += " --exports-file " + ninja_command_word(rel.generic_string());
                defImplicit = " | " + escape_ninja_path(rel);
            }
            const bool consumed = std::ranges::any_of(plan.linkUnits, [&](const LinkUnit& other) {
                return &other != &lu && std::ranges::contains(other.implicitInputs, lu.importLibrary);
            });
            if (consumed) coffArgs += " --required";
            append(std::format("build {} : coff_def{}{}\n",
                               escape_ninja_path(lu.defFile), defIns, defImplicit));
            append(std::format("  def_name = {}\n",
                               lu.output.filename().string()));
            if (!coffArgs.empty()) append("  coff_args =" + coffArgs + "\n");
            append("\n");
        }

        if (!lu.defFile.empty()) implicit += " " + escape_ninja_path(lu.defFile);

        // `ar` (StaticLibrary) never reads `$ldflags`, so it never reads a
        // `runtime_search_dir` either — see `linkOrderOnly`, above. The
        // deployed DLLs (`orderOnly`) and the `prepare` phonies share the one
        // order-only list of the edge.
        if (lu.kind != LinkUnit::StaticLibrary) orderOnly += linkOrderOnly;
        std::string out_line = std::format("build {}{} : {}{}{}{}\n",
            escape_ninja_path(link_edge_output(plan, lu)), implicitOut, rule, ins,
            implicit.empty() ? std::string{} : " |" + implicit,
            orderOnly.empty() ? std::string{} : " ||" + orderOnly);
        if (auto flag = shared_soname_flag(lu, plan); !flag.empty())
            out_line += "  soname_flag = " + flag + "\n";
        if (auto flag = shared_soname_default(lu, plan); !flag.empty())
            out_line += "  soname_default = " + flag + "\n";
        // The export set, written beside the artifact and named on the link.
        //
        // Folded into `soname_flag` rather than given a rule variable of its
        // own: both are "a property of THIS shared library's link", the rule
        // already interpolates that variable in the right place, and a second
        // one would have to be added to every link rule that mentions the
        // first -- the "same decision in N places" shape this repository keeps
        // paying for.
        if (lu.kind == LinkUnit::SharedLibrary && !lu.exportPatterns.empty()) {
            const auto tr = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple);
            const std::string os = tr ? tr->os
                : ((mcpplibs::os::host() == mcpplibs::os::platform::macos)   ? "macos"
                 : (mcpplibs::os::host() == mcpplibs::os::platform::windows) ? "windows" : "linux");
            const auto file = plan.outputDir / "obj"
                            / (lu.targetName + ".exports.gen");
            std::error_code mkec;
            std::filesystem::create_directories(file.parent_path(), mkec);
            write_file(file, exports_file_contents(lu, os));
            if (auto ef = exports_flag(lu, os, file); !ef.empty()) {
                if (out_line.find("  soname_flag = ") == std::string::npos)
                    out_line += "  soname_flag = " + ef + "\n";
                else
                    out_line.insert(out_line.rfind('\n'), " " + ef);
            }
        }
        // Where the linker is told to write it. A rule-level `$out.lib` would
        // spell the msvc case `foo.dll.lib`, i.e. a name nothing else in mcpp
        // agrees with — the name belongs to plan.cppm's import_library_for, and
        // this is how it gets to the command. The SPELLING belongs to the
        // dialect table, same as `archiveRemoveArg`.
        const bool sepLinker =
            dial.linkStyle == mcpp::toolchain::CommandDialect::LinkStyle::SeparateLinker;
        if (!lu.importLibrary.empty()) {
            out_line += "  implib_flag = " + pe_link_flag(
                plan, sepLinker, "/IMPLIB:", "-Wl,--out-implib,",
                escape_ninja_path(lu.importLibrary)) + "\n";
        }
        if (!lu.defFile.empty()) {
            // `/DEF:` on both sides: it is a link.exe/lld-link flag, and the
            // only targets that reach here are MSVC-ABI ones (MinGW auto-exports
            // and gets no def edge at all).
            out_line += "  def_flag = " + pe_link_flag(
                plan, sepLinker, "/DEF:", "/DEF:",
                escape_ninja_path(lu.defFile)) + "\n";
        }
        {
            // Per-unit C++ runtime link, by ROLE. The kind→role map is the
            // only place that knows a TestBinary runs on the build machine
            // while everything else leaves it; which flags that implies is
            // the contract table's business, not this emitter's (#336 —
            // before, this switch WAS the policy, and `static_stdlib = false`
            // could not reach the test side of it).
            //
            // The slots and their ORDER belong to `link_line::UnitTail` — see
            // that module for why each one is where it is. This emitter says
            // WHAT goes in each slot and never WHERE it lands; deciding that
            // here by hand is exactly how the SubOS farm ended up ahead of
            // `$ORIGIN` in DT_RPATH and an artifact loaded a different build
            // of libX11 than it was linked against.
            mcpp::build::link_line::UnitTail tail;
            tail.dependencies = join_link_flags(lu.linkFlags);
            // #618: this executable's own subsystem and entry. Rendered here
            // rather than carried in `linkFlags`, because the spelling depends
            // on `sepLinker`, which only this emitter knows.
            if (lu.kind == LinkUnit::Binary)
                tail.dependencies += join_link_flags(windows_executable_link_flags(
                    plan, sepLinker, lu.windowsSubsystem, lu.windowsEntry));
            // Design 2026-10-26 §24.4 item 9: the image's entry symbol, which
            // the plan admits only on a freestanding target (an ELF row).
            if (!lu.start.empty())
                tail.dependencies += join_link_flags(
                    start_link_flags(lu.start, !flags.ldDriver.empty()));
            // mcpp#426: a link unit with no C++ in it takes only the part of
            // the contract that is not a statement about the C++ runtime.
            // Swapping the driver is not sufficient by itself — this slot names
            // `libc++.a` by path on macOS and `-static-libstdc++` on MinGW.
            tail.cxxRuntime   = cxxUnit
                ? uflags.ldStdlibFor(role_of(lu.kind))
                : uflags.ldStdlibCFor(role_of(lu.kind));
            // The island's runtime, after the build's own (design 2026-10-26
            // §6.3, condition 3). An archive never reads this tail.
            if (lu.kind != LinkUnit::StaticLibrary) tail.foreignCxxRuntime = uflags.ldForeignRuntime;
            // An archive has no run-time search path of its own: `ar` never
            // reads `$unit_ldflags`, so rpath flags there would be dead bytes
            // in every graph that builds a static library.
            if (lu.kind != LinkUnit::StaticLibrary) {
                tail.runtimeProviders = uflags.ldRuntimeProviders;
                tail.runtimeFallback  = uflags.ldRuntimeFallback;
            }
            // NOT ON A DIRECT LINK. The tag selects between `DT_RPATH`
            // and `DT_RUNPATH`, entries of a dynamic section; an image with no
            // loader has neither, and `ld.lld` rejects the flag's `-Wl,` form
            // outright.
            if (flags.ldDriver.empty()) tail.loaderTag = lu.loaderTagFlag;
            // The link map — per unit, because it is named after the artifact.
            if (!fsObjcopy.empty()
                && (lu.kind == LinkUnit::Binary || lu.kind == LinkUnit::TestBinary)) {
                // `-Map=` OR `-Wl,-Map=`, DECIDED BY WHO IS BEING SPOKEN TO.
                // With `ldDriver` set the link is `ld.lld` itself, and `-Wl,`
                // is a driver's way of saying "pass this on" — handed to the
                // linker it is an unknown option, on the one target where the
                // map matters most.
                auto esc = [](const std::filesystem::path& q) {
                    return escape_ninja_path(q);
                };
                tail.dependencies += flags.ldDriver.empty()
                    ? mcpp::freestanding::map_flag(lu.output, esc)
                    : mcpp::freestanding::map_flag_direct(lu.output, esc);
            }
            if (auto unit = tail.render(); !unit.empty())
                out_line += "  unit_ldflags =" + unit + "\n";
        }
        // The group's link line, in place of the plan's (§15).
        if (lu.linkGroup >= 0 && lu.kind != LinkUnit::StaticLibrary) {
            out_line += "  ldflags =" + uflags.ld + "\n";
            out_line += "  c_ldflags =" + uflags.ldC + "\n";
        }
        append(std::move(out_line));

        // The sealed artifact: every step of the platform's seal run on it,
        // the shared artifacts it needs named to each, then published (§4.6).
        if (sealUnit) {
            std::string with, withInputs;
            auto add_needed = [&](const std::filesystem::path& p) {
                if (!sharedOutputs.contains(p)) return;
                with += " " + ninja_command_word(p.generic_string());
                withInputs += " " + escape_ninja_path(p);
            };
            for (auto const& o : lu.objects) add_needed(o);
            for (auto const& o : lu.implicitInputs) add_needed(o);
            append(std::format("build {} : platform_seal {}{}\n",
                               escape_ninja_path(lu.output), escape_ninja_path(unsealed),
                               withInputs.empty() ? std::string{} : " |" + withInputs));
            if (!with.empty()) append("  seal_with =" + with + "\n");
            append("\n");
        }

        // ── Freestanding artifact set ──────────────────────────────────────
        //
        // `.bin` is a real edge on the `.elf`, so ninja rebuilds it when the
        // image changes and never when it does not. `.map` is declared as an
        // implicit output of the link edge above — see the note there.
        if (!fsObjcopy.empty()
            && (lu.kind == LinkUnit::Binary || lu.kind == LinkUnit::TestBinary)) {
            const auto elf = escape_ninja_path(lu.output);
            append("build " + elf + ".bin: objcopy_bin " + elf + "\n");
            append("default " + elf + ".bin\n\n");
        }

        // The placement edge (see `place_dlls` above), after the link it reads.
        //
        // The stamps of the graph's `prepare` actions are implicit inputs.
        // A `prepare` command rewrites files ninja does not know as outputs,
        // so a DLL it replaces in a runtime search directory is newer than
        // the depfile's record only after ninja has already decided what is
        // dirty; without the stamps, the new DLL would be placed one build
        // late. With them, the edge runs again in the build that ran the
        // action, after it.
        if (placeRuntimeDlls
            && (lu.kind == LinkUnit::Binary || lu.kind == LinkUnit::TestBinary)) {
            const auto exe = escape_ninja_path(lu.output);
            std::string prepareStamps;
            for (auto const& a : plan.actions)
                if (a.role == mcpp::manifest::BuildAction::Role::Prepare)
                    for (auto const& o : a.outputs)
                        prepareStamps += " " + escape_ninja_path(o);
            append("build " + exe + ".dlls: place_dlls " + exe
                   + (prepareStamps.empty() ? std::string{} : " |" + prepareStamps)
                   + "\n");
            append("default " + exe + ".dlls\n\n");
        }

        for (auto const& alias : lu.runtimeAliases) {
            append(std::format("build {} : runtime_alias {}\n",
                escape_ninja_path(alias),
                escape_ninja_path(lu.output)));
        }
    }
    append("\n");

    // Windows runtime-DLL deployment: one copy edge per staged dep DLL. Emitted
    // once (deduped by dest in BuildPlan), reusing the generic stage_file rule
    // — which also means a DLL still loaded by a running program from a
    // previous `mcpp run` gets the skip-if-equivalent treatment instead of a
    // hard "cannot copy" failure.
    // Inert on RPATH platforms where the merged deploy list is empty.
    //
    // SPEC-007 R4.2 (#723): a destination with more than one source (two
    // packages of this graph each generated the same file) becomes ONE edge
    // with every source as an input, not one edge per source. `mcpp stage`
    // is where they are checked against each other's bytes — planning cannot,
    // because a generated source may not exist yet. A destination with
    // exactly one source (every project before this feature, and most
    // packages after it) emits the exact same line as always: the loop below
    // reduces to the one-word case with no change in spelling.
    attribute("");
    if (placedFiles.size() >= 2) {
        // #734 E4: one edge for the whole list. One entry keeps the per-file
        // edge below, byte for byte.
        std::string outs, ins, list;
        for (auto const& d : placedFiles) {
            outs += " " + escape_ninja_path(d.dest);
            for (auto const& s : d.sources) {
                ins += " " + escape_ninja_path(s);
                list += std::format("{}\t{}\n", s.generic_string(), d.dest.generic_string());
            }
        }
        append(std::format("build{} : stage_list{} | $placements_list\n  count = {}\n",
                           outs, ins, placedFiles.size()));
        if (placements) *placements = std::move(list);
    } else {
        for (auto const& d : placedFiles) {
            std::string ins;
            for (auto const& s : d.sources) ins += " " + escape_ninja_path(s);
            append(std::format("build {} : stage_file{}\n",
                escape_ninja_path(d.dest), ins));
        }
    }
    if (!placedFiles.empty())
        append("\n");

    // ── Declared build-graph nodes (`mcpp:action=`) ─────────────────────────
    //
    // One rule + one edge per action. Ordering comes from two sources, and
    // which one applies is a property of the ROLE:
    //
    //   Object    its outputs ARE the link edge's inputs
    //   Artifact  its inputs ARE the link edge's outputs
    //             — for these two, ninja's own file dependencies sequence
    //               everything, and nothing else is needed.
    //
    //   Source    its outputs MAY be compile-edge inputs, and may equally be
    //   Check     headers, which are never edge inputs at all
    //             — for these, the declaring package's compile edges take the
    //               action phony as an order-only prerequisite (see
    //               `order_only_for`, far above).
    //
    // THIS COMMENT USED TO CLAIM THE FIRST ROW FOR ALL FOUR. "A Source
    // action's outputs ARE the compile edge's inputs" is true of a generated
    // `.cpp` and false of a generated `.h`: `adoptActionOutputs` deliberately
    // does not adopt a non-TU into the compile set, so nothing consumed the
    // header, nothing defaulted it, and the node sat in the manifest
    // unreachable. mcpp#534 was filed as an intermittent race; it was not one.
    // The action never ran at all, and what the compiler read was the
    // zero-byte placeholder `prepare_actions` writes.
    //
    // The reason this is a graph node rather than a phase is unchanged: a post
    // hook would have to re-derive the ordering by hand and would still lose
    // incrementality.
    std::string actionDefaults;
    for (std::size_t i = 0; i < plan.actions.size(); ++i) {
        attribute(plan.actions[i].packageName);
        auto const& a = plan.actions[i];
        std::string cmd;
        for (auto const& tok : a.command) {
            if (!cmd.empty()) cmd += ' ';
            // BOTH escapes, in the order the rest of this file uses
            // (include_dir_token does the same): ninja first, shell second.
            // Shell-quoting alone is not enough — a literal `$` in a token
            // (a path containing one, or an argument like `-Wl,-rpath,$ORIGIN`)
            // is a VARIABLE REFERENCE to ninja, and quoting does not stop
            // ninja from expanding it before the shell ever sees it.
            //
            // Safe for ordinary tokens: escape_ninja_chars only touches
            // ` `, `$` and `:`, and shell_quote_arg returns anything without a
            // metacharacter byte-for-byte, so a plain `--cpp_out=gen` is
            // unchanged. Each element here is exactly one argv token by
            // construction (the typed builder appends them one at a time),
            // which is the assumption per-token quoting needs and which #331
            // showed is NOT true of hand-assembled flag blobs.
            cmd += shell_quote_arg(escape_ninja_chars(tok));
        }
        // A CHECK's verdict is its exit code; its stamp is bookkeeping the
        // GRAPH needs. Requiring the command to produce the stamp made the
        // role unusable for the analysers it exists for — clang-tidy writes
        // nothing on success — and the obvious workaround, a wrapper script,
        // cannot be written portably because an action's command is an argv
        // with no shell assumed. So the engine wraps it: mcpp is already on
        // disk on every platform it runs on. A PREPARE (mcpp#702) shares the
        // wrapper: its command populates a directory, not the stamp, and the
        // wrapper's post-condition is what checks that directory exists once
        // the command has succeeded (R3.2/R3.3) — `--require-dir`, below.
        //
        // Prepended rather than appended, and the original command is passed
        // through unchanged after `--`, so a command that DOES write its own
        // stamp behaves exactly as before: existing files are left alone.
        //
        // The `outputs` test is redundant — `directives.cppm` refuses an
        // action with none at parse time — and is kept because this loop reads
        // as if it could see one, and a wrapper with no stamp to write would
        // be a command that swallows its own exit code.
        const bool stamped =
            (a.role == mcpp::manifest::BuildAction::Role::Check
             || a.role == mcpp::manifest::BuildAction::Role::Prepare)
            && !a.outputs.empty();
        // `env` and `cwd` (mcpp#708) go through the same wrapper, in its named
        // form, whatever the role: the command is an argv with no shell
        // assumed (SPEC-007 R3.1), so neither `NAME=value cmd` nor `cd dir &&`
        // is available, and the engine is the one program on every platform
        // that can set both before running it. An action that declares
        // neither keeps the positional `__action-stamp` form, byte for byte,
        // so upgrading changes no existing edge's command and re-runs nothing.
        //
        // A BUILD FOR A WINDOWS TARGET HAS ONE C++ RUNTIME, THE TOOLSET'S, FOR
        // THE PROGRAM AND FOR THE TOOLS THAT BUILD IT (the 2026-09-28 design,
        // §2.9). A tool an action runs -- Qt's moc.exe, a vcpkg port's
        // generator -- needs a C++ runtime to start, and a library package no
        // longer carries one (D3); the toolset's runtime directory goes first
        // on every such action's PATH, as it already does for `mcpp run` and
        // `mcpp test`. The system directory still precedes PATH in the
        // loader's search, so a machine with the VC++ redistributable
        // installed uses that; PATH supplies it where the system has none.
        // Decided by the TARGET, as every other runtime question is: on a
        // host that is not Windows the directory is inert on PATH, and the
        // same graph is then assertable on every host.
        const bool crtOnPath = mcpp::toolchain::is_msvc_target(plan.toolchain)
                            && !plan.toolchain.base.msvc.redistDir.empty();
        const bool named = !a.env.empty() || !a.cwd.empty() || crtOnPath || a.progress;
        if (stamped || named) {
            // The engine the graph's `$mcpp` names (`graph_engine_of`): this
            // file has one spelling of "the engine a step starts", and an ok
            // image's own path is not a program.
            //
            // The absolute path is baked into build.ninja, as every other tool
            // path in it is. A version change moves the build directory (the
            // version is in the fingerprint), but that is not what keeps a
            // stale path out of a replayed graph: the fast paths compute no
            // fingerprint. They compare the engine the build record names (its
            // version and `mcpp_exe_path()`, see `admit_recorded_build`), and a
            // different engine plans the graph again (#757).
            const auto q = [](const std::string& v) {
                return shell_quote_arg(escape_ninja_chars(v));
            };
            std::string wrapped = q(graph_engine_of(plan).string())
                + (named ? " __action" : " __action-stamp");
            if (a.progress) wrapped += " --progress " + q(
                mcpp::build::progress::normalise(a.outputs.front()));
            for (auto const& e : a.env) wrapped += " --env " + q(e);
            if (!a.cwd.empty()) wrapped += " --cwd " + q(a.cwd);
            if (crtOnPath)
                wrapped += " --path-prepend " + q(plan.toolchain.base.msvc.redistDir.string());
            // Before the stamp list, so the wrapper can tell the flag from a
            // stamp path without an allowlist of extensions. `directives.cppm`
            // refuses a `prepare` action with no `output_dir`, so this is
            // reached with a non-empty directory whenever the role is Prepare.
            if (a.role == mcpp::manifest::BuildAction::Role::Prepare)
                wrapped += " --require-dir " + q(a.outputDir);
            if (stamped)
                for (auto const& o : a.outputs)
                    wrapped += (named ? " --stamp " : " ") + q(o);
            wrapped += " -- " + cmd;
            cmd = std::move(wrapped);
        }
        append(std::format("rule mcpp_action_{}\n", i));
        append(std::format("  command = {}\n", cmd));
        append(std::format("  description = {} {}\n",
            a.role == mcpp::manifest::BuildAction::Role::Check    ? "CHECK"
          : a.role == mcpp::manifest::BuildAction::Role::Prepare  ? "PREPARE"
          : a.role == mcpp::manifest::BuildAction::Role::Artifact ? "ARTIFACT"
          : a.role == mcpp::manifest::BuildAction::Role::Object   ? "OBJECT"
                                                                  : "GENERATE",
            a.description.empty() ? a.id : a.description));
        // A generator that leaves an output as it was -- it writes only when
        // the content changed -- ends the rebuild there: ninja compares the
        // outputs' mtimes after the command and prunes what depends on an
        // unchanged one. Without it every run of an action dirtied the scan,
        // the module and every importer below it (mcpp#874). A stamped action
        // writes its stamp each run and is unaffected.
        append("  restat = 1\n");
        // The command's OWN emitted dependency file, when it declared one.
        // `a.inputs` is FIXED AT SUBMISSION, before the command has run; a
        // device-source compiler (glslangValidator, glslc, slangc, nvcc/clang)
        // discovers its `#include` graph only by parsing the source, and a
        // Make-style depfile is how it reports that afterward. Wiring it as
        // `deps = gcc` is the identical mechanism the nasm rule below uses for
        // a `.s`'s own textual includes — a file the command merely READ
        // invalidates this edge exactly as a declared `input` would, without
        // the build program having to know the include graph in advance.
        //
        // `deps = gcc` makes ninja CONSUME AND DELETE the depfile once it has
        // folded its contents into `.ninja_deps`. That is why `a.depfile` must
        // NEVER also be named in `a.outputs`: nothing in this backend adds it
        // there on the caller's behalf, and a build.mcpp that named the same
        // path both ways would declare a ninja OUTPUT that is expected to
        // exist after a successful build and that reading the depfile has
        // just removed — ninja would fault the edge for a file its own deps
        // processing deleted.
        if (!a.depfile.empty()) {
            append(std::format("  depfile = {}\n", escape_ninja_path(a.depfile)));
            append("  deps = gcc\n");
        }
        append("\n");
        std::string outs, ins;
        for (auto const& o : a.outputs) outs += " " + escape_ninja_path(o);
        for (auto const& in : a.inputs) ins += " " + escape_ninja_path(in);
        // THE OBJECT LISTS THE ACTION READS (design 2026-11-19 §8.2): written
        // now, when their content is decided, and only when it differs; each
        // list and every object in it are inputs of the action, spelled as the
        // link edge spells them, so a recompiled object runs the action again
        // and an unchanged build does not.
        for (auto const& unit : a.objectsOf) {
            auto it = linkInsByOutput.find(unit);
            if (it == linkInsByOutput.end()) continue;
            std::string lines, rsp;
            for (auto const& o : it->second) {
                const auto abs = (o.is_absolute() ? o : plan.outputDir / o).lexically_normal();
                lines += abs.generic_string() + "\n";
                rsp += response_file_word(abs.generic_string()) + "\n";
                ins += " " + escape_ninja_path(o);
            }
            const auto list = mcpp::build::objects_list_path(plan, unit, ".list");
            const auto quoted = mcpp::build::objects_list_path(plan, unit, ".rsp");
            write_text_if_changed(list, lines);
            write_text_if_changed(quoted, rsp);
            ins += " " + escape_ninja_path(list) + " " + escape_ninja_path(quoted);
        }
        append(std::format("build{} : mcpp_action_{}{}\n", outs, i, ins));
        // A check or prepare action reports its start through the wrapper,
        // by its first output (design §6.4); the record gives it its label.
        if (attribution && (stamped || a.progress))
            attribution->action(std::filesystem::path(a.outputs.front()).generic_string(),
                                a.description.empty() ? a.id : a.description);
        append("\n");
        // A Source action's outputs are reachable through the phony its
        // package's compile edges name, and an Object action's through the
        // link edge that lists them. Check and Artifact outputs are terminal,
        // so without this nothing would ever ask for them — and under explicit
        // ninja goals (#274) an edge reachable only via `default` is skipped,
        // which is exactly how the soname aliases went missing in 0.0.104.
        //
        // A BLOCKING check is in the phony as well, and still belongs here:
        // its verdict is wanted even in a build whose goal set names no object
        // of that package.
        if (a.role != mcpp::manifest::BuildAction::Role::Source &&
            a.role != mcpp::manifest::BuildAction::Role::Object)
            for (auto const& o : a.outputs)
                actionDefaults += " " + escape_ninja_path(o);
    }

    // The phonies `order_only_for` promised, one per package that declares an
    // action which must precede its compiles. Emitted here, after the edges
    // that produce their members, purely for readability — ninja resolves the
    // whole manifest before building anything.
    //
    // A Source action's outputs enter the graph ONLY through this edge.
    // They are deliberately not in `default` (above), because being reachable
    // two ways is how the 0.0.104 soname aliases went missing under explicit
    // goals. So if this loop stops emitting, the header-only case of mcpp#534
    // comes straight back — `check_action_ordering` below is what says so.
    if (!actionOutputsByPackage.empty()) append("\n");
    for (auto const& [pkg, outs] : actionOutputsByPackage) {
        if (outs.empty()) continue;
        append("build " + action_phony_name(pkg) + " : phony");
        for (auto const& o : outs) append(" " + o);
        append("\n");
    }
    if (!actionOutputsByPackage.empty()) append("\n");

    // Without a link target, building the package means compiling its objects
    // (for example a C ABI provider). Once cache fills or build actions emit
    // an explicit `default`, ninja no longer selects the other terminal edges.
    // A cache fill must also finish even when no link or importer asks for it:
    // the entry is its package's every artifact or nothing. A two-phase module
    // unit writes its BMI on an edge of its own that its object does not wait
    // for, so the BMI is asked for by name: a module no unit of the build
    // imports was otherwise never compiled to a BMI, and the fill was refused
    // for it (`openkal.time` in mcpp's own clang build). A command that names
    // its goals builds no `default`: the fills are a phony of their own, which
    // its goal set includes (`mcpp test` on macOS, the build programs' graph,
    // still refused the fill for `openkal.time` with this rule in place).
    std::string fills;
    for (auto const& cu : plan.compileUnits) {
        const bool fill = cu.fillsCache && !cu.servedFromCache;
        if (plan.linkUnits.empty() || fill)
            actionDefaults += " " + escape_ninja_path(cu.object);
        if (!fill) continue;
        fills += " " + escape_ninja_path(cu.object);
        if (cu.providesModule.empty()) continue;
        actionDefaults += " " + unit_bmi(cu);
        fills += " " + unit_bmi(cu);
    }
    if (!fills.empty()) append(std::format("build {} : phony{}\n", kFillsPhony, fills));

    if (!plan.linkUnits.empty() || !actionDefaults.empty()) {
        std::string defaults;
        for (auto& lu : plan.linkUnits) {
            defaults += " " + escape_ninja_path(lu.output);
            for (auto const& alias : lu.runtimeAliases) {
                defaults += " " + escape_ninja_path(alias);
            }
        }
        for (auto const& d : placedFiles) {
            defaults += " " + escape_ninja_path(d.dest);
        }
        defaults += actionDefaults;
        append("default" + defaults + "\n");
    }

    return out;
}

// Name of the phony edge that aggregates an explicit goal set. Not a path —
// ninja resolves it in the build dir, and no rule produces a file by this name.
constexpr std::string_view kGoalPhony = "mcpp-requested-goals";

// Explicit goals go into the MANIFEST, not onto ninja's command line.
//
// `mcpp test` names every shared prerequisite as a goal so a broken package
// source fails once, as a package error, rather than N times as identical
// per-test compile failures (see execute.cppm phase A). For a large package
// that is thousands of object paths: FFmpeg's 2281 translation units produced
// a 50,781-character argv. Windows joins argv into a single command string for
// cmd.exe, which truncates at 8191 characters — the command never ran, and the
// bare 127 came back with no output at all, from cmd.exe rather than from
// ninja or mcpp.
//
// A phony edge expresses exactly the same goal set with a one-word command
// line. The manifest has no length limit, and ninja still builds the whole set
// in one invocation, so parallelism is unchanged.
//
// Returns the goal to put on the command line, or empty for "build default".
std::string append_goal_phony(std::string& manifest,
                              const std::vector<std::string>& goals) {
    if (goals.empty()) return {};
    manifest += std::format("\nbuild {} : phony", kGoalPhony);
    for (auto const& g : goals) {
        manifest += ' ';
        manifest += escape_ninja_path(g);
    }
    // The entries this build fills are completed whichever goals it names.
    if (manifest.contains(std::format("\nbuild {} : phony", kFillsPhony))) {
        manifest += ' ';
        manifest += kFillsPhony;
    }
    manifest += '\n';
    return std::string(kGoalPhony);
}

// Edges whose rule has no `rspfile` carry their inputs ON THE COMMAND LINE, so
// their `build` line length is what the OS will have to accept. Edges that DO
// have one are exempt: their command holds `@$out.rsp` and nothing else that
// grows.
//
// Scanning the emitted manifest rather than instrumenting each emit site is
// deliberate — a new edge kind is then covered the day it is added, which is
// precisely how the previous seven slipped through.
// Every compile edge of a package that generates its own inputs must wait for
// them (mcpp#534).
//
// WHY A SCAN AND NOT CARE. The order-only string is appended at SEVEN call
// sites — the scan edge, three dyndep object edges, two static-mode object
// edges and the asm edge — and an eighth added later without it reintroduces
// the defect for that edge kind, silently, in exactly the shape that took a
// filed issue and a five-run experiment to characterise. `emit_ninja_string`
// knows both halves (which packages declare gating actions, and which objects
// belong to which package), so it can check its own output; being careful at
// seven sites is not a mechanism.
//
// Same argument, same call site and same shape as
// `check_inline_command_lengths`, whose comment says it outright: scanning the
// emitted manifest covers a new edge kind the day it is added.
//
// THE DENOMINATOR IS PART OF THE CHECK. "every edge that should carry it
// does" is vacuously true when no edge should, which is precisely today's
// state — so a package with gating actions and zero matched compile edges is
// itself the failure, not a pass.
std::optional<std::string> check_action_ordering(const std::string& manifest,
                                                 const BuildPlan& plan) {
    std::set<std::string> gating;                 // packages with such actions
    for (auto const& a : plan.actions)
        if (action_precedes_compilation(a) && !a.packageName.empty()
            && !a.outputs.empty())
            gating.insert(a.packageName);
    if (gating.empty()) return std::nullopt;

    // object path -> owning package, for the packages that matter.
    std::map<std::string, std::string> ownerOf;
    for (auto const& cu : plan.compileUnits) {
        if (!gating.contains(cu.packageName)) continue;
        if (cu.servedFromCache) continue;         // staged, never compiled here
        ownerOf.emplace(escape_ninja_path(cu.object), cu.packageName);
    }

    std::map<std::string, int> seen;              // package -> edges checked
    for (auto line : manifest | std::views::split('\n')) {
        std::string_view l{line.begin(), line.end()};
        if (!l.starts_with("build ")) continue;
        auto colon = l.find(" : ");
        if (colon == std::string_view::npos) continue;
        auto outs = l.substr(6, colon - 6);
        // An edge may declare several outputs; any one of them being a
        // tracked object makes the edge a compile edge for that package.
        for (auto const& [obj, pkg] : ownerOf) {
            if (outs != obj
                && outs.find(obj) == std::string_view::npos) continue;
            ++seen[pkg];
            auto phony = action_phony_name(pkg);
            if (l.find(phony) == std::string_view::npos)
                return std::format(
                    "internal: compile edge '{}' belongs to package '{}', "
                    "which generates its own inputs, but the edge does not "
                    "wait for '{}'.\n"
                    "       A generated header is reached through -I and is "
                    "never an edge input, so without this ninja may compile "
                    "before the generator runs (mcpp#534).\n"
                    "       This is a build-emitter defect; please report it.",
                    outs, pkg, phony);
            break;
        }
    }

    for (auto const& pkg : gating) {
        if (seen[pkg] > 0) continue;
        // No compile edge of this package was found to check. That is either a
        // package whose sources are all cache-staged — legitimate — or the
        // emitter no longer producing what this check reads, which would make
        // every assertion above pass by describing nothing.
        bool anyLive = false;
        for (auto const& cu : plan.compileUnits)
            if (cu.packageName == pkg && !cu.servedFromCache) { anyLive = true; break; }
        if (!anyLive) continue;
        return std::format(
            "internal: package '{}' generates its own inputs and has compile "
            "units, but no compile edge for it was found in the manifest — "
            "the ordering guard cannot see what it is supposed to check.\n"
            "       This is a build-emitter defect; please report it.",
            pkg);
    }

    // mcpp#702, design §5.4 P: every LINK edge must wait for every package's
    // `prepare` action — see `packages_with_prepare_actions`'s comment for
    // why the set is plan-wide rather than scoped to one package the way the
    // compile-edge check above is. `ar` (a StaticLibrary) never reads
    // `$ldflags` and is excluded for the same reason the emitter excludes it.
    auto preparePkgs = packages_with_prepare_actions(plan);
    if (!preparePkgs.empty()) {
        std::set<std::string> linkOutputs;
        for (auto const& lu : plan.linkUnits) {
            if (lu.kind == LinkUnit::StaticLibrary) continue;
            linkOutputs.insert(escape_ninja_path(link_edge_output(plan, lu)));
        }
        std::map<std::string, int> seenLinks;         // link output -> edges checked
        for (auto line : manifest | std::views::split('\n')) {
            std::string_view l{line.begin(), line.end()};
            if (!l.starts_with("build ")) continue;
            auto colon = l.find(" : ");
            if (colon == std::string_view::npos) continue;
            auto outs = l.substr(6, colon - 6);
            for (auto const& obj : linkOutputs) {
                if (outs != obj && outs.find(obj) == std::string_view::npos) continue;
                ++seenLinks[obj];
                for (auto const& pkg : preparePkgs) {
                    auto phony = action_phony_name(pkg);
                    if (l.find(phony) == std::string_view::npos)
                        return std::format(
                            "internal: link edge '{}' does not wait for '{}', "
                            "the phony of package '{}', which declares a "
                            "`prepare` action.\n"
                            "       A directory that action populates may be "
                            "named by a `runtime_search_dir` this link reads "
                            "through the plan's one merged LinkIntent "
                            "(mcpp#702).\n"
                            "       This is a build-emitter defect; please "
                            "report it.",
                            outs, phony, pkg);
                }
                break;
            }
        }
        for (auto const& obj : linkOutputs) {
            if (seenLinks[obj] > 0) continue;
            return std::format(
                "internal: a linked image '{}' was expected in the manifest "
                "while the plan declares a `prepare` action, but no link edge "
                "for it was found there — the ordering guard cannot see what "
                "it is supposed to check.\n"
                "       This is a build-emitter defect; please report it.",
                obj);
        }
    }
    return std::nullopt;
}

// A rule's command must begin with a program.
//
// WHY THIS SHAPE, and not "no rule may reference an undefined variable".
// ninja expands an undefined variable to the empty string, which is a FEATURE
// several rules here depend on: `$soname_flag`, `$implib_flag`, `$def_flag`
// and `$unit_ldflags` are set per-edge and absent on purpose everywhere else,
// so a general undefined-variable check would need an allowlist of the ones
// that are optional — and a hand-maintained list of exceptions is the shape
// this file has been burned by twice already.
//
// The FIRST token has no such ambiguity. Whatever else a command line may
// legitimately omit, it cannot omit the program. So the invariant needs no
// exceptions, and it is exactly the one mcpp#533 violated: `c_shared` is
// `$cc -shared $in -o $out …`, `cc` was emitted only when the compile set
// contained a C or asm unit, and a package with no sources at all still
// reached the rule. `$cc` expanded to nothing, and `/bin/sh` was handed
// `-shared` as the program name.
//
// Scanning the emitted manifest rather than instrumenting each emit site is
// deliberate, for the reason `check_inline_command_lengths` states above it: a
// rule added later is covered the day it is added. Three `c_link`/`c_shared`
// emissions across two dialect branches already exist, and reasoning about
// which of them is reachable with which variables defined is precisely the
// work this removes.
//
// Rule-local variables count as defined — a rule may set its own — and so does
// a leading `$$`, which is a literal `$` and not a reference at all.
std::optional<std::string> check_rule_commands_name_a_program(
        const std::string& manifest) {
    // Top-level `name = value`. Column 0 only: an indented assignment belongs
    // to whatever rule or edge precedes it.
    std::map<std::string, std::string> topLevel;
    for (auto line : manifest | std::views::split('\n')) {
        std::string_view l{line.begin(), line.end()};
        if (l.empty() || l.front() == ' ' || l.front() == '\t') continue;
        if (l.starts_with("rule ") || l.starts_with("build ")
            || l.starts_with("default") || l.starts_with("#")) continue;
        auto eq = l.find('=');
        if (eq == std::string_view::npos) continue;
        auto name = l.substr(0, eq);
        while (!name.empty() && name.back() == ' ') name.remove_suffix(1);
        if (name.empty()
            || name.find(' ') != std::string_view::npos) continue;
        auto value = l.substr(eq + 1);
        while (!value.empty() && value.front() == ' ') value.remove_prefix(1);
        topLevel.emplace(std::string(name), std::string(value));
    }

    std::string rule;                        // current rule, empty outside one
    std::set<std::string> ruleLocal;         // variables that rule defines
    std::string pendingCommand;              // its command, checked at rule end
    bool haveCommand = false;

    // Returns the diagnostic, or nullopt when the command is fine.
    auto verdict = [&]() -> std::optional<std::string> {
        if (!haveCommand) return std::nullopt;
        std::string_view cmd{pendingCommand};
        while (!cmd.empty() && (cmd.front() == ' ' || cmd.front() == '\t'))
            cmd.remove_prefix(1);
        if (cmd.empty())
            return std::format("ninja rule '{}' has an empty command", rule);
        if (cmd.front() != '$') return std::nullopt;      // a literal program
        if (cmd.size() >= 2 && cmd[1] == '$') return std::nullopt;  // literal $
        std::string_view name = cmd.substr(1);
        if (!name.empty() && name.front() == '{') {
            auto close = name.find('}');
            if (close == std::string_view::npos) return std::nullopt;
            name = name.substr(1, close - 1);
        } else {
            std::size_t n = 0;
            while (n < name.size()
                   && (std::isalnum(static_cast<unsigned char>(name[n]))
                       || name[n] == '_' || name[n] == '.' || name[n] == '-'))
                ++n;
            name = name.substr(0, n);
        }
        if (name.empty()) return std::nullopt;
        std::string key(name);
        if (ruleLocal.contains(key)) return std::nullopt;
        auto it = topLevel.find(key);
        if (it == topLevel.end())
            return std::format(
                "ninja rule '{}' begins its command with ${}, which no "
                "variable defines — ninja expands it to nothing and the "
                "shell would run the next argument as the program.\n"
                "       This is a build-emitter defect, not a project error; "
                "please report it with the failing project.",
                rule, key);
        if (it->second.empty())
            return std::format(
                "ninja rule '{}' begins its command with ${}, which is "
                "defined but empty — the shell would run the next argument "
                "as the program.\n"
                "       This is a build-emitter defect, not a project error; "
                "please report it with the failing project.",
                rule, key);
        return std::nullopt;
    };

    for (auto line : manifest | std::views::split('\n')) {
        std::string_view l{line.begin(), line.end()};
        const bool indented = !l.empty() && (l.front() == ' ' || l.front() == '\t');
        if (!indented) {
            if (auto bad = verdict()) return bad;         // close the previous
            rule.clear(); ruleLocal.clear();
            pendingCommand.clear(); haveCommand = false;
            if (l.starts_with("rule ")) rule = std::string(l.substr(5));
            continue;
        }
        if (rule.empty()) continue;                       // an edge's binding
        auto body = l;
        while (!body.empty() && (body.front() == ' ' || body.front() == '\t'))
            body.remove_prefix(1);
        auto eq = body.find('=');
        if (eq == std::string_view::npos) continue;
        auto name = body.substr(0, eq);
        while (!name.empty() && name.back() == ' ') name.remove_suffix(1);
        auto value = body.substr(eq + 1);
        while (!value.empty() && value.front() == ' ') value.remove_prefix(1);
        if (name == "command") { pendingCommand = std::string(value); haveCommand = true; }
        else if (!name.empty()) ruleLocal.emplace(name);
    }
    return verdict();
}

std::optional<std::string> check_inline_command_lengths(const std::string& manifest) {
    std::set<std::string> rspRules;
    // A rule whose command names neither `$in` nor `$out` puts a FIXED string
    // on the command line, however many files its edges list: the declared
    // action rules (`mcpp_action_<k>`) are built this way, their argv baked
    // into the rule and their inputs and outputs present only so that ninja
    // can order and re-run them. For those the edge line is not a proxy for
    // the command -- an action with two hundred outputs was refused on
    // Windows with the whole list counted as argv (e2e 659, 2026-09-13) --
    // so the command text itself is what gets measured.
    std::map<std::string, std::string> literalCommand;
    std::string current;
    for (auto line : manifest | std::views::split('\n')) {
        std::string_view l{line.begin(), line.end()};
        if (l.starts_with("rule ")) {
            current = std::string(l.substr(5));
        } else if (!current.empty() && l.find("rspfile") != std::string_view::npos
                   && l.find("rspfile_content") == std::string_view::npos) {
            rspRules.insert(current);
        } else if (!current.empty() && l.starts_with("  command = ")) {
            auto cmd = l.substr(std::string_view("  command = ").size());
            if (cmd.find("$in") == std::string_view::npos
                && cmd.find("$out") == std::string_view::npos)
                literalCommand[current] = std::string(cmd);
        } else if (l.empty()) {
            current.clear();
        }
    }

    for (auto line : manifest | std::views::split('\n')) {
        std::string_view l{line.begin(), line.end()};
        if (!l.starts_with("build ")) continue;
        auto colon = l.find(" : ");
        if (colon == std::string_view::npos) continue;
        auto rest = l.substr(colon + 3);
        auto sp = rest.find(' ');
        std::string rule(sp == std::string_view::npos ? rest : rest.substr(0, sp));
        if (rspRules.contains(rule)) continue;
        // `phony` has no command at all, so its inputs never reach a command
        // line however many there are. Checking it would fire on exactly the
        // edge #274 introduced to SOLVE this problem — the goal aggregate,
        // whose whole point is that thousands of targets cost one word.
        if (rule == "phony") continue;

        // `sh -c` on POSIX; on windows nothing needs a shell since #261.
        std::string_view measured = l;
        if (auto lit = literalCommand.find(rule); lit != literalCommand.end())
            measured = lit->second;
        auto over = mcpp::build::cmdlimits::check_inline(
            measured, (mcpplibs::os::host() == mcpplibs::os::platform::windows), /*needsShell=*/!(mcpplibs::os::host() == mcpplibs::os::platform::windows));
        if (!over) continue;

        // The edge is named by its FIRST output and the count of the rest:
        // an edge with hundreds of outputs would otherwise print every one
        // of them into a diagnostic whose point is to name the edge.
        auto out = l.substr(6, colon - 6);
        std::size_t nOut = 0;
        for (auto tok : out | std::views::split(' '))
            if (!std::string_view{tok.begin(), tok.end()}.empty()) ++nOut;
        std::string_view first = out.substr(0, out.find(' '));
        std::string named = nOut > 1
            ? std::format("{} (and {} more outputs)", first, nOut - 1)
            : std::string(first);
        return mcpp::build::cmdlimits::explain(
            std::format("build edge '{}' (rule {})", named, rule), *over);
    }
    return std::nullopt;
}

std::optional<std::string> ninja_encoding_mismatch(std::string_view reported,
                                                   unsigned processCodePage,
                                                   std::string_view ninjaProgram) {
    constexpr std::string_view kKey = "Build file encoding: ";
    const auto at = reported.find(kKey);
    if (at == std::string_view::npos) return std::nullopt;
    auto theirs = reported.substr(at + kKey.size());
    theirs = theirs.substr(0, theirs.find_first_of("\r\n"));
    if (theirs == "UTF-8") return std::nullopt;
    return std::format(
        "'{}' reads build.ninja as {} text, and mcpp writes it in UTF-8: a "
        "non-ASCII path or argument in it would reach the tools as different "
        "characters.\n       {}",
        ninjaProgram, theirs,
        processCodePage == 65001
            ? "Use a Ninja 1.11 or later that declares the UTF-8 code page, as "
              "the one mcpp installs does."
            : std::format("This process runs in the ANSI code page {}: this "
                          "Windows ignores the UTF-8 code page that mcpp.exe and "
                          "Ninja declare (Windows 10 version 1903 and later honour "
                          "it), so a build here must be ASCII.", processCodePage));
}

namespace {

// RECLAIM THE STALE CONCURRENCY TOKENS, ONCE PER BUILD DIRECTORY PER COMMAND.
//
// detach-codegen bounds real compiler concurrency with a semaphore of
// directories under `<build dir>/.mcpp-sched`, released by the supervisor
// holding each token. A supervisor that never runs its cleanup (Ctrl-C on the
// build, the OOM killer, a reboot) leaves its directory behind, and nothing
// else deletes one. Every such event permanently lowers the cap for that build
// directory; after `cap` of them the next build waits for a token that can
// never be released and hangs with no output at all.
//
// The reclaim was first placed in prepare, where an incremental build that
// replays build.ninja never reaches it, and then on the path of `mcpp build`,
// which `mcpp test` and `mcpp pack` do not take (pack drive and selection
// design 2026-10-01, A1). Here every drive reaches it. It runs before the
// first drive of a directory in this process, when no supervisor of this
// command can own a token; a later drive of the same command may still have a
// detached code generation of an earlier one running, whose token is live.
void reclaim_stale_schedule_tokens(const std::filesystem::path& outputDir) {
    static std::mutex m;
    static std::set<std::string> reclaimed;
    std::lock_guard lock(m);
    if (!reclaimed.insert(outputDir.lexically_normal().generic_string()).second) return;
    std::error_code ec;
    std::filesystem::remove_all(outputDir / ".mcpp-sched", ec);
}

} // namespace

std::expected<BuildResult, BuildError> NinjaBackend::build(const BuildPlan& plan,
                                                           const BuildOptions& opts) {
    auto t0 = std::chrono::steady_clock::now();
    // THE REPORT OF THIS DRIVE (pack drive and selection design 2026-10-01,
    // A2): the caller's, or, when the caller leaves it to the backend, one of
    // the backend's own while the command's report is open.
    std::optional<mcpp::build::progress::Build> ownReport;
    mcpp::build::progress::Build* report = opts.progress;
    if (!report && !opts.dryRun && opts.report == BuildOptions::Report::Region
        && mcpp::build::progress::is_open() && !mcpp::ui::is_quiet()) {
        ownReport.emplace(plan.state_dir());
        report = &*ownReport;
    }
    // Where a drive's wall clock went. `mcpp test` calls this once per test on
    // an already-built tree, so anything here that is not proportional to the
    // work done is paid N times — and that is invisible from the outside,
    // because the only number reported is the total.
    auto tStage = t0;
    auto stage = [&](std::string_view what) {
        if (!mcpp::log::is_verbose() && !mcpp::log::is_enabled(mcpp::log::Level::info)) {
            tStage = std::chrono::steady_clock::now();
            return;
        }
        auto now = std::chrono::steady_clock::now();
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - tStage).count();
        tStage = now;
        if (ms >= 1) mcpp::log::verbose("build/stage", std::format("{}: {}ms", what, ms));
    };
    // Captured before ninja touches any link output.  The post-build runtime
    // validator compares this snapshot, so a hot no-op performs zero ELF
    // parses and an output rebuilt behind an unchanged build.ninja is caught.
    auto runtimeBefore =
        mcpp::build::runtime_validation::snapshot_link_artifacts(plan);
    stage("snapshot");

    std::error_code ec;
    std::filesystem::create_directories(plan.outputDir, ec);
    if (ec)
        return std::unexpected(BuildError{std::format("cannot create output dir '{}': {}",
                                                      plan.outputDir.string(), ec.message()),
                                          plan.outputDir});
    std::optional<mcpp::build::schedule::detach::RunScope> compilerRun;
    if (!opts.dryRun && plan.scheduleCompilerCap > 0) {
        auto opened = mcpp::build::schedule::detach::RunScope::begin(plan.outputDir, plan.state_dir(),
                                                                    plan.scheduleCompilerCap);
        if (!opened) return std::unexpected(BuildError{opened.error(), plan.outputDir});
        compilerRun.emplace(std::move(*opened));
        reclaim_stale_schedule_tokens(plan.state_dir());
    }

    auto ninja_path = plan.outputDir / plan.graphFile;
    // Written beside build.ninja and not into it: the fast path replays the
    // ninja file without a plan, and the advice a failed link needs has to
    // reach both channels or it appears depending on whether build.ninja
    // happened to be up to date.
    write_c_abi_absent_sidecar(
        plan.state_dir(), plan.targetSide.cAbi.interfaceName,
        plan.targetSide.cAbiDecl ? plan.targetSide.cAbiDecl->absent
                                 : std::vector<mcpp::targetside::CAbiAbsentEntry>{});
    write_consumer_include_sidecar(plan.state_dir(), root_include_dirs_of(plan));
    write_compiler_cap_sidecar(plan.state_dir(), plan.scheduleCompilerCap);
    write_memory_threshold_sidecar(plan.state_dir(), plan.memoryThreshold);
    write_unit_cache_sidecar(plan.state_dir(), plan.unitCacheDir, plan.immutableRoots);
    write_buildopt_sidecar(plan);
    write_graph_c_library_sidecar(plan.state_dir(), plan.targetSide.cAbi);
    std::string placements;
    mcpp::build::progress::Attribution attribution;
    std::vector<std::filesystem::path> placed;
    auto manifest = emit_ninja_string(plan, &placements, &attribution, &placed);
    if (!opts.dryRun) sweep_stale_placements(plan.outputDir, placed, plan.state_dir());
    stage("emit-ninja");
    // The step record, beside build.ninja like the other files the fast path
    // reads (build progress design 2026-09-29, §6.3).
    {
        auto record = step_record(plan, attribution);
        mcpp::build::progress::write_record(plan.state_dir(), record);
        if (report) report->set_record(std::move(record));
    }
    if (!placements.empty()) {
        // Written only when it changes: it is an input of the placement edge.
        const auto listPath = plan.state_dir() / "placements.list";
        std::error_code lec;
        std::string old;
        if (std::filesystem::exists(listPath, lec)) {
            std::ifstream in(listPath, std::ios::binary);
            old.assign(std::istreambuf_iterator<char>(in), {});
        }
        if (old != placements) {
            std::filesystem::create_directories(plan.outputDir, lec);
            std::ofstream(listPath, std::ios::binary | std::ios::trunc) << placements;
        }
    }
    write_module_maps(plan);

    // Command-length backstop (see
    // .agents/docs/2026-08-06-command-length-architecture.md). The structural
    // defence is that every unbounded payload goes through a response file;
    // this catches the case where something new does not, and it catches it
    // HERE — while writing build.ninja, before a single object is compiled —
    // rather than as a spawn failure at the end of a long build that names
    // neither the edge nor the reason.
    if (auto over = check_inline_command_lengths(manifest))
        return std::unexpected(BuildError{*over, ninja_path});
    // Same backstop, same reason, one class over: a rule whose command begins
    // with a variable that is not defined runs the REST of the command as a
    // program. mcpp#533 spent four layers of a user's time on
    // `/bin/sh: 1: -shared: not found`, which is that sentence.
    if (auto bad = check_rule_commands_name_a_program(manifest))
        return std::unexpected(BuildError{*bad, ninja_path});
    // mcpp#534: a package that generates its own inputs must have every
    // compile edge waiting on them. Checked against the plan, not just the
    // text, because the interesting half is the denominator.
    if (auto bad = check_action_ordering(manifest, plan))
        return std::unexpected(BuildError{*bad, ninja_path});
    auto goalArg = append_goal_phony(manifest, opts.ninjaTargets);
    // An unchanged build.ninja is not rewritten, but its TIME is moved: the
    // project fast path compares every source with it, and reads it as "the
    // graph was confirmed current then". A source edited since the last
    // rewrite would otherwise stay newer after this build confirmed the graph,
    // and every later build declined the fast path until the graph's text
    // changed (#734, measured on Linux: an edit to src/main.cpp, then two
    // builds, the second planned in full). No edge reads build.ninja's time.
    {
        std::error_code tec;
        const bool existed = std::filesystem::exists(ninja_path, tec);
        const auto before  = existed ? std::filesystem::last_write_time(ninja_path, tec)
                                     : std::filesystem::file_time_type{};
        write_file(ninja_path, manifest);
        if (existed && !tec && std::filesystem::last_write_time(ninja_path, tec) == before && !tec)
            std::filesystem::last_write_time(ninja_path, std::filesystem::file_time_type::clock::now(), tec);
        // A plan of its own leaves its graph where a reader of the
        // configuration finds one, too: the last plan's, written whole, as the
        // configuration's result record is the last command's.
        if (!plan.stateDir.empty()) {
            const auto shown = plan.outputDir / std::filesystem::path(plan.graphFile).filename();
            auto tmp = shown;
            tmp += std::format(".{:x}", std::random_device{}());
            { std::ofstream(tmp, std::ios::binary | std::ios::trunc) << manifest; }
            std::filesystem::rename(tmp, shown, tec);
            if (tec) std::filesystem::remove(tmp, tec);
        }
    }
    // The payloads this graph names are held as the store's roots, so that the
    // provider's collection keeps them (design 2026-11-22 §3.11).
    if (!opts.dryRun) mcpp::provider::roots::hold(plan.state_dir(), manifest);
    stage("write-ninja");

    // compile_commands.json — via the dedicated module.
    auto flags = compute_flags(plan);
    stage("compute-flags");
    auto cdb = write_compile_commands(plan, flags);
    stage("compile-commands");
    if (auto c = write_build_contract(plan, flags); !c)
        return std::unexpected(BuildError{c.error(), contract_path(plan)});
    if (!cdb) {
        if (opts.requireCompileDatabase) {
            return std::unexpected(BuildError{
                std::format("cannot publish compile_commands.json: {}",
                            cdb.error().message),
                plan.compileDbPath.empty()
                    ? plan.projectRoot / "compile_commands.json"
                    : plan.compileDbPath});
        }
        mcpp::diag::warning("build", std::format(
            "compile_commands.json was not updated: {}", cdb.error().message));
    } else if (cdb->foreignEntries > 0) {
        // §3.2 item 3: the root file is replaced whole, never merged; when it
        // held another writer's entries, say so once rather than silently
        // discard them.
        mcpp::diag::warning("build", mcpp::build::foreign_entries_warning(cdb->foreignEntries));
    }

    // A SHARED LIBRARY ON A TARGET WHOSE LINK IS DRIVEN BY THE LINKER, SAID
    // IN WORDS RATHER THAN AS A MISSING NINJA RULE.
    //
    // The direct-linker path defines `cxx_link`, `c_link` and `cxx_archive` and
    // no shared-library rule, because a target with no loader has nothing to
    // load one. Without this check the failure is
    //
    //     ninja: error: build.ninja:88: unknown build rule 'cxx_shared'
    //
    // which names an internal rule to somebody who wrote `kind = "shared"` in a
    // manifest. Defining the rule would be worse: `ld.lld -shared` succeeds and
    // produces an object nothing on that machine can load.
    // A platform that links with ld.lld itself and names its shared
    // artifacts is the exception (an ok image's `.okso`, placed by the loader
    // through DT_NEEDED or by `dlopen`): it has the rule.
    const bool platformShared = plan.platform.fields.link.driver.value == "lld"
        && plan.platform.fields.link.shared.set;
    if (!flags.ldDriver.empty() && !platformShared) {
        for (auto const& lu : plan.linkUnits) {
            if (lu.kind != LinkUnit::SharedLibrary) continue;
            return std::unexpected(BuildError{std::format(
                "target '{}' is a shared library, and '{}' has no dynamic "
                "loader to load one.\n"
                "  A freestanding image is linked statically because there is "
                "no other option: nothing on that machine resolves a symbol at "
                "run time.\n"
                "  Use `kind = \"lib\"` for a static library, or `kind = "
                "\"bin\"` for the image itself.",
                lu.targetName, plan.toolchain.targetTriple)});
        }
    }

    // A distribution contract that could not be honored is reported, never
    // silently downgraded — the whole point of the model (INV-1/INV-4 in
    // .agents/docs/2026-08-02-issue336-pr142-analysis.md). Emitted here rather
    // than inside compute_flags, which runs twice per build. Through
    // mcpp.diag, so a workspace whose members share the fact prints it once
    // (WS3), with the runtime placement resolver's own statements beside it:
    // a dependency that ships the C++ runtime, a newer set chosen, a declared
    // runtime file older than the toolset's.
    for (auto const& d : flags.diagnostics)
        mcpp::diag::warning("build/cxx-runtime", std::format("cxx_runtime: {}", d));
    for (auto const& n : flags.runtimeNotes)
        mcpp::diag::note("build/runtime-placement", n);
    for (auto const& w : flags.runtimeWarnings)
        mcpp::diag::warning("build/runtime-placement", w);

    // A declared C standard the compiler does not apply is said once, never
    // dropped without a word (#695, W3b): cl.exe compiles C in its default
    // mode, and mapping `c_standard` onto `/std:` waits for a measurement.
    if (!plan.cStandardsNotApplied.empty()) {
        std::string list;
        const std::size_t shown = std::min<std::size_t>(plan.cStandardsNotApplied.size(), 4);
        for (std::size_t i = 0; i < shown; ++i) {
            if (i) list += ", ";
            list += plan.cStandardsNotApplied[i];
        }
        if (plan.cStandardsNotApplied.size() > shown)
            list += std::format(" and {} more", plan.cStandardsNotApplied.size() - shown);
        mcpp::diag::warning("build", std::format(
            "c_standard: cl.exe compiles C in its default mode and does not apply "
            "the C standard {} package{} declare{}: {}",
            plan.cStandardsNotApplied.size(),
            plan.cStandardsNotApplied.size() == 1 ? "" : "s",
            plan.cStandardsNotApplied.size() == 1 ? "s" : "",
            list));
    }

    // #336: the generated initializer-ordering TU. Written before ninja runs,
    // since the link edge lists its object as an input.
    if (flags.needsStreamInitShim) {
        std::error_code sec;
        std::filesystem::create_directories(plan.outputDir / "obj", sec);
        write_file(plan.outputDir / "obj" / "mcpp_ios_init.c",
                   mcpp::build::dist::stream_init_shim_source());
    }

    // A program's directory that an earlier build left as a file: a test
    // named `e2e` before a later `e2e/c` (`[test] programs` changed, or a file
    // became a directory). The file is a product this plan no longer makes,
    // and ninja cannot write below it.
    for (auto const& lu : plan.linkUnits) {
        std::error_code fec;
        // And the other way: a program where an earlier build placed others below it.
        if (!lu.output.empty() && std::filesystem::is_directory(plan.outputDir / lu.output, fec))
            std::filesystem::remove_all(plan.outputDir / lu.output, fec);
        for (auto dir = (plan.outputDir / lu.output).parent_path();
             dir != plan.outputDir && dir.has_relative_path(); dir = dir.parent_path())
            if (std::filesystem::is_regular_file(dir, fec)) {
                std::filesystem::remove(dir, fec);
                break;
            }
    }

    if (opts.dryRun) {
        BuildResult r;
        r.exitCode = 0;
        r.compileCommands = cdb ? cdb->commandCount : 0;
        r.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0);
        return r;
    }

    // Hermetic link check: assert the sandbox toolchain resolves its CRT
    // objects + dynamic linker inside the sandbox BEFORE running the build —
    // catches both the bare-CRT link failure (#195) and silent host-library
    // contamination, cached per flag-set.
    // The empty graph sysroot is created here, where the build writes its
    // files, because `compute_flags` runs twice per build and stays pure (#696).
    if (flags.graphLinkIsolated) {
        std::error_code sec;
        std::filesystem::create_directories(graph_link_sysroot(plan.outputDir), sec);
    }
    if (auto h = verify_hermetic_link(plan.toolchain, flags.ld, plan.roots,
                                      plan.manifest.buildConfig.allowHostLibs,
                                      flags.graphLinkIsolated); !h) {
        return std::unexpected(BuildError{h.error(), {}});
    }
    // A workspace member's units link with their group's line (§15), which
    // is checked the same way.
    if (!plan.linkGroups.empty()) {
        BuildPlan view = plan;
        std::set<std::string> checked{flags.ld};
        for (auto& g : view.linkGroups) {
            swap_link_group(view, g);
            const auto gf = compute_flags(view);
            swap_link_group(view, g);
            if (!checked.insert(gf.ld).second) continue;
            if (auto h = verify_hermetic_link(plan.toolchain, gf.ld, plan.roots,
                                              plan.manifest.buildConfig.allowHostLibs,
                                              gf.graphLinkIsolated); !h)
                return std::unexpected(BuildError{h.error(), {}});
        }
    }
    stage("hermetic-check");

    // When the toolchain comes from mcpp's private sandbox, use the
    // sandbox-local ninja absolute path (skip the system xlings ninja
    // shim which requires per-tool version pin activation).
    //
    // The compiler's internal `as`/`ld` lookup is handled via the
    // -B<binutils-bin> flag we emit into cxxflags/ldflags (see
    // emit_ninja_string). No PATH injection needed here.
    // Raw program path (no shell quoting): recorded in the fast-path cache and
    // exec'd directly via capture_exec/execvp, which take argv (not a shell
    // string). Shell-using call sites must quote it locally.
    std::string ninjaProgram = ninja_program_for(plan.toolchain);
    if (ninjaProgram == "ninja" && !mcpp::invocation::which(
            std::string("ninja") + std::string(mcpplibs::os::conventions().exe_suffix)))
        return std::unexpected(BuildError{ninja_not_found_advice(plan.toolchain), ninja_path});

    // THE BUILD FILE IN THE ENCODING NINJA READS IT IN (#693, M4). Ninja reads
    // UTF-8 when it declares the UTF-8 code page and the host honours it, and
    // the ANSI code page otherwise: a ninja.exe that declares none, or a host
    // older than Windows 10 version 1903. Asked only when the file holds a
    // non-ASCII byte, because ASCII is the same text in both encodings; a
    // refusal here comes before the fast-path record is written, so the next
    // run asks again.
    // Native Windows only: an ok image reaches no Win32 function, and mcpplibs.os leaves the
    // code pages, long paths, the registry and the drives undefined there (okrun's affair).
    if constexpr (mcpplibs::os::is_windows) {
        const bool nonAscii = std::ranges::any_of(manifest, [](char c) {
            return static_cast<unsigned char>(c) >= 0x80;
        });
        if (nonAscii) {
            auto probe = mcpp::run::capture_stdout(
                {ninjaProgram, "-t", "wincodepage"});
            if (auto bad = ninja_encoding_mismatch(
                    probe.output, mcpplibs::os::windows::code_page(),
                    ninjaProgram))
                return std::unexpected(BuildError{*bad, ninja_path});
        }
    }

    // Record ninja binary for P0 fast-path cache.
    BuildResult r;
    r.compileCommands = cdb ? cdb->commandCount : 0;
    r.ninjaProgram = ninjaProgram;
    if (!plan.toolchain.envOverrides.empty()) {
        // Toolchain-declared env (MSVC INCLUDE/LIB/PATH). Encode all
        // pairs (plus any runtime-dirs pair) into the fast-path cache's
        // single env slot: "@env" key + \x1f-separated k=v records — the
        // fast path must re-create this exact environment for ninja.
        r.runtimeEnvKey = "@env";
        std::string joined;
        auto add = [&](const std::string& k, const std::string& v) {
            if (!joined.empty()) joined += '\x1f';
            joined += k; joined += '='; joined += v;
        };
        if (!(mcpplibs::os::host() == mcpplibs::os::platform::linux))
            if (auto runtimeEnv = runtime_env_for_dirs(plan.toolchain.compilerRuntimeDirs))
                add(runtimeEnv->first, runtimeEnv->second);
        for (auto& ev : plan.toolchain.envOverrides) add(ev.key, ev.value);
        r.runtimeEnvValue = std::move(joined);
    } else if (auto runtimeEnv = (mcpplibs::os::host() == mcpplibs::os::platform::linux) ? std::nullopt
                   : runtime_env_for_dirs(plan.toolchain.compilerRuntimeDirs)) {
        r.runtimeEnvKey = runtimeEnv->first;
        r.runtimeEnvValue = runtimeEnv->second;
    } else {
        r.runtimeEnvKey = "-";
    }

    // Direct exec (no /bin/sh): argv, not a shell string. capture_exec merges
    // stderr into the captured output (replacing the old `2>&1`), and applies
    // the runtime env to the child ONLY — so a bundled-glibc LD_LIBRARY_PATH
    // can never poison the host shell (the newer-glibc `sh:` crash class).
    std::vector<std::string> nargv{ninjaProgram};
    // With a report, ninja's status lines are read as it runs (build progress
    // design 2026-09-29, §6.1), so they are not suppressed.
    if (!opts.verbose && !report)
        nargv.push_back("--quiet");
    nargv.push_back("-C");
    nargv.push_back(plan.outputDir.string());
    if (plan.graphFile != "build.ninja") { nargv.push_back("-f"); nargv.push_back(plan.graphFile); }
    if (opts.verbose)
        nargv.push_back("-v");
    // MCPP_NINJA_DEBUG: append ninja's own `-d` topics. The one instrument that
    // works on a process nobody can attach to.
    //
    // A ninja that spins with no command running has been observed three times
    // in fresh sandboxes, and neither gdb nor perf can reach it there
    // (ptrace_scope=1, perf_event_paranoid=4); making gdb its parent stops the
    // spin happening at all. `-d explain` prints the dirtiness decision as it
    // is made, so a ninja re-deciding the same edge names that edge in its own
    // output — which is readable from the log the runner already captures.
    //
    // Unset by default and unset in CI. It changes nothing but ninja's
    // verbosity, and it is spelled as a topic list rather than a boolean so
    // that `-d stats` and `-d keeprsp` are reachable without another variable.
    if (auto topics = mcpp::invocation::get("MCPP_NINJA_DEBUG")) {
        nargv.push_back("-d");
        nargv.push_back(*topics);
    }
    if (plan.scheduleNinjaJobs > 0)
        nargv.push_back(std::format("-j{}", plan.scheduleNinjaJobs));

    if (opts.keepGoing) {
        nargv.push_back("-k");
        nargv.push_back("0");
    }

    // Explicit goal targets: ninja builds only these outputs (and their
    // prerequisites). Used by `mcpp test` to isolate per-test compiles. The set
    // travels through the manifest as a phony edge (append_goal_phony), so the
    // command line stays one word no matter how many goals there are.
    if (!goalArg.empty())
        nargv.push_back(goalArg);

    // Real env pairs for THIS run (the "@env" cache encoding above is only
    // for the fast path's later re-creation of the same environment).
    std::vector<std::pair<std::string, std::string>> nenv;
    // On Linux the toolchain's library path prefixes its tools (`$cxx`, ...),
    // never ninja's environment (D29).
    if (!(mcpplibs::os::host() == mcpplibs::os::platform::linux))
        if (auto runtimeEnv = runtime_env_for_dirs(plan.toolchain.compilerRuntimeDirs))
            nenv.emplace_back(runtimeEnv->first, runtimeEnv->second);
    for (auto& ev : plan.toolchain.envOverrides)
        nenv.emplace_back(ev.key, ev.value);
    if (compilerRun) compilerRun->environment(nenv);
    nenv.emplace_back("MCPP_MEMORY_THRESHOLD", std::to_string(plan.memoryThreshold));
    for (auto& kv : read_unit_cache_sidecar(plan.state_dir())) nenv.push_back(std::move(kv));
    // THE BUILD'S RECORD (design 2026-11-20 §5.6): where ninja's log ends now,
    // and the file each compile's executor appends its measurement to.
    const auto logMark = mcpp::build::progress::mark_log(plan.state_dir());
    const auto usageFile = plan.state_dir() / mcpp::build::record::kUsageFile;
    std::ofstream(usageFile, std::ios::binary | std::ios::trunc);
    nenv.emplace_back(std::string(mcpp::build::record::kUsageEnv), mcpplibs::os::fs::utf8(usageFile));
    const auto compilerStopped=[&] {return compilerRun&&compilerRun->failed();};
    // The directory's BMI cutoff for this run (mcpp.buildopt.keep). A graph
    // compiled with contracts is compared exactly: a contract's violation
    // names the line of its assertion, read from the line maps.
    mcpp::buildopt::keep::run_begin(plan.outputDir,
        plan.manifest.buildConfig.bmiIgnoreLocations && manifest.find("-fcontracts") == std::string::npos);

    // THE STAGED CACHE IS PLACED BY A PASS OF ITS OWN, before the graph that
    // reads it. ninja 1.12.1 loads a dyndep file whose producer is up to date
    // as soon as that producer's order-only inputs are ready, from inside the
    // completion of the node that readied them; when the dyndep file names that
    // same node as an input, loading it grows the list the completion is
    // iterating, a use-after-free (ninja-build/ninja#2662, unfixed upstream).
    // The scans wait on `_mcpp_staged_cache` and the importers' dyndep files
    // name the staged BMIs, so re-staging a dependency in a directory whose
    // scans are current -- a dependency upgraded with its build served from the
    // cache -- crashed ninja (e2e 196). After this pass the staged nodes are
    // current, and the second pass loads those dyndep files when it starts.
    //
    // WITH A REPORT, THE PASS IS THE BUILD'S FIRST (build output design
    // revision 3, §5.3). Run quietly and unread, as it was, its steps never
    // counted: a package the cache serves never completed, and 2026.9.29.5
    // wrote its folded dependency line only when ninja exited. Read like the
    // main pass, each such package is named `Cached` as its units are placed,
    // and its steps count in `Building f/t`.
    if (manifest.find("\nbuild " + std::string(kStagedCacheGoal) + " : phony") != std::string::npos) {
        const auto preDeadline =
            std::chrono::milliseconds(static_cast<long long>(opts.buildTimeoutSecs) * 1000);
        if (report) {
            std::vector<std::string> pre{ninjaProgram, "-C", plan.outputDir.string(), "-f", plan.graphFile,
                                         std::string(kStagedCacheGoal)};
            (void)run_ninja_reporting(pre, nenv, preDeadline, *report, opts.verbose,
                                      command_prefixes(flags, plan),
                                      mcpp::build::progress::PassKind::Placement,compilerStopped);
        } else {
            std::vector<std::string> pre{ninjaProgram, "--quiet", "-C", plan.outputDir.string(),
                                         "-f", plan.graphFile, std::string(kStagedCacheGoal)};
            // A ninja whose progress nobody reads reports no action start, not
            // even into the file of a build that runs this one (design §6.4).
            auto preEnv = nenv;
            preEnv.emplace_back(std::string(mcpp::build::progress::kStartsEnv), "");
            preEnv.emplace_back(std::string(mcpp::build::action_progress::kRootEnv), "");
            preEnv.emplace_back(std::string(mcpp::build::action_progress::kFileEnv), "");
            (void)mcpp::run::execute(pre,{.env=preEnv,.total=preDeadline,.should_stop=compilerStopped});
        }
        stage("ninja-staged-cache");
    }

    // THE SCANS THAT WAIT ON NO ACTION RUN IN A PASS OF THEIR OWN, after the
    // cache pass and before the main pass (build wall-time plan, W2). The
    // main pass's count then states the work of the build, its compiles,
    // links, archives and actions, instead of 460 scans of which all end in
    // the first quarter second; and every dyndep file of those units is
    // current when the main pass loads them, as the cache pass arranges for
    // its placements (ninja-build/ninja#2662). A build of named goals (a test,
    // a target) scans in its main pass: a pass over every scan would scan
    // units its goals never compile.
    bool buildTimedOut = false;
    bool reported = false;
    std::string out;
    int ninjaExit = 0;
    bool scanFailed = false;
    // Under `-k` the build goes on past a failure and states every one, so
    // the scans run in the main pass there: a failed scan pass would end the
    // build at its first failure, and running both would state a failed scan
    // twice.
    if (goalArg.empty() && !opts.keepGoing
        && manifest.find("\nbuild " + std::string(kScannedGoal) + " : phony") != std::string::npos) {
        const auto scanDeadline =
            std::chrono::milliseconds(static_cast<long long>(opts.buildTimeoutSecs) * 1000);
        // The main pass's options, and its goal last.
        std::vector<std::string> scan{ninjaProgram};
        if (!opts.verbose && !report) scan.push_back("--quiet");
        scan.insert(scan.end(), {std::string("-C"), plan.outputDir.string(), std::string("-f"), plan.graphFile});
        if (opts.verbose) scan.push_back("-v");
        if (auto topics = mcpp::invocation::get("MCPP_NINJA_DEBUG")) {
            scan.push_back("-d");
            scan.push_back(*topics);
        }
        if (plan.scheduleNinjaJobs > 0)
            scan.push_back(std::format("-j{}", plan.scheduleNinjaJobs));
        scan.push_back(std::string(kScannedGoal));
        if (report) {
            auto run = run_ninja_reporting(scan, nenv, scanDeadline, *report, opts.verbose,
                                           command_prefixes(flags, plan),
                                           mcpp::build::progress::PassKind::Scan,compilerStopped);
            if (run.exitCode != 0 || run.timedOut) {
                out = std::move(run.output);
                ninjaExit = run.exitCode;
                buildTimedOut = run.timedOut;
                reported = run.reported;
                scanFailed = true;
            }
        } else {
            auto scanEnv = nenv;
            scanEnv.emplace_back(std::string(mcpp::build::progress::kStartsEnv), "");
            scanEnv.emplace_back(std::string(mcpp::build::action_progress::kRootEnv), "");
            scanEnv.emplace_back(std::string(mcpp::build::action_progress::kFileEnv), "");
            auto cap = mcpp::run::execute(scan,{.env=scanEnv,.total=scanDeadline,.should_stop=compilerStopped});
            buildTimedOut=cap.timed_out;
            if (cap.exit_code != 0 || buildTimedOut) {
                out = std::move(cap.output);
                ninjaExit = cap.exit_code;
                scanFailed = true;
            }
        }
        stage("ninja-scan");
    }

    // A failed scan ends the build with its own output: the main pass would
    // run the failed step again and state its diagnostics a second time.
    const auto deadline =
        std::chrono::milliseconds(static_cast<long long>(opts.buildTimeoutSecs) * 1000);
    if (scanFailed) {
        // `out`, `ninjaExit`, `buildTimedOut` and `reported` are the scan's.
    } else if (report) {
        auto run = run_ninja_reporting(nargv, nenv, deadline, *report, opts.verbose,
                                       command_prefixes(flags, plan),
                                       mcpp::build::progress::PassKind::Work,compilerStopped);
        out = std::move(run.output);
        ninjaExit = run.exitCode;
        buildTimedOut = run.timedOut;
        reported = run.reported;
    } else {
        auto quietEnv = nenv;
        quietEnv.emplace_back(std::string(mcpp::build::progress::kStartsEnv), "");
            quietEnv.emplace_back(std::string(mcpp::build::action_progress::kRootEnv), "");
            quietEnv.emplace_back(std::string(mcpp::build::action_progress::kFileEnv), "");
        auto cap = mcpp::run::execute(nargv,{.env=quietEnv,.total=deadline,.should_stop=compilerStopped});
        buildTimedOut=cap.timed_out;
        out = std::move(cap.output);
        ninjaExit = cap.exit_code;
    }
    stage("ninja");
    if (compilerRun) {
        if (auto settled = compilerRun->finish(); !settled)
            return std::unexpected(BuildError{settled.error(), plan.outputDir});
    }
    bool ok = (ninjaExit == 0) && !buildTimedOut;
    const auto bmiRun = mcpp::buildopt::keep::run_end(plan.outputDir);
    for (auto const& line : mcpp::buildopt::keep::summary(bmiRun))
        mcpp::ui::info("note", line);
    if (bmiRun.objectsSame)
        mcpp::log::verbose("build", std::format("{} object(s) compiled to the bytes they had: not archived or linked again",
                                                bmiRun.objectsSame));
    // What the rebuild says of a module that is one file (SPEC-019 §6).
    if (ok && !bmiRun.changed.empty()) {
        namespace advice = mcpp::buildopt::advice;
        std::vector<advice::Unit> units;
        units.reserve(plan.compileUnits.size());
        for (auto const& cu : plan.compileUnits)
            units.push_back({cu.source.filename().string(), cu.providesModule, cu.imports,
                             cu.declaration == mcpp::modgraph::ModuleDeclaration::Implementation});
        for (auto const& c : advice::single_file_cascades(units, bmiRun.changed))
            if (advice::first_time(plan.outputDir, c.module)) mcpp::ui::info("note", advice::line(c));
    }
    // The edges this build ran, kept for the command (`mcpp test` writes them
    // into its run) and appended to MCPP_BUILD_RECORD's file.
    mcpp::build::progress::keep_ran(plan.state_dir(), logMark, usageFile, report);
    // Every package gets its final line before what the build has to say
    // after ninja: validations, advice, `Finished`.
    if (report) {
        report->finish(ok);
        if (ok) mcpp::build::progress::checking();
    }

    if (buildTimedOut) {
        // Report as a build failure with the partial ninja output attached —
        // the last edge ninja printed is the one that hung, which is the whole
        // point of having a deadline here.
        r.exitCode = 1;
        r.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0);
        // Under a report the failed steps were written as they failed, and
        // under --verbose every line was: only what is left is attached.
        std::string partial = !report ? out
            : reported || opts.verbose ? std::string{}
            : filter_ninja_output(out, command_prefixes(flags, plan));
        return std::unexpected(BuildError{
            std::format("build timed out after {}s", opts.buildTimeoutSecs),
            plan.outputDir / plan.graphFile, std::move(partial), /*timedOut=*/true});
    }

    r.exitCode = ok ? 0 : 1;
    r.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0);

    // What the edges that ran had to say on success (mcpp.build.advice): the
    // one reader both build paths call.
    if (ok) mcpp::build::advice::report_and_clear(plan.outputDir);

    if (ok) report_unmatched_exact_exports(plan);
    if (ok)
        if (auto refused = refuse_static_tls_image(plan))
            return std::unexpected(BuildError{*refused, plan.outputDir / plan.graphFile, {}});
    if (ok) {
        auto runtimeReport =
            mcpp::build::runtime_validation::validate_changed_artifacts(
                plan, runtimeBefore, link_inputs(plan, ninjaProgram, runtimeBefore));
        stage("runtime-validate");
        std::string runtimeFailure;
        std::filesystem::path runtimeFailureArtifact;
        for (auto const& checked : runtimeReport.artifacts) {
            using Status = mcpp::runtime::elf::RuntimeVerdict::Status;
            auto explanation = checked.verdict.explain();
            // `blocking()` rather than a state list: a proven payload mismatch
            // and a DT_NEEDED the artifact's own loader will never find are
            // both "this artifact is known bad", and enumerating them here is
            // how one of them gets forgotten.
            // A `DT_NEEDED` nothing answers is the closure's refusal as much
            // as one another file answers (design 2026-11-27 §4.1).
            if (checked.verdict.status == Status::Unresolvable)
                mcpp::build::refusal::record(mcpp::build::refusal::Code::RuntimeClosure);
            if (checked.verdict.blocking()) {
                if (runtimeFailure.empty()) {
                    runtimeFailureArtifact = checked.artifact;
                    runtimeFailure = std::move(explanation);
                } else if (!explanation.empty()) {
                    runtimeFailure += "\n" + explanation;
                }
            } else if (checked.verdict.status == Status::Inconclusive) {
                mcpp::diag::warning("build", std::format(
                    "runtime closure validation is inconclusive for {}{}{}",
                    checked.artifact.string(), explanation.empty() ? "" : ":\n",
                    explanation));
            }
        }
        // THE SURFACE THE ARTIFACT WALK CANNOT REACH.
        //
        // Everything above follows DT_NEEDED from an artifact. A library a
        // dependency published through `runtime.library_dirs` is there because
        // something will `dlopen` it, so no link-time edge names it and the
        // walk cannot arrive. Reported after the artifacts and never as a
        // failure: see `check_dlopen_surface` for why advisory is the right
        // severity.
        {
            auto surface =
                mcpp::build::runtime_validation::check_dlopen_surface(plan);
            std::vector<std::string> gaps;
            for (auto const& finding : surface.findings) {
                if (finding.dangling) continue;   // the machine's answer
                gaps.push_back(std::format("{} needs {}",
                                           finding.member.filename().string(),
                                           finding.soname));
            }
            if (!gaps.empty()) {
                std::string detail;
                for (auto const& gap : gaps) detail += "\n    " + gap;
                mcpp::diag::warning("build", std::format(
                    "{} of {} librar{} a dependency published for dlopen cannot "
                    "be loaded on this artifact's search path:{}\n"
                    // The plural agrees with the DENOMINATOR, which is what the
                    // sentence is about; agreeing with the numerator produced
                    // "1 of 16 library".
                    "  These are reached by dlopen, so no link edge names them "
                    "and the closure check above cannot see them. The program "
                    "links and runs until something asks for one, and then the "
                    "back end behind it is simply absent.\n"
                    "  Fix: the package that published the directory has to "
                    "carry the missing library too, or declare that it does "
                    "not serve it.\n"
                    "  Record: `runtime.dlopen_surface` in resolution.json "
                    "({} of {} examined).",
                    gaps.size(), surface.members, surface.members == 1 ? "y" : "ies",
                    detail, surface.walked, surface.members));
            }
        }
        if (!runtimeFailure.empty()) {
            return std::unexpected(BuildError{
                "runtime closure validation failed (proven Linux ELF defect)",
                runtimeFailureArtifact, std::move(runtimeFailure)});
        }
        // Rule E — the loader-tag contract, checked on what actually landed
        // and recorded in resolution.json.
        //
        // WARN-FIRST, on purpose, matching how the closure rules were rolled
        // out: the measurement behind the rule comes from one NVIDIA/X11/
        // x86_64 machine, and turning a gate hard on unverified hardware
        // stops builds that were fine. Collect real deviations first.
        for (auto const& finding :
             mcpp::build::runtime_validation::check_and_record_loader_tags(
                 plan, runtimeBefore)) {
            if (finding.status != mcpp::build::loader::TagFinding::Status::Violation)
                continue;
            mcpp::diag::warning("build", finding.explain());
        }
        stage("loader-tags");
        // Issue #519 — one library, one provider. Reported through `diag`
        // rather than `ui::warning` so that `--strict` promotes it in the one
        // place that policy lives, and so the record is deduplicated across
        // the several images a workspace build produces.
        //
        // NOT an error by default. The arrangement it detects exists in the
        // wild in artifacts nobody considers broken (/usr/bin/git exports its
        // own `error` over glibc's), and mcpp's own `kind = "shared"`
        // dependencies can produce a benign near-miss, so a hard gate on its
        // first release would stop builds that are fine.
        for (auto const& finding :
             mcpp::build::runtime_validation::check_symbol_provision(
                 plan, runtimeBefore)) {
            if (!finding.report.actionable()) continue;
            mcpp::diag::degraded(
                "build/symbol-provision",
                finding.report.explain(finding.artifact.filename().string()),
                "the shared library's own copy of those symbols is never "
                "called; it runs against the definitions inside this "
                "executable instead",
                "see docs/05 `[build] dependency_linkage`");
        }
        stage("symbol-provision");
        // Under a report the lines were printed as ninja wrote them.
        if (opts.verbose && !report && !out.empty())
            mcpp::ui::block(out);
        std::set<std::string> want(opts.ninjaTargets.begin(), opts.ninjaTargets.end());
        for (auto& lu : plan.linkUnits) {
            if (!want.empty() && !want.contains(lu.output.generic_string())) continue;
            r.producedArtifacts.push_back(plan.outputDir / lu.output);
            for (auto const& alias : lu.runtimeAliases) {
                r.producedArtifacts.push_back(plan.outputDir / alias);
            }
        }
    } else {
        auto prefixes = command_prefixes(flags, plan);
        // What was reported as it happened is not repeated: a failed step's
        // diagnostics (default output), or every line (--verbose).
        auto diagnostics = reported || (report && opts.verbose) ? std::string{}
                         : opts.verbose ? out : failure_diagnostics(out, prefixes, ninjaExit, ninjaProgram);
        // Appended here as well as on the fast path (execute.cppm): the two
        // paths report failure through different channels, and advice attached
        // to only one of them would appear or not depending on whether
        // build.ninja happened to be up to date — which is exactly the kind of
        // "same decision in two places" this codebase keeps paying for.
        diagnostics += link_failure_advice(out);
        {
            std::vector<std::pair<std::string, std::string>> starts;
            for (auto const& lu : plan.linkUnits)
                if (!lu.start.empty()) starts.emplace_back(lu.start, lu.startFrom);
            diagnostics += start_failure_advice(out, starts);
        }
        // mcpp#662: named precisely here, where `plan.targetSide` is resolved
        // — the fast path (execute.cppm) calls the same function with no name
        // and gets the degraded-but-still-correct form.
        // Only when the C library IS the graph's: a native build on a managed
        // C library carries the same `-nostdlibinc` (D3, LLVM 23.1.3 Part 3).
        if (plan.targetSide.cAbi.fromGraph())
            diagnostics += graph_c_library_isolation_advice(
                out, plan.targetSide.cAbi.interfaceName, plan.targetSide.cAbi.impl);
        // A compiler that does not support coroutines on its MSVC ABI.
        diagnostics += mcpp::toolchain::msvc_coroutines::advice(out);
        // #696: an unanswered `-l` on a link with the empty graph sysroot.
        diagnostics += graph_link_library_advice(
            out, plan.targetSide.cAbi.interfaceName, plan.targetSide.cAbi.impl);
        // #690: read from the plan here and from the sidecar on the fast path.
        diagnostics += consumer_include_scope_advice(out, root_include_dirs_of(plan));
        if (plan.targetSide.cAbiDecl)
            diagnostics += c_abi_absent_facility_advice(
                out, plan.targetSide.cAbi.interfaceName,
                plan.targetSide.cAbiDecl->absent);
        // (the fast path reads the same list from the sidecar this build
        // wrote beside build.ninja — see `write_c_abi_absent_sidecar`)
        report_buildopt_failure(plan.outputDir, plan.state_dir(), out);
        BuildError failure{"build failed", plan.outputDir / plan.graphFile,
                           std::move(diagnostics)};
        failure.reported = reported;
        failure.rawOutput = out;
        return std::unexpected(std::move(failure));
    }
    return r;
}

// WHICH NINJA A BUILD RUNS (mcpp#875). The one beside the compiler's provider
// package, where the toolchain came from a provider; else the one mcpp
// installed into its own home when it was first initialised; else whichever
// PATH holds. The second was not asked before 2026.11, so a toolchain named by
// a path outside every provider (`MCPP_TOOLCHAIN=path:...`, MSYS2's GCC) fell
// through to PATH, and a machine whose PATH held no ninja failed with "cannot
// start 'ninja'" while mcpp's own sat installed. `MCPP_NINJA`, which a build
// program sees, is this function's answer too.
std::string ninja_program_for(const mcpp::toolchain::Toolchain& tc) {
    auto ninja_name = std::string("ninja") + std::string(mcpplibs::os::conventions().exe_suffix);
    // The machine's, when the run allows it (`[build] allow_host_tools`,
    // design 2026-11-21 §3.3); the build has said so once.
    if (mcpp::effects::host_tool_allowed("ninja"))
        if (auto host = mcpp::invocation::which(ninja_name)) return host->string();
    // A store that holds several versions answers with the pinned one
    // (mcpp#945): a scan of the versions answers in directory order, and the
    // pin is the version that carries the correction of ninja-build/ninja#2662.
    auto pinned = [&](const std::filesystem::path& versionDir) {
        std::error_code ec;
        auto p = versionDir.parent_path() / std::string(mcpp::provider::kNinjaVersion) / ninja_name;
        return std::filesystem::is_regular_file(p, ec) ? p : versionDir / ninja_name;
    };
    if (auto nb = mcpp::provider::beside_binary(tc.binaryPath, "ninja", ninja_name))
        return pinned(nb->parent_path()).string();
    if (auto home = mcpp::provider::in_home_store("ninja", ninja_name)) {
        std::error_code ec;
        if (auto p = pinned(*home); std::filesystem::is_regular_file(p, ec)) return p.string();
    }
    return "ninja";
}

// The places `ninja_program_for` looked, for the sentence that says none of
// them held a ninja (mcpp#875).
std::string ninja_not_found_advice(const mcpp::toolchain::Toolchain& tc) {
    std::string where = std::format("\n         beside the compiler's provider package ({})",
                                    tc.binaryPath.parent_path().generic_string());
    if (auto store = mcpp::provider::home_store())
        where += std::format("\n         in mcpp's home ({})", store->generic_string());
    where += "\n         on PATH";
    return std::format(
        "no ninja was found; it was looked for{}\n"
        "       mcpp installs one into its home whenever it runs online, so a run "
        "without --offline installs it; or put a ninja on PATH",
        where);
}

std::unique_ptr<Backend> make_ninja_backend() {
    return std::make_unique<NinjaBackend>();
}

// The module maps of the units that reach a BMI below its provider's directory
// (B1). The key in a file's name is a hash of the relative paths the file
// holds, so it is the same in every build directory. The argument file also
// holds the build directory's absolute path, so a file is written whenever
// what it holds differs from what is there: a build directory that was moved
// or restored at another path would otherwise keep pointing at the old one.
void write_module_maps(const BuildPlan& plan) {
    const bool msvc = msvc_module_spelling(plan);
    auto write_if_changed = [](const std::filesystem::path& path, const std::string& text) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            std::ifstream in(path, std::ios::binary);
            if (std::string(std::istreambuf_iterator<char>(in), {}) == text) return;
        }
        // Written whole: its name is its content's, so two plans that write one
        // write the same bytes, and a compiler never reads half of it.
        std::filesystem::create_directories(path.parent_path(), ec);
        auto tmp = path;
        tmp += std::format(".{:x}", std::random_device{}());
        { std::ofstream(tmp, std::ios::binary | std::ios::trunc) << text; }
        std::filesystem::rename(tmp, path, ec);
        if (ec) std::filesystem::remove(tmp, ec);
    };
    for (auto const& [key, scope] : plan.moduleScopes) {
        write_if_changed(plan.outputDir / scope.mapFile, scope.content);
        if (!scope.argsFile.empty())
            write_if_changed(plan.outputDir / scope.argsFile,
                             module_map_arguments(scope.arguments, msvc));
    }
    // The plan that writes the maps names the instances this configuration
    // uses now (design 2026-11-19 §11.1); the others age in `instances.tsv`.
    std::vector<std::string> used;
    for (auto const& [pkg, dir] : plan.instanceDirs) used.push_back(dir);
    record_instances(plan.outputDir, used, !plan.stateDir.empty());
}

void report_failed_drive(const BuildError& error) {
    if (!error.reported) mcpp::ui::error(error.message);
    mcpp::ui::block(error.diagnosticOutput);
}

}  // namespace mcpp::build
