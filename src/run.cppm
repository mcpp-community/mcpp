// mcpp.run — every program mcpp starts, and how mcpp ends when it is asked to.
//
// One launcher over mcpplibs.os (design 2026-10-26 §25.5): a program is named
// by an argument vector, receives this invocation's environment (mcpp.invocation)
// with the caller's additions, runs in a unit of its own that ends with mcpp,
// and is read, bounded and stopped as the caller asks. A command interpreter is
// started only for a command that is one by nature -- a `[hooks]` command, a
// toolchain's environment script -- through `shell`.
//
// THERE ARE NO SIGNAL HANDLERS. mcpplibs.os takes the requests to end over
// (SIGINT, SIGTERM, SIGHUP; a console's control events) and sets a word; a
// watcher thread waits on it, ends the units of every program mcpp is running,
// writes the files an interrupt leaves, runs the registered cleanups and then
// ends mcpp as the request would have. A write to a closed standard output is
// refused rather than fatal; `end_for_closed_output` ends mcpp in the same
// order and then as the system ends such a program (SIGPIPE, 141 to a shell).
export module mcpp.run;

import std;
import mcpplibs.os.process;
export import mcpplibs.os.text;
import mcpplibs.os.fs;
import mcpp.invocation;

export namespace mcpp::run {

// Variables added to a started program's environment (a value replaces
// whatever the variable held).
using Env = std::vector<std::pair<std::string, std::string>>;

struct RunResult {
    int         exit_code = 0;
    std::string output;
    std::string error_output;        // Streams::output_error_kept: its standard error
    bool        timed_out = false;   // a bound or `should_stop` ended it
    int         spawn_error = 0;     // errno-style when it could not be started, else 0
    std::string spawn_detail;        // then the system's own account, beside the classification
};

// ─── This process ────────────────────────────────────────────────────────

// Called once, first thing in main: the requests to end are taken over and
// the watcher is started.
void install();

// The files an interrupt leaves (design 2026-10-26 §5.4): when a request ends
// mcpp, each `(path, content)` replaces its file, through a temporary name
// beside it and a rename, after the programs mcpp started are ended. Setting
// replaces the previous set.
void set_interrupt_files(const std::vector<std::pair<std::filesystem::path, std::string>>& files);

// True once mcpp has begun to end at a request or a closed output. A record
// written from then on would replace the one the request leaves, so a writer
// of the files above writes nothing while it is true.
bool ending();
void clear_interrupt_files();

// The end of main: a request that arrived while the command ran ends mcpp as
// the request asks (130, 143 to a shell), once the watcher has finished --
// not with the command's own status, which is often the failure of the
// programs the watcher ended. Returns when there was no request.
void end_if_requested();

// A cleanup the watcher runs before mcpp ends at a request (a terminal's mode
// restored). Returns its handle for `remove_cleanup`.
int add_cleanup(std::function<void()> cleanup);
void remove_cleanup(int handle);

// mcpp's own standard output has no reader: the programs it started are ended,
// the interrupt files written, the cleanups run, and mcpp ends as the system
// ends such a program. Returns only where the system has no such ending
// (Windows), where mcpp goes on as its writes are refused.
void end_for_closed_output();

// ─── Starting a program ──────────────────────────────────────────────────
//
// A SPAWN FAILURE IS REPORTED EXACTLY ONCE AND NEVER DROPPED (#544). When the
// program could not be started a launcher returns 127 and either stores an
// errno-style code in `*spawn_error` (ENOENT, EACCES, ENOEXEC, EINVAL, ENOMEM,
// EISDIR, ENOTDIR, ENOTSUP, E2BIG, else EIO) -- the system's own account in a
// captured result's `spawn_detail` -- and prints nothing, because a caller that
// asked owns the report, or, with
// `spawn_error == nullptr`, reports it itself -- on stderr for the launchers
// that inherit it, into `output` for the capturing ones. `*spawn_error` is 0
// whenever the program was started, whatever it then did.

// The program on mcpp's standard streams, in a unit of its own; its exit code
// (128 + the signal that ended it, as a shell reports it).
int run_exec(const std::vector<std::string>& argv, const Env& extraEnv = {},
             int* spawn_error = nullptr);

// THE PROGRAM A USER RUNS (`mcpp run`): mcpp becomes it (POSIX: its image
// replaced), so it owns the terminal, its signals and its exit status as it
// would if the shell had started it. Returns only when it could not be
// started: 127, under the contract above. Elsewhere the program is started in
// a unit bound to mcpp, a request to end mcpp is passed on to it, and mcpp ends
// with its status.
int run_foreground(const std::vector<std::string>& argv, const Env& extraEnv = {},
                   int* spawn_error = nullptr);

// Its standard output and standard error together, in the order written.
RunResult capture_exec(const std::vector<std::string>& argv, const Env& extraEnv = {},
                       std::string_view cwd = {}, int* spawn_error = nullptr);

// A PROGRAM PROBE: its standard output only, an empty standard input, its
// standard error discarded. A program that cannot be started yields 127 and
// EMPTY output: a probe parses what it captured.
RunResult capture_stdout(const std::vector<std::string>& argv, const Env& extraEnv = {},
                         int* spawn_error = nullptr);
// capture_stdout for a host tool: the target's loader search variable is not
// given to it (a target program's LD_LIBRARY_PATH poisons system tools).
RunResult capture_host_tool_stdout(const std::vector<std::string>& argv);
// capture_exec for a host tool.
RunResult capture_host_tool(const std::vector<std::string>& argv, const Env& extraEnv = {});

// How a program ended, by its exit code, as the words that follow its name. An
// exception of Windows (an NTSTATUS, 0xC0000000 and above) and a signal (128 plus
// its number) are named: neither leaves a message of its own.
std::string ended_how(int exit_code);

// Bounded: the unit is ended once `deadline` passes and `*timed_out` is set. A
// zero deadline is no bound.
int run_exec_deadline(const std::vector<std::string>& argv, const Env& extraEnv,
                      std::chrono::milliseconds deadline, bool* timed_out,
                      int* spawn_error = nullptr);
RunResult capture_exec_deadline(const std::vector<std::string>& argv, const Env& extraEnv,
                                std::chrono::milliseconds deadline, bool* timed_out,
                                std::string_view cwd = {}, int* spawn_error = nullptr);

// Each line of the program's output (both streams, without the line end) to
// `on_line` as it arrives; a line the program did not end arrives after it
// does. Its input is empty, and `deadline` bounds the run (zero: no bound).
// Returns the exit code. The general form, with an idle bound, a stop
// condition and carriage returns as line ends, is `execute`.
int stream_exec(const std::vector<std::string>& argv, const Env& extraEnv,
                std::chrono::milliseconds deadline,
                const std::function<void(std::string_view line)>& on_line, bool* timed_out,
                int* spawn_error = nullptr);

// ─── Any program, as the caller states ───────────────────────────────────

// What a started program reads.
enum class Input { none, inherit };
// Where its two output streams go: mcpp's own (inherit); read together
// (merged); its standard output read and its standard error discarded
// (output: a probe); its standard output read and its standard error on
// mcpp's (output_error_shown); both read, apart (output_error_kept: an output
// parsed as records, whose errors only a failure reports); nowhere (discard).
enum class Streams { inherit, merged, output, output_error_shown, output_error_kept, discard };

struct Options {
    Env                       env;                    // additions; a value replaces
    std::vector<std::string>  unset;                  // variables it does not receive
    std::string               cwd;                    // empty: mcpp's
    bool                      host_tool = false;      // the target's loader search variable withheld
    Input                     input = Input::none;
    Streams                   streams = Streams::merged;
    std::chrono::milliseconds total{0};               // zero: no bound
    std::chrono::milliseconds idle{0};                // zero: no bound
    // Each line of the read output as it arrives, instead of `output`.
    std::function<void(std::string_view line)> on_line;
    bool                      split_on_cr = false;
    std::function<bool()>     should_stop;
    // A program that could not be started is reported (into `output` when it
    // is read with its errors, else on stderr) unless the caller owns the
    // report; `spawn_error` is set either way.
    bool                      report_spawn_failure = true;
    // The arguments given as one string after the program's name (Windows):
    // `Shell::one_string`, for the command interpreter.
    bool                      one_string = false;
    // An explicitly declared unit whose registration precedes this start.
    // Its owner retains the unit until retirement and final bookkeeping.
    mcpplibs::os::process::owned_unit* declared_unit = nullptr;
    // THE ENCODING OF THE PROGRAM'S TEXT (design 2026-11-19 §20 T2). mcpp's
    // text is UTF-8; a program that writes another is read as UTF-8 here, each
    // line and the kept output alike, where its bytes enter mcpp. `console`:
    // the convention of the cl.exe toolchain's programs (mcpplibs.os.text).
    mcpplibs::os::text::encoding text = mcpplibs::os::text::encoding::utf8;
};
RunResult execute(const std::vector<std::string>& argv, const Options& options = {});

// The environment `execute` gives a program started with `options`, over mcpp's own: this
// invocation's statements, the inherited loader search paths made safe, and the options' additions
// and removals. For work that is not a started program -- a library mcpp links, which states it
// for the programs it starts.
std::vector<std::pair<std::string, std::optional<std::string>>> started_environment(const Options& options);

// ─── A command for the command interpreter ───────────────────────────────

// The argument vector that runs `command` through the host's interpreter:
// `<sh> -c <command>` on POSIX (/bin/sh, else Android's /system/bin/sh, else
// $PREFIX/bin/sh), `cmd.exe /d /s /c "<command>"` on Windows, given to it as one
// string (mcpplibs.os `one_string`) so that its own grammar reads the command.
struct Shell {
    std::vector<std::string> argv;
    bool one_string = false;
    // Why the command is not started (`composed` where there is no shell); empty: it is.
    std::string refused;
};
Shell shell(std::string_view command);

// WHETHER THE COMMAND LINES mcpp COMPOSES ARE STARTED WITHOUT A SHELL (SPEC-013 §4.3): on a host that starts images
// itself, which has none. Decided here for every place that starts such a line and for the forms they are written
// in. `MCPP_NO_SHELL=1` is the same on a host that has one, by which a whole build is held to the rule there.
bool starts_without_a_shell();

// A command line mcpp composed itself: `shell`, or without one its words, started directly.
Shell composed(std::string_view command);

// The argument vector that runs a build rule's command as ninja runs it: `shell` on POSIX; on
// Windows the line CreateProcess is given, its first word the program and the rest read by the
// program's own argument rules, with no command interpreter between, whose line ends at 8191
// characters (mcpp.build.cmdlimits; measured: a split module compile's 8965-character line,
// `The command line is too long.`).
Shell rule_command(std::string_view command);

// ─── Many programs side by side ──────────────────────────────────────────

// The commands of a build graph, each given and read as `execute` does for its one, by the one
// thread that calls `wait`: the system reports what a program wrote and that it ended
// (mcpplibs.os.event), so none has a thread of its own and none is asked whether it still runs.
//
// WHAT A PROGRAM LEAVES RUNNING LIVES AS LONG AS THIS OBJECT. One command's helper serves the
// others: a linker starts `mspdbsrv.exe`, and the linkers beside it use that one, also where it holds
// the first one's output open (on Windows it inherits the handle). A system that ends what a program
// left when the program is let go (Windows) has them all let go together, at the end.
class Programs {
public:
    // Of `common`: the environment and the directory each is started with.
    explicit Programs(const Options& common);
    ~Programs();   // as `end`
    Programs(const Programs&) = delete;
    Programs& operator=(const Programs&) = delete;

    // `ended` is given, by a later `wait`, what `execute` returns.
    void start(const Shell& command, std::function<void(RunResult)> ended);
    // Until something a program did has arrived, and no longer than `bound`.
    void wait(std::chrono::milliseconds bound);
    // The programs that still run are ended, and nobody is given their results.
    void end();

private:
    struct State;
    std::unique_ptr<State> state_;
};

// A command line mcpp composed as text (`composed`): both its streams read as one, an empty standard input.
RunResult capture_shell(std::string_view command, const Env& extraEnv = {},
                        mcpplibs::os::text::encoding text = mcpplibs::os::text::encoding::utf8);

// A user-authored command (`[hooks]`) on mcpp's streams, in `cwd`, bounded.
// 127 when the interpreter could not be started.
int run_shell_deadline(std::string_view command, std::string_view cwd,
                       std::chrono::milliseconds deadline, bool* timed_out);
// A command captured with additions to its environment, bounded: a toolchain's
// environment script, which only the interpreter can run.
RunResult capture_shell_deadline(std::string_view command, const Env& extraEnv,
                                 std::chrono::milliseconds deadline, bool* timed_out,
                                 std::string_view cwd = {});

// ─── A command mcpp owns for longer than one call (#496) ─────────────────
//
// A project `[hooks] during_build` command is owned for the length of the
// BUILD: started here, polled while the build runs, stopped afterwards, and
// ended with mcpp if a request ends mcpp first. Its unit is the command and
// everything it starts: the command is user-authored shell, so the thing that
// must end is a tree.
struct BackgroundCommand {
    bool ok = false;
    std::shared_ptr<void> state;   // opaque
};
BackgroundCommand start_shell_background(std::string_view command, std::string_view cwd,
                                         bool inheritStdio);
// True while it runs. When it has ended and `exitCode` is given, the code is
// written there.
bool background_running(const BackgroundCommand& child, int* exitCode = nullptr);
// Asked to end, `grace` given, then its unit ended.
void stop_background(const BackgroundCommand& child, std::chrono::milliseconds grace);
// Ended with mcpp at a request (the watcher's registry), from now on / no more.
void guard_background_on_signal(const BackgroundCommand& child);
void clear_background_guard(const BackgroundCommand& child);

} // namespace mcpp::run

module :private;

import mcpplibs.mwrap.libc;
import mcpplibs.os.platform;
import mcpplibs.os.error;
import mcpplibs.os.env;
import mcpplibs.os.event;
import mcpplibs.os.interrupt;
import mcpp.build.command_line;
import mcpp.runtime.launch_env;
import mcpp.toolchain.platform;
import mcpp.toolchain.target_rows;
import mcpp.toolchain.triple;

// mcpp.run over mcpplibs.os: the launcher, the registry of running programs,
// and the watcher that ends mcpp at a request.

namespace libc = mcpplibs::mwrap::libc::macros;

namespace mcpp::run {

namespace {

namespace os = mcpplibs::os;
using Process = os::process::process;

// ─── What the watcher ends, writes and runs ──────────────────────────────

std::mutex g_live;
std::set<Process*>& live() {
    static std::set<Process*> s;
    return s;
}

std::mutex g_files;
std::vector<std::pair<std::filesystem::path, std::string>>& interrupt_files() {
    static std::vector<std::pair<std::filesystem::path, std::string>> f;
    return f;
}

std::mutex g_cleanups;
int g_next_cleanup = 0;
std::map<int, std::function<void()>>& cleanups() {
    static std::map<int, std::function<void()>> c;
    return c;
}

std::atomic<bool> g_finishing{false};
// mcpp has become the program `run_foreground' started: a request to end is that program's.
std::atomic<bool> g_handedOver{false};

// A started program, ended with mcpp at a request for as long as this lives.
// One that ends while mcpp ends at a request (it was asked to, below) leaves
// nothing of its unit: what it started is ended with it, as it would have
// been had the program still run when the request's moment was over.
struct Registered {
    Process* p;
    explicit Registered(Process* q) : p(q) { std::lock_guard g(g_live); live().insert(p); }
    ~Registered() {
        if (g_finishing.load()) p->end_unit();
        std::lock_guard g(g_live);
        live().erase(p);
    }
    Registered(const Registered&) = delete;
    Registered& operator=(const Registered&) = delete;
};

// Everything mcpp owes before it ends at a request or a closed output, once.
// A second caller returns when the first has finished: what it ends then is
// the state the request left. A cleanup that reaches it again from within (a
// terminal's mode restored onto an output with no reader) returns at once.
std::once_flag g_finished;
thread_local bool t_finishing = false;
void finish_once() {
    t_finishing = true;
    g_finishing.store(true);
    // The files first: what the request leaves is the state the build was in
    // when it arrived. A program ended below wakes the thread that waited on
    // it, and what that thread then records is not written (`ending`).
    {
        std::lock_guard g(g_files);
        for (auto const& [path, content] : interrupt_files())
            (void)os::fs::write_atomic(path, content);
    }
    // A REQUEST FIRST, THEN THE END. A program asked to end ends what it
    // started: ninja ends each command it started, in a process group of the
    // command's own, which ending ninja's unit outright does not reach, and a
    // Ctrl-C left them running (a prepare action alive 3 s after mcpp ended,
    // e2e 845). Each program is asked, the programs are given a moment to
    // end, and what still runs is then ended with its unit.
    {
        std::lock_guard g(g_live);
        for (auto* p : live()) p->terminate();
    }
    const auto grace = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    for (;;) {
        {
            std::lock_guard g(g_live);
            if (live().empty()) break;
        }
        if (std::chrono::steady_clock::now() >= grace) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    {
        std::lock_guard g(g_live);
        for (auto* p : live()) { p->end_unit(); p->kill(); }
    }
    std::vector<std::function<void()>> todo;
    {
        std::lock_guard g(g_cleanups);
        for (auto& [k, f] : cleanups()) todo.push_back(f);
    }
    for (auto& f : todo) f();
}
void finish() {
    if (t_finishing) return;
    std::call_once(g_finished, finish_once);
}

// ─── The launcher ────────────────────────────────────────────────────────

enum class Output { inherit, merged, stdout_only, stdout_err_shown, stdout_err_kept, discard };

struct Spec {
    std::vector<std::string> argv;
    Env env;
    std::vector<std::string> unset;
    bool hostTool = false;
    std::string cwd;
    Output out = Output::inherit;
    bool nullInput = false;
    std::chrono::milliseconds total{0}, idle{0};
    const std::function<void(std::string_view)>* onLine = nullptr;
    bool splitOnCr = false;
    const std::function<bool()>* shouldStop = nullptr;
    bool oneString = false;
    os::process::owned_unit* declaredUnit = nullptr;
};

struct Outcome {
    int exit_code = 127;
    std::string output;
    std::string error_output;
    bool timed_out = false;
    int spawn_error = 0;            // errno-style; 0 when started
    std::string spawn_message;
    std::string spawn_detail;       // the system's own account: what was done, and its code
};

// The errno a caller classifies a refused start by (ENOENT, EACCES, ENOEXEC).
int errno_of(os::errc c) {
    switch (c) {
        case os::errc::not_found:     return static_cast<int>(std::errc::no_such_file_or_directory);
        case os::errc::permission:    return static_cast<int>(std::errc::permission_denied);
        case os::errc::not_program:   return static_cast<int>(std::errc::executable_format_error);
        case os::errc::invalid:       return static_cast<int>(std::errc::invalid_argument);
        case os::errc::no_memory:     return static_cast<int>(std::errc::not_enough_memory);
        case os::errc::is_directory:  return static_cast<int>(std::errc::is_a_directory);
        case os::errc::not_directory: return static_cast<int>(std::errc::not_a_directory);
        case os::errc::not_supported: return static_cast<int>(std::errc::not_supported);
        case os::errc::too_large:     return static_cast<int>(std::errc::argument_list_too_long);
        // At a start, the system refused it for the size of what it was given
        // (openkal 0.26, clause 7.6).
        case os::errc::no_space:      return static_cast<int>(std::errc::argument_list_too_long);
        default:                      return static_cast<int>(std::errc::io_error);
    }
}

// What the system said, beside the classification: the operation and the
// object (`context`) and the kernel layer's own value, which a classification
// of "error 5" (EIO) would otherwise hide.
std::string detail_of(const os::error& e) {
    return e.native != 0 ? std::format("{} (native {})", e.message(), e.native) : e.message();
}

std::string spawn_failure(std::string_view program, int error, std::string_view detail = {}) {
    return std::format("cannot start '{}' (error {}): {}{}{}\n", program, error,
                       std::generic_category().message(error), detail.empty() ? "" : "; ", detail);
}

// A START REFUSED FOR ITS SIZE (design 2026-11-19 §9.2): the two vectors'
// counts and bytes, which is what a caller acts upon, and the reason token.
// Before openkal 0.26 this read "Cannot allocate memory" at 512 elements, a
// bound of the kernel layer and not of the system (520 `[build] defines`).
std::string too_large_failure(std::string_view program, std::span<const std::string> args,
                              const std::vector<std::pair<std::string, std::optional<std::string>>>& changes) {
    std::size_t argumentBytes = program.size() + 1;
    for (auto const& a : args) argumentBytes += a.size() + 1;
    std::map<std::string, std::string> environment;
    for (auto const& entry : os::env::variables()) {
        const auto eq = entry.find('=');
        environment[entry.substr(0, eq)] = eq == std::string::npos ? std::string{} : entry.substr(eq + 1);
    }
    for (auto const& [k, v] : changes) {
        if (v) environment[k] = *v;
        else environment.erase(k);
    }
    std::size_t variableBytes = 0;
    for (auto const& [k, v] : environment) variableBytes += k.size() + v.size() + 2;
    return std::format("cannot start '{}': the request is larger than the system admits ({} arguments, "
                       "{} bytes; {} variables, {} bytes) [spawn-too-large]\n"
                       "  Give the program fewer or shorter arguments (a response file, `@file`), or "
                       "a smaller environment.\n",
                       program, args.size() + 1, argumentBytes, environment.size(), variableBytes);
}

// The environment a started program receives: this invocation's statements,
// the inherited loader search paths without mcpp's private glibc (an outer
// `mcpp run` points them at a payload a host tool must not load), and the
// caller's additions, which win.
std::vector<std::pair<std::string, std::optional<std::string>>> child_env(const Env& extra, bool hostTool,
                                                                         const std::vector<std::string>& unset = {}) {
    auto env = mcpp::invocation::overrides();
    auto stated = [&](std::string_view key) {
        for (auto& [k, v] : env) if (k == key) return true;
        for (auto& [k, v] : extra) if (k == key) return true;
        return false;
    };
    for (std::string_view key : { std::string_view("LD_LIBRARY_PATH"), std::string_view("DYLD_LIBRARY_PATH") }) {
        if (stated(key)) continue;
        if (auto v = os::env::get(key)) {
            auto cleaned = mcpp::runtime::launch_env::strip_private_glibc(*v);
            env.emplace_back(std::string(key), cleaned.empty() ? std::nullopt
                                                               : std::optional<std::string>(cleaned));
        }
    }
    if (hostTool)
        if (auto key = mcpp::runtime::launch_env::host_tool_runtime_library_path_key(); !key.empty())
            env.emplace_back(std::move(key), std::nullopt);
    for (auto& [k, v] : extra) env.emplace_back(k, v);
    for (auto& k : unset) env.emplace_back(k, std::nullopt);
    return env;
}

// A bare name looked for on this invocation's PATH, which mcpp may have
// stated; a name with a separator is taken as written.
std::optional<std::filesystem::path> program_of(const std::string& name) {
    if (os::fs::names_a_place(name)) return std::filesystem::path(name);
    return mcpp::invocation::which(name);
}

// A SCRIPT THIS MACHINE STARTS THROUGH ITS COMMAND INTERPRETER (the system
// table's `command-scripts`), given an argument the interpreter would read as
// syntax: the refusal, or empty. Decided before the start, so the argument is
// neither rewritten nor run as a command (design 2026-11-15 R2, A3).
std::string command_script_refusal(const std::filesystem::path& program, std::span<const std::string> args) {
    auto const* sys = mcpp::toolchain::target::find_system(mcpp::toolchain::platform::name());
    if (!sys || sys->commandScripts.empty()) return {};
    auto ext = program.extension().string();
    for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (std::ranges::find(sys->commandScripts, std::string_view(ext)) == sys->commandScripts.end()) return {};
    auto problem = mcpp::build::command_line::command_script_problem(args);
    if (problem.empty()) return {};
    return std::format("cannot start '{}': {}; a {} file is started through the command interpreter, and the "
                       "argument is refused rather than rewritten. Start a program (.exe) instead, or pass the "
                       "value another way (a file, an environment variable).\n",
                       program.string(), problem, ext);
}

// Lines of `acc` up to its last line end, to `on_line`, without the ends.
void deliver_lines(std::string& acc, const std::function<void(std::string_view)>& on_line, bool splitOnCr,
                   bool all) {
    std::size_t start = 0;
    for (std::size_t i = 0; i < acc.size(); ++i) {
        const bool lf = acc[i] == '\n';
        const bool cr = splitOnCr && acc[i] == '\r' && i + 1 < acc.size() && acc[i + 1] != '\n';
        if (!lf && !cr) continue;
        std::string_view line(acc.data() + start, i - start);
        while (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        on_line(line);
        start = i + 1;
    }
    acc.erase(0, start);
    if (all && !acc.empty()) {
        std::string_view line(acc);
        while (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty()) on_line(line);
        acc.clear();
    }
}

using Environment = std::vector<std::pair<std::string, std::optional<std::string>>>;

// The program of `s` started with `env`, or the outcome that says why it was not.
std::expected<Process, Outcome> started(const Spec& s, Environment env) {
    const auto refused = [](int error, std::string message, std::string detail = {}) {
        return std::unexpected(Outcome{ .spawn_error = error, .spawn_message = std::move(message),
                                        .spawn_detail = std::move(detail) });
    };
    if (s.argv.empty()) return std::unexpected(Outcome{});
    const auto program = program_of(s.argv.front());
    if (!program) return refused(2, spawn_failure(s.argv.front(), 2));
    os::process::spawn_options o;
    o.program = *program;
    o.argv0 = s.argv.front();
    o.args.assign(s.argv.begin() + 1, s.argv.end());
    if (auto why = command_script_refusal(*program, o.args); !why.empty())
        return refused(static_cast<int>(std::errc::invalid_argument), std::move(why));
    o.cwd = s.cwd;
    o.env = std::move(env);
    o.in = s.nullInput ? os::process::stdio::null : os::process::stdio::inherit;
    switch (s.out) {
        case Output::inherit:     o.out = os::process::stdio::inherit; o.err = os::process::stdio::inherit; break;
        case Output::merged:      o.out = os::process::stdio::pipe;    o.err = os::process::stdio::output;  break;
        case Output::stdout_only: o.out = os::process::stdio::pipe;    o.err = os::process::stdio::null;    break;
        case Output::stdout_err_shown: o.out = os::process::stdio::pipe; o.err = os::process::stdio::inherit; break;
        case Output::stdout_err_kept:  o.out = os::process::stdio::pipe; o.err = os::process::stdio::pipe;    break;
        case Output::discard:     o.out = os::process::stdio::null;    o.err = os::process::stdio::null;    break;
    }
    o.own_unit = s.declaredUnit == nullptr;
    o.declared_unit = s.declaredUnit;
    o.bound_lifetime = true;
    o.one_string = s.oneString;
    auto p = Process::spawn(o);
    if (p) return std::move(*p);
    const int error = errno_of(p.error().code);
    auto detail = detail_of(p.error());
    auto message = p.error().code == os::errc::no_space ? too_large_failure(s.argv.front(), o.args, o.env)
                                                        : spawn_failure(s.argv.front(), error, detail);
    return refused(error, std::move(message), std::move(detail));
}

// A program that has ended may leave one behind holding its output open: what arrives in this
// moment is read, then the program is over. `launch` ends the rest of its unit with it.
constexpr auto kLeftBehind = std::chrono::milliseconds(500);

Outcome launch(const Spec& s) {
    auto p = started(s, child_env(s.env, s.hostTool, s.unset));
    if (!p) return std::move(p.error());
    Outcome out;
    Registered guard(&*p);
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    auto lastOutput = start;
    bool stop = false;
    const bool keepErr = s.out == Output::stdout_err_kept;
    const bool captured = s.out == Output::merged || s.out == Output::stdout_only
        || s.out == Output::stdout_err_shown || keepErr;
    auto should_stop = [&](bool check_idle = true) {
        const auto now = clock::now();
        return (s.total.count() > 0 && now - start >= s.total)
            || (check_idle && captured && s.idle.count() > 0 && now - lastOutput >= s.idle)
            || (s.shouldStop && *s.shouldStop && (*s.shouldStop)());
    };
    bool errDone = !keepErr;
    // The error stream, read as it arrives so that a program writing much of
    // it is never stopped on a full pipe while its output is read.
    auto drain_error = [&](std::chrono::milliseconds wait) {
        if (errDone) return;
        auto e = p->read_error_for(wait);
        if (!e) { errDone = true; return; }
        if (!e->has_value()) return;
        if ((*e)->empty()) { errDone = true; return; }
        lastOutput = clock::now();
        out.error_output += **e;
    };
    if (captured) {
        std::string acc;
        std::optional<clock::time_point> endedAt;
        auto consume_output = [&](std::string_view chunk) {
            lastOutput = clock::now();
            if (s.onLine) {
                acc += chunk;
                deliver_lines(acc, *s.onLine, s.splitOnCr, false);
            } else {
                out.output += chunk;
            }
        };
        for (;;) {
            const auto now = clock::now();
            if (should_stop(false)) { stop = true; break; }
            // Checked even when output stays ready.
            if (!endedAt) {
                if (auto w = p->try_wait(); w && w->has_value()) endedAt = now;
            } else if (now - *endedAt > kLeftBehind) {
                p->end_unit();
            }
            // A slow line handler or delayed reader may leave progress queued.
            // Observe both streams before classifying their silence as idle.
            drain_error(std::chrono::milliseconds(0));
            auto ready = p->read_output_for(std::chrono::milliseconds(0));
            if (!ready) break;
            if (ready->has_value()) {
                if ((*ready)->empty()) break;
                consume_output(**ready);
                continue;
            }
            if (should_stop()) { stop = true; break; }
            auto chunk = p->read_output_for(std::chrono::milliseconds(keepErr ? 20 : 100));
            if (!chunk) break;
            if (!chunk->has_value()) continue;
            if ((*chunk)->empty()) break;
            consume_output(**chunk);
        }
        if (s.onLine && !stop) deliver_lines(acc, *s.onLine, s.splitOnCr, true);
        // The rest of the error stream, for as long as the program and the
        // bounds allow. Ready stderr also precedes an idle classification.
        while (!stop && !errDone) {
            const auto now = clock::now();
            if (should_stop(false)) { stop = true; break; }
            drain_error(std::chrono::milliseconds(0));
            if (errDone) break;
            if (should_stop()) { stop = true; break; }
            if (!endedAt) {
                if (auto w = p->try_wait(); w && w->has_value()) endedAt = now;
            } else if (now - *endedAt > kLeftBehind) {
                p->end_unit();
                break;
            }
            drain_error(std::chrono::milliseconds(100));
        }
    }
    if (!stop && (s.total.count() > 0 || (captured && s.idle.count() > 0)
                  || (s.shouldStop && *s.shouldStop))) {
        // Stream EOF is independent of child completion. Keep the same bounds
        // through the final wait, including inherited and discarded streams.
        // Polled with the wait lock free between polls (see below), from 1 ms
        // growing to 20 ms: a program that ends at once is seen at once.
        for (auto pause = std::chrono::milliseconds(1);; pause = std::min(pause * 2, std::chrono::milliseconds(20))) {
            auto waited = p->try_wait();
            if (!waited || waited->has_value()) break;
            if (should_stop()) { stop = true; break; }
            std::this_thread::sleep_for(pause);
        }
    }
    if (stop) {
        p->end_unit();
        p->kill();
        out.timed_out = true;
    }
    // POLLED, NOT ONE BLOCKING WAIT: a wait holds the program's wait lock for
    // as long as it blocks, and the request to end it (`terminate', above)
    // takes that lock, so an interrupt waited behind the program it was to
    // end. Between the polls the lock is free: a timed wait that releases it
    // only to take it again at once starved the request (measured: an action
    // ignored SIGTERM for as long as its program ran).
    std::optional<os::process::exit_status> st;
    for (auto pause = std::chrono::milliseconds(1);; pause = std::min(pause * 2, std::chrono::milliseconds(20))) {
        auto waited = p->try_wait();
        if (!waited) break;
        if (waited->has_value()) { st = **waited; break; }
        std::this_thread::sleep_for(pause);
    }
    out.exit_code = st ? st->shell_code() : 127;
    return out;
}

RunResult result_of(Outcome&& o, int* spawn_error, bool messageIntoOutput) {
    RunResult r;
    r.exit_code = o.exit_code;
    r.output = std::move(o.output);
    if (o.spawn_error != 0) {
        r.exit_code = 127;
        r.spawn_detail = std::move(o.spawn_detail);
        if (spawn_error) *spawn_error = o.spawn_error;
        else if (messageIntoOutput) r.output = o.spawn_message;
    }
    return r;
}

int status_of(const Outcome& o, int* spawn_error) {
    if (o.spawn_error == 0) return o.exit_code;
    if (spawn_error) *spawn_error = o.spawn_error;
    else std::fputs(o.spawn_message.c_str(), libc::stderr());
    return 127;
}

const std::string& posix_shell() {
    static const std::string sh = [] {
        std::error_code ec;
        if (std::filesystem::exists("/bin/sh", ec)) return std::string("/bin/sh");
        if (std::filesystem::exists("/system/bin/sh", ec)) return std::string("/system/bin/sh");
        if (auto prefix = mcpp::invocation::get("PREFIX"))
            if (std::filesystem::exists(std::filesystem::path(*prefix) / "bin" / "sh", ec))
                return (std::filesystem::path(*prefix) / "bin" / "sh").string();
        return std::string("/bin/sh");
    }();
    return sh;
}

struct Background {
    std::optional<Process> process;
    std::optional<Registered> guard;
};

}  // namespace

// ─── This process ────────────────────────────────────────────────────────

void install() {
    (void)os::interrupt::requested();   // the requests to end are taken over
    if (!os::interrupt::available()) return;
    std::thread([] {
        while (!os::interrupt::wait()) {}
        // WHERE NO IMAGE IS REPLACED (an ok image, Windows) mcpp waits for the program it became,
        // and `os::process::exec' passes the request on to it and ends as it ended. Ending here
        // first left the program running where the system binds no lifetime (macOS; candidate V4):
        // a replaced image takes this thread with it, and so does nothing.
        if (g_handedOver.load()) return;
        finish();
        os::interrupt::end_as_requested();
    }).detach();
}

bool ending() { return g_finishing.load(); }

void end_if_requested() {
    if (!os::interrupt::requested()) return;
    finish();
    os::interrupt::end_as_requested();
}

void set_interrupt_files(const std::vector<std::pair<std::filesystem::path, std::string>>& files) {
    std::lock_guard g(g_files);
    interrupt_files() = files;
}

void clear_interrupt_files() {
    std::lock_guard g(g_files);
    interrupt_files().clear();
}

int add_cleanup(std::function<void()> cleanup) {
    std::lock_guard g(g_cleanups);
    const int handle = g_next_cleanup++;
    cleanups().emplace(handle, std::move(cleanup));
    return handle;
}

void remove_cleanup(int handle) {
    std::lock_guard g(g_cleanups);
    cleanups().erase(handle);
}

void end_for_closed_output() {
    if (os::host() == os::platform::windows) return;   // the write is refused and mcpp goes on
    finish();
    os::interrupt::end_as_output_closed();
    // An ok image has no signal to end by. The starter reads the same number: 128 + SIGPIPE.
    std::_Exit(141);
}

// ─── Starting a program ──────────────────────────────────────────────────

int run_exec(const std::vector<std::string>& argv, const Env& extraEnv, int* spawn_error) {
    if (spawn_error) *spawn_error = 0;
    return status_of(launch({ .argv = argv, .env = extraEnv }), spawn_error);
}

int run_foreground(const std::vector<std::string>& argv, const Env& extraEnv, int* spawn_error) {
    if (spawn_error) *spawn_error = 0;
    if (argv.empty()) return 127;
    const auto program = program_of(argv.front());
    int error = 2;
    std::string detail;
    if (program) {
        os::process::spawn_options o;
        o.program = *program;
        o.argv0 = argv.front();
        o.args.assign(argv.begin() + 1, argv.end());
        if (auto why = command_script_refusal(*program, o.args); !why.empty()) {
            if (spawn_error) *spawn_error = static_cast<int>(std::errc::invalid_argument);
            else std::fputs(why.c_str(), libc::stderr());
            return 125;
        }
        o.env = child_env(extraEnv, false);
        o.in = o.out = o.err = os::process::stdio::inherit;
        std::fflush(libc::stdout());
        std::fflush(libc::stderr());
        g_handedOver.store(true);
        auto r = os::process::exec(o);   // returns only when the program could not be started
        g_handedOver.store(false);
        end_if_requested();              // a request that came while it was being started
        error = r ? static_cast<int>(std::errc::io_error) : errno_of(r.error().code);
        if (!r) detail = detail_of(r.error());
        if (!r && r.error().code == os::errc::no_space && !spawn_error) {
            std::fputs(too_large_failure(argv.front(), o.args, o.env).c_str(), libc::stderr());
            return 127;
        }
    }
    if (spawn_error) *spawn_error = error;
    else std::fputs(spawn_failure(argv.front(), error, detail).c_str(), libc::stderr());
    return 127;
}

std::string ended_how(int exit_code) {
    const auto status = static_cast<unsigned>(exit_code);
    if (status >= 0xC0000000u) {
        const char* name = status == 0xC0000005u ? "access violation"
                         : status == 0xC0000374u ? "heap corruption"
                         : status == 0xC0000409u ? "stack buffer overrun"
                         : status == 0xC00000FDu ? "stack overflow" : "an exception";
        return std::format("ended with status 0x{:08X} ({})", status, name);
    }
    if (exit_code > 128 && exit_code <= 128 + 64) {
        const int sig = exit_code - 128;
        const char* name = sig == 11 ? "SIGSEGV" : sig == 6 ? "SIGABRT" : sig == 7 ? "SIGBUS"
                         : sig == 9 ? "SIGKILL" : sig == 15 ? "SIGTERM" : sig == 4 ? "SIGILL"
                         : sig == 8 ? "SIGFPE" : "";
        return std::format("was ended by signal {}{}", sig, *name ? std::format(" ({})", name) : std::string{});
    }
    return std::format("exited with status {}", exit_code);
}

RunResult capture_exec(const std::vector<std::string>& argv, const Env& extraEnv,
                       std::string_view cwd, int* spawn_error) {
    if (spawn_error) *spawn_error = 0;
    return result_of(launch({ .argv = argv, .env = extraEnv, .cwd = std::string(cwd), .out = Output::merged }),
                     spawn_error, true);
}

RunResult capture_stdout(const std::vector<std::string>& argv, const Env& extraEnv, int* spawn_error) {
    if (spawn_error) *spawn_error = 0;
    auto o = launch({ .argv = argv, .env = extraEnv, .out = Output::stdout_only, .nullInput = true });
    return result_of(std::move(o), spawn_error, false);
}

RunResult capture_host_tool_stdout(const std::vector<std::string>& argv) {
    auto o = launch({ .argv = argv, .hostTool = true, .out = Output::stdout_only, .nullInput = true });
    return result_of(std::move(o), nullptr, false);
}

RunResult capture_host_tool(const std::vector<std::string>& argv, const Env& extraEnv) {
    auto o = launch({ .argv = argv, .env = extraEnv, .hostTool = true, .out = Output::merged, .nullInput = true });
    return result_of(std::move(o), nullptr, true);
}

int run_exec_deadline(const std::vector<std::string>& argv, const Env& extraEnv,
                      std::chrono::milliseconds deadline, bool* timed_out, int* spawn_error) {
    if (spawn_error) *spawn_error = 0;
    auto o = launch({ .argv = argv, .env = extraEnv, .total = deadline });
    if (timed_out) *timed_out = o.timed_out;
    return status_of(o, spawn_error);
}

RunResult capture_exec_deadline(const std::vector<std::string>& argv, const Env& extraEnv,
                                std::chrono::milliseconds deadline, bool* timed_out,
                                std::string_view cwd, int* spawn_error) {
    if (spawn_error) *spawn_error = 0;
    auto o = launch({ .argv = argv, .env = extraEnv, .cwd = std::string(cwd), .out = Output::merged,
                      .total = deadline });
    if (timed_out) *timed_out = o.timed_out;
    return result_of(std::move(o), spawn_error, true);
}

int stream_exec(const std::vector<std::string>& argv, const Env& extraEnv,
                std::chrono::milliseconds deadline,
                const std::function<void(std::string_view line)>& on_line, bool* timed_out,
                int* spawn_error) {
    if (spawn_error) *spawn_error = 0;
    auto o = launch({ .argv = argv, .env = extraEnv, .out = Output::merged, .nullInput = true,
                      .total = deadline, .onLine = &on_line });
    if (timed_out) *timed_out = o.timed_out;
    if (o.spawn_error != 0) {
        if (spawn_error) *spawn_error = o.spawn_error;
        else on_line(std::string_view(o.spawn_message).substr(0, o.spawn_message.size() - 1));
        return 127;
    }
    return o.exit_code;
}

// ─── Any program, as the caller states ───────────────────────────────────

std::vector<std::pair<std::string, std::optional<std::string>>> started_environment(const Options& options) {
    return child_env(options.env, options.host_tool, options.unset);
}

RunResult execute(const std::vector<std::string>& argv, const Options& opt) {
    // A program whose text is not UTF-8 is read as UTF-8 from here on.
    std::optional<os::text::decoder> decode;
    std::function<void(std::string_view)> decodedLine;
    if (opt.text != os::text::encoding::utf8) {
        decode.emplace(opt.text);
        if (opt.on_line) decodedLine = [&](std::string_view line) { opt.on_line((*decode)(line)); };
    }
    Spec s{ .argv = argv, .env = opt.env, .unset = opt.unset, .hostTool = opt.host_tool, .cwd = opt.cwd,
            .nullInput = opt.input == Input::none, .total = opt.total, .idle = opt.idle,
            .onLine = decodedLine ? &decodedLine : (opt.on_line ? &opt.on_line : nullptr), .splitOnCr = opt.split_on_cr,
            .shouldStop = opt.should_stop ? &opt.should_stop : nullptr, .oneString = opt.one_string,
            .declaredUnit = opt.declared_unit };
    switch (opt.streams) {
        case Streams::inherit:            s.out = Output::inherit; break;
        case Streams::merged:             s.out = Output::merged; break;
        case Streams::output:             s.out = Output::stdout_only; break;
        case Streams::output_error_shown: s.out = Output::stdout_err_shown; break;
        case Streams::output_error_kept:  s.out = Output::stdout_err_kept; break;
        case Streams::discard:            s.out = Output::discard; break;
    }
    auto o = launch(s);
    RunResult r;
    r.exit_code = o.exit_code;
    r.output = decode ? (*decode)(o.output) : std::move(o.output);
    r.error_output = decode ? (*decode)(o.error_output) : std::move(o.error_output);
    r.timed_out = o.timed_out;
    r.spawn_error = o.spawn_error;
    if (o.spawn_error != 0) {
        r.exit_code = 127;
        if (opt.report_spawn_failure) {
            if (opt.streams == Streams::merged) {
                if (opt.on_line) opt.on_line(std::string_view(o.spawn_message).substr(0, o.spawn_message.size() - 1));
                else r.output = o.spawn_message;
            } else {
                std::fputs(o.spawn_message.c_str(), libc::stderr());
            }
        }
    }
    return r;
}

// ─── A command for the command interpreter ───────────────────────────────

Shell shell(std::string_view command) {
    if (os::host() == os::platform::windows) {
        Shell sh{ { "cmd.exe" }, true };
        for (auto& a : mcpp::build::command_line::windows_shell_arguments(command)) sh.argv.push_back(std::move(a));
        return sh;
    } else {
        return { { posix_shell(), "-c", std::string(command) }, false };
    }
}

bool starts_without_a_shell() {
    return mcpp::toolchain::triple::starts_images_itself(mcpp::toolchain::triple::host_triple())
        || mcpp::invocation::get("MCPP_NO_SHELL") == "1";
}

Shell composed(std::string_view command) {
    if (!starts_without_a_shell()) return shell(command);
    auto words = mcpp::build::command_line::direct_words(command);
    if (!words) return { {}, false, std::move(words.error()) };
    return { std::move(*words), false, {} };
}

Shell rule_command(std::string_view command) {
    if (starts_without_a_shell()) return composed(command);
    auto sh = shell(command);
    // Where the interpreter reads its line as one string (Windows), CreateProcess is given the line
    // itself; a line with no program is the interpreter's to refuse, with its own words.
    if (!sh.one_string) return sh;
    auto line = mcpp::build::command_line::windows_program_line(command);
    if (line.empty()) return sh;
    return { std::move(line), true };
}

// ─── Many programs side by side ──────────────────────────────────────────

struct Programs::State {
    using Clock = std::chrono::steady_clock;

    struct Running {
        Process                          process;
        std::optional<Registered>        guard;
        std::function<void(RunResult)>   ended;
        std::string                      output;
        std::array<char, 1 << 14>        bytes;          // where the system puts what arrives
        bool                             read = false;   // its output is at its end
        bool                             reported = false;   // what arrives from here on is dropped
        std::optional<Clock::time_point> over;           // when it ended

        Running(Process&& p, std::function<void(RunResult)>&& told) : process(std::move(p)), ended(std::move(told)) {
            guard.emplace(&process);
        }
    };
    struct Refused {
        std::function<void(RunResult)> ended;
        RunResult                      result;
    };

    Environment                  env;
    std::string                  cwd;
    os::result<os::event::queue> events = os::event::queue::open();
    std::list<Running>           running;
    // What a program left running may serve the programs after it (`mspdbsrv.exe`), so it lives as long
    // as these programs do: `left` holds the ended ones whose output it holds open, still read so that
    // it never waits on a full pipe; `kept` the others where the system would end it with them (Windows).
    std::list<Running>           left;
    std::vector<Process>         kept;
    std::vector<Refused>         refused;   // not started: told by the next `wait`

    void refuse(std::function<void(RunResult)>&& ended, Outcome&& why) {
        refused.push_back({ std::move(ended), result_of(std::move(why), nullptr, true) });
    }

    // Its next bytes and its end are asked of the system once each; the answers arrive in `wait`.
    void follow(Running& r) {
        read(r);
        const auto asked = events->wait(r.process, [&r](auto const&) { r.over = Clock::now(); });
        if (asked) return;
        unwatched(r, asked.error());
        r.over = Clock::now();
    }
    void read(Running& r) {
        const auto asked = events->read(r.process.output_view(), r.bytes, [this, &r](auto const& n) {
            r.read = !n || *n == 0;
            if (r.read) return;
            if (!r.reported) r.output.append(r.bytes.data(), *n);
            read(r);
        });
        if (asked) return;
        unwatched(r, asked.error());
        r.read = true;
    }
    // The system takes no question about it (no descriptor, no memory left): a program nobody can
    // wait for is ended, and its output says why.
    static void unwatched(Running& r, const os::error& why) {
        r.output += std::format("cannot wait for the program: {}\n", detail_of(why));
        r.process.end_unit();
        r.process.kill();
    }

    // How long the system may be waited upon: until `bound`, or the moment a program that ended
    // while its output is held open has had.
    std::chrono::milliseconds patience(std::chrono::milliseconds bound) const {
        if (!refused.empty()) return {};
        for (auto const& r : running) {
            if (!r.over) continue;
            const auto left = r.read ? Clock::duration::zero() : *r.over + kLeftBehind - Clock::now();
            bound = std::clamp(std::chrono::ceil<std::chrono::milliseconds>(left), {}, bound);
        }
        return bound;
    }

    // The programs that have ended, their output at its end or held open for a while, taken out of
    // `running`.
    std::list<Running> settled() {
        std::list<Running> out;
        for (auto it = running.begin(); it != running.end();) {
            const auto r = it++;
            if (r->over && (r->read || Clock::now() - *r->over >= kLeftBehind)) out.splice(out.end(), running, r);
        }
        return out;
    }

    // Every program ended, and what was asked about it forgotten: the queue first, which writes
    // into their buffers until it is closed.
    void drop() {
        for (auto& r : running) { r.process.end_unit(); r.process.kill(); }
        for (auto& r : left)
            if (!r.read) r.process.end_unit();
        events = os::event::queue::open();
        running.clear();
        left.clear();
        kept.clear();
    }
};

Programs::Programs(const Options& common) : state_(std::make_unique<State>()) {
    state_->env = child_env(common.env, common.host_tool, common.unset);
    state_->cwd = common.cwd;
}

Programs::~Programs() { end(); }

void Programs::start(const Shell& command, std::function<void(RunResult)> ended) {
    auto& s = *state_;
    if (!command.refused.empty())
        return s.refused.push_back({ std::move(ended), { .exit_code = 127, .output = command.refused + "\n" } });
    if (!s.events) {
        const int error = errno_of(s.events.error().code);
        return s.refuse(std::move(ended), { .spawn_error = error,
            .spawn_message = spawn_failure(command.argv.front(), error, detail_of(s.events.error())) });
    }
    auto p = started({ .argv = command.argv, .cwd = s.cwd, .out = Output::merged, .nullInput = true,
                       .oneString = command.one_string }, s.env);
    if (!p) return s.refuse(std::move(ended), std::move(p.error()));
    s.follow(s.running.emplace_back(std::move(*p), std::move(ended)));
}

void Programs::wait(std::chrono::milliseconds bound) {
    auto& s = *state_;
    if (s.events) {
        const auto ran = s.events->run_for(s.patience(bound));
        if (!ran) {   // the system answers no more: nothing can be waited for
            for (auto& r : s.running)
                s.refuse(std::move(r.ended), { .spawn_error = errno_of(ran.error().code),
                    .spawn_message = std::format("cannot wait for the program: {}\n", detail_of(ran.error())) });
            s.drop();
        }
    }
    for (auto& r : std::exchange(s.refused, {})) r.ended(std::move(r.result));
    for (auto over = s.settled(); !over.empty();) {
        const auto r = over.begin();
        const auto status = r->process.wait();
        const auto tell = std::move(r->ended);
        RunResult result{ .exit_code = status ? status->shell_code() : 127, .output = std::exchange(r->output, {}) };
        r->reported = true;
        if (!r->read) {
            s.left.splice(s.left.end(), over, r);
        } else {
            r->guard.reset();
            if (os::host() == os::platform::windows) s.kept.push_back(std::move(r->process));
            over.erase(r);
        }
        tell(std::move(result));
    }
}

void Programs::end() {
    auto& s = *state_;
    s.refused.clear();
    for (auto& r : s.running) r.ended = [](RunResult) {};
    // A request that ends mcpp asks each program to end and ends the ones that do not (`finish`).
    while (ending() && !s.running.empty()) wait(std::chrono::milliseconds(100));
    s.drop();
}

RunResult capture_shell(std::string_view command, const Env& extraEnv, os::text::encoding text) {
    auto sh = composed(command);
    if (!sh.refused.empty()) return { .exit_code = 127, .output = sh.refused };
    auto o = launch({ .argv = sh.argv, .env = extraEnv, .out = Output::merged, .nullInput = true,
                      .oneString = sh.one_string });
    if (text != os::text::encoding::utf8) o.output = os::text::decoder(text)(o.output);
    return result_of(std::move(o), nullptr, true);
}

int run_shell_deadline(std::string_view command, std::string_view cwd,
                       std::chrono::milliseconds deadline, bool* timed_out) {
    if (timed_out) *timed_out = false;
    if (command.empty()) return 127;
    auto sh = shell(command);
    auto o = launch({ .argv = sh.argv, .cwd = std::string(cwd), .total = deadline, .oneString = sh.one_string });
    if (timed_out) *timed_out = o.timed_out;
    return o.spawn_error != 0 ? 127 : o.exit_code;
}

RunResult capture_shell_deadline(std::string_view command, const Env& extraEnv,
                                 std::chrono::milliseconds deadline, bool* timed_out,
                                 std::string_view cwd) {
    if (timed_out) *timed_out = false;
    auto sh = shell(command);
    auto o = launch({ .argv = sh.argv, .env = extraEnv, .cwd = std::string(cwd), .out = Output::merged,
                      .nullInput = true, .total = deadline, .oneString = sh.one_string });
    if (timed_out) *timed_out = o.timed_out;
    return result_of(std::move(o), nullptr, true);
}

// ─── A command mcpp owns for longer than one call ────────────────────────

BackgroundCommand start_shell_background(std::string_view command, std::string_view cwd, bool inheritStdio) {
    BackgroundCommand out;
    if (command.empty()) return out;
    auto sh = shell(command);
    const auto program = program_of(sh.argv.front());
    if (!program) return out;
    os::process::spawn_options o;
    o.program = *program;
    o.argv0 = sh.argv.front();
    o.args.assign(sh.argv.begin() + 1, sh.argv.end());
    o.cwd = std::string(cwd);
    o.env = child_env({}, false);
    o.in = os::process::stdio::null;
    o.out = o.err = inheritStdio ? os::process::stdio::inherit : os::process::stdio::null;
    o.own_unit = true;
    o.bound_lifetime = true;
    o.one_string = sh.one_string;
    auto p = Process::spawn(o);
    if (!p) return out;
    auto state = std::make_shared<Background>();
    state->process = std::move(*p);
    out.ok = true;
    out.state = state;
    return out;
}

bool background_running(const BackgroundCommand& child, int* exitCode) {
    if (!child.ok) return false;
    auto* b = static_cast<Background*>(child.state.get());
    auto w = b->process->try_wait();
    if (!w || !w->has_value()) return w.has_value();
    if (exitCode) *exitCode = (*w)->shell_code();
    return false;
}

void stop_background(const BackgroundCommand& child, std::chrono::milliseconds grace) {
    if (!child.ok) return;
    auto* b = static_cast<Background*>(child.state.get());
    b->process->terminate();
    auto w = b->process->wait_for(grace);
    if (!w || !w->has_value()) {
        b->process->end_unit();
        b->process->kill();
    } else {
        b->process->end_unit();
    }
    (void)b->process->wait();
}

void guard_background_on_signal(const BackgroundCommand& child) {
    if (!child.ok) return;
    auto* b = static_cast<Background*>(child.state.get());
    if (!b->guard) b->guard.emplace(&*b->process);
}

void clear_background_guard(const BackgroundCommand& child) {
    if (!child.ok) return;
    static_cast<Background*>(child.state.get())->guard.reset();
}

}  // namespace mcpp::run
