// mcpp.cli — top-level command dispatch (and nothing else).
//
// The cli layer only parses arguments and routes:
//   mcpp.cli.cmd_build / cmd_new / cmd_registry / cmd_cache /
//   mcpp.cli.cmd_toolchain / cmd_publish / cmd_self   (parse + route)
//   mcpp.pm.commands                                  (add / remove / update)
// Domain logic lives in its owning subsystem: mcpp.build.{prepare,execute},
// mcpp.pm.index_management, mcpp.toolchain.lifecycle, mcpp.scaffold.create,
// mcpp.publish.pipeline, mcpp.pack.pipeline, mcpp.bmi_cache.maintenance, mcpp.doctor,
// mcpp.project, mcpp.fetcher.progress.
// See .agents/docs/2026-06-10-cli-modularization.md for the architecture.

export module mcpp.cli;

import std;
import mcpplibs.mwrap.libc;
import mcpp.build.depfile;
import mcpp.build.schedule.detach_codegen;
import mcpplibs.cmdline;
import mcpplibs.cmdline.agent_skills;
import mcpp.skills;                 // the sheets build.mcpp rendered from docs/mcpp-skills
import mcpp.cli.cmd_build;
import mcpp.cli.cmd_cache;
import mcpp.cli.cmd_new;
import mcpp.cli.cmd_publish;
import mcpp.cli.cmd_xpkg;
import mcpp.cli.cmd_registry;
import mcpp.cli.cmd_self;
import mcpp.cli.complete;
import mcpp.cli.cmd_toolchain;
import mcpp.pm.commands;
import mcpp.toolchain.fingerprint;   // MCPP_VERSION
import mcpp.wire;
import nlohmann.json;
import mcpp.cli.cmd_sbom;
import mcpp.cli.cmd_surface;
import mcpplibs.os.platform;
import mcpplibs.os.fs;
import mcpplibs.os.process;   // the compiler's use, measured by the executor
import mcpp.build.record;     // the line the executor appends (design 2026-11-20 §5.6)
import mcpp.build.unit_cache; // a compile placed by the contents it read (design 2026-11-20 §5.3)
import mcpplibs.os.text;
import mcpp.invocation;
import mcpp.effects;
import mcpp.runtime.search;
import mcpp.run;
import mcpplibs.os.posix;
import mcpp.home.files;
import mcpp.build.action_progress;
import mcpp.build.progress;          // __action reports its start
import mcpp.build.dirlock;           // the build directory lock names this command
import mcpp.build.result;            // the `waiting` event of the one wait reporter
import mcpp.build.execute;           // the sweep after a build (design 2026-10-31 §8.3)
import mcpp.ui;
import mcpp.log;
import mcpp.home;              // --system: the system home
import mcpp.diag;               // the single sink for the report below
import mcpp.modgraph.glob;      // take_unnarrowable_paths()

namespace libc = mcpplibs::mwrap::libc::macros;

export namespace mcpp::cli {

int run(int argc, char** argv);
mcpplibs::cmdline::App command_tree(const std::vector<std::string>& passthrough,
                                    const mcpplibs::cmdline::App*& self);

} // namespace mcpp::cli

namespace mcpp::cli {

// A USAGE ERROR (design 2026-11-27 §3.9.2): one line naming what was not
// understood, then at most two `help:` lines -- the declared names closest to
// it, from the list the help prints, and the help that lists what is. The
// whole help is not printed: a screen of text unrelated to the cause hid the
// cause. Asked for JSON (`--message-format json`, `--format json`), the same
// error is also the one diagnostic of a `mcpp.usage` envelope on standard
// output, with a stable code and the names as an array (docs/50 §3). An
// unknown top-level command exits 127, every other usage error 2.
int usage_error(const mcpplibs::cmdline::ParseError& e, std::span<char*> words) {
    const std::string command = e.command.empty() ? std::string("mcpp") : e.command;
    const bool unknownCommand = e.code == "unknown-command";
    const bool argument = e.code == "missing-argument" || e.code == "invalid-argument";
    std::string text = e.message;
    if (!e.suggestions.empty()) {
        std::string names;
        for (const auto& name : e.suggestions) names += std::format("{}`{}`", names.empty() ? "" : ", ", name);
        text += std::format("\n  help: the closest {}{}: {}", unknownCommand ? "command" : "option",
                            e.suggestions.size() == 1 ? "" : "s", names);
    }
    text += std::format("\n  help: `{} --help` lists its {}", command,
                        unknownCommand ? "commands" : argument ? "arguments" : "options");
    mcpp::ui::error(text);

    bool json = false;
    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::string_view word = words[i];
        for (const std::string_view flag : {"--message-format", "--format"}) {
            if (word == flag && i + 1 < words.size() && std::string_view(words[i + 1]) == "json") json = true;
            if (word.starts_with(flag) && word.substr(flag.size()) == "=json") json = true;
        }
    }
    if (json) {
        std::string code = "MCPP_USAGE_";
        for (const char c : e.code) code += c == '-' ? '_' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        mcpp::wire::Envelope envelope{.kind = "mcpp.usage", .data = nlohmann::json{{"command", command}}};
        envelope.diagnostics.push_back({.code = code, .message = e.message, .suggestions = e.suggestions});
        mcpp::wire::emit(envelope);
    }
    return unknownCommand && command == "mcpp" ? 127 : 2;
}

// `mcpp pack --help`, IN TWO GROUPS (design 2026-10-29 §4.8): the options a
// pack is usually written with -- which targets, what the machine provides,
// the format, the runners or systems, the linkage, where -- and then the
// rest. cmdline lists options in one block in declaration order.
void print_pack_usage() {
    std::println("Build + package: a program becomes a bundle, a library an interface + prebuilt binaries");
    std::println("");
    std::println("Usage: mcpp pack [target] [options]");
    std::println("");
    std::println("Options:");
    std::println("  --target <T>             A target (x86_64-linux-gnu) or a target set (openkal, linux-musl);");
    std::println("                           repeatable: the legs (default: [pack] targets, else [build] target)");
    std::println("  --mode <M>               What the machine provides: system | vendored (default) |");
    std::println("                           self-contained | static (= --linkage static --mode self-contained)");
    std::println("  --pkg-format <F>         tar | zip | dir | single-file | polyglot | a format the resolved graph provides");
    std::println("                           (okb, appimage, msi); a list of containers of one tree: tar,okb");
    std::println("  --systems <S>            The runners a self-contained package carries, or the systems single");
    std::println("                           files are made for: linux | linux-aarch64 | all (comma-separated)");
    std::println("  --linkage <L>            static | shared: the program's libraries in it or beside it");
    std::println("  -o, --output <PATH>      The package's path; a directory (ending in /) when it writes several");
    std::println("");
    std::println("Advanced options:");
    std::println("  --compress <ALG[:LEVEL]> The engine containers' compression: gzip | zstd | xz | none");
    std::println("  --merge <PACKAGE>        Merge packages this command wrote (legs, systems) into one; repeatable");
    std::println("  --profile <NAME>         Build profile (default: [build] default-profile, else release)");
    std::println("  --release, --dev         Shorthands for --profile release | dev");
    std::println("  --features <LIST>        Features of the root package, <dependency>/<feature> of a dependency");
    std::println("  --no-strip               Ship the artifacts as built (default: strip debug info)");
    std::println("  --debug-symbols <DIR>    Write the separated *.debug files here");
    std::println("  --toolchain <SPEC>       Build with this toolchain for one invocation (llvm@22.1.8)");
    std::println("  --sysroot <SYSROOT>      The target's base for this invocation (= MCPP_SYSROOT)");
    std::println("  --platform <SPEC>        The target's platform for this invocation (= MCPP_PLATFORM)");
    std::println("  --host-platform <SPEC>   The host graph's platform for this invocation");
    std::println("  -p, --package <NAME>     Pack the named workspace member; repeatable");
    std::println("  --workspace              Pack every workspace member that has a program target");
    std::println("  --exclude <NAME>         With --workspace, leave the named member out");
    std::println("  --list-formats           Print the formats --pkg-format accepts here (mcpp.pack.formats)");
    std::println("  --message-format <FMT>   human (default) | json (one mcpp.pack envelope on stdout)");
    std::println("  --no-universal           Deprecated: a pack of one target packs that target alone");
    std::println("");
    std::println("Docs: docs/10-pack-and-release.md");
}

// The ONE place this run's "has no UTF-8 spelling" records are reported: a
// name that is not UTF-8 on POSIX, or one the process code page cannot spell
// on a Windows host that ignores the UTF-8 code page mcpp.exe declares (#693).
//
// `src/modgraph/` and `src/manifest/` are leaf layers — not one module in
// either imports `mcpp.ui` or `mcpp.diag` — so the glob walk RECORDS
// (mcpp::modgraph::note_unnarrowable_path) and the CLI reports. A scope guard
// rather than a call before `return` because run() has several exits — an
// unknown command, a parse error, `--help`, the dispatched action — and the
// one added next year would silently drop the report, which is precisely the
// failure shape this whole change is about.
//
// Reported as `degraded`, not `warning`: mcpp.diag's batch invariant is that a
// branch doing LESS because a precondition was not met owes the user an
// `impact` sentence. Skipping files is doing less.
//
// Known boundary: both `diag::flush(strict)` call sites live inside the build
// path and run before this guard fires, so `--strict` does not promote these
// to errors. Deliberate — the alternative is a second drain point, i.e. a
// second answerer for the same question.
struct ReportUnnarrowablePaths {
    // A destructor is implicitly noexcept, so anything escaping this body is
    // std::terminate — and run() can be left by an exception (main() catches
    // one), which is exactly when this runs during unwinding. A change whose
    // entire subject is "an uncaught exception must not end the build" does
    // not get to introduce a second one in its own reporting path.
    ~ReportUnnarrowablePaths() try {
        for (auto const& anchor : mcpp::modgraph::take_unnarrowable_paths()) {
            mcpp::diag::degraded(
                "path/codepage",
                std::format("'{}' contains names that have no UTF-8 spelling",
                            anchor),
                "those files take no part in the build",
                std::format("{} Harmless when the names are test data or "
                            "documentation; sources need renaming.",
                            mcpp::modgraph::no_utf8_spelling_reason()));
        }
    } catch (...) {
        // Losing the report is bad; terminating instead of it is worse.
    }
};

// The words of the command line that name the command, up to two.
std::vector<std::string_view> command_words(int argc, char** argv) {
    std::vector<std::string_view> words;
    for (int i = 1; i < argc && words.size() < 2; ++i) {
        std::string_view a = argv[i];
        if (a == "--") break;
        if (a.starts_with("-")) {
            if (a == "--jobs" || a == "-j" || a == "--toolchain") ++i;
            continue;
        }
        words.push_back(a);
    }
    return words;
}

// `--system`: the command is one that maintains a home, and this process may
// write the system home; MCPP_HOME then names it, files are written readable
// by everyone (umask 022), and the home is held exclusively while this runs.
int enter_system_home(int argc, char** argv) {
    const auto words = command_words(argc, argv);
    const auto is = [&](std::string_view a, std::initializer_list<std::string_view> bs) {
        return words.size() == 2 && words[0] == a && std::ranges::find(bs, words[1]) != bs.end();
    };
    if (!(is("self", {"init", "doctor", "store"}) || is("toolchain", {"install", "remove", "default"})
          || is("index", {"update"}))) {
        mcpp::ui::error("`--system` maintains the machine's system home: self init|doctor|store, toolchain "
                        "install|remove|default, index update. A build as root would write root's files into a "
                        "user's project; build as yourself");
        return 2;
    }
    const auto home = mcpp::home::system_root();
    std::error_code ec;
    std::filesystem::create_directories(home, ec);
    const auto probe = home / std::format(".mcpp-write-{:x}", std::random_device{}());
    { std::ofstream(probe) << ""; }
    if (ec || !std::filesystem::exists(probe, ec)) {
        mcpp::ui::error(std::format("`--system` writes {}, which this user cannot; run it with sudo "
                                    "(or as a member of the group that maintains it)", home.string()));
        return 4;
    }
    std::filesystem::remove(probe, ec);
    // Every file a home shared by the machine's users holds is readable by
    // everyone and writable by its owner (umask 022); on Windows the ACL
    // inherited from the directory decides.
    if constexpr (mcpplibs::os::is_posix) mcpplibs::os::posix::set_creation_mask(022);
    mcpp::invocation::set("MCPP_HOME", home.string());
    static std::optional<mcpp::home::FileLock> held;
    auto lock = mcpp::home::FileLock::acquire(home, ".lock",
        {.resource = std::format("the machine's home {}", home.string()), .doing = "setting up the machine's home"});
    if (!lock) {
        mcpp::ui::error(std::format("{} [{}]", lock.error().message(), lock.error().token()));
        return 4;
    }
    held = std::move(*lock);
    if (!mcpp::home::is_system_home(home))
        std::ofstream(home / std::string(mcpp::home::kHomeMarker)) << "# The machine's mcpp home: written by `mcpp --system`, read by every user.\nmode = \"system\"\n";
    return 0;
}

// `mcpp self env` with `--target` or `--host` reports one configuration
// (SPEC-013 §9), prepared by the build commands' module.
int cmd_env_any(const mcpplibs::cmdline::ParsedArgs& p) {
    if (p.value("target") || p.is_flag_set("host")) return cmd_env_configuration(p);
    return cmd_env(p);
}

// `mcpp toolchain install --target <t>` with no compiler named installs the
// target's whole configuration once its toolchain is in (SPEC-013 §7).
int cmd_toolchain_any(const mcpplibs::cmdline::ParsedArgs& p) {
    const int rc = cmd_toolchain(p);
    if (rc != 0 || p.subcommand_name() != "install" || !p.subcommand_matches) return rc;
    auto const& sub = *p.subcommand_matches;
    auto target = sub.value("target");
    if (!target || target->empty() || !sub.positional(0).empty()) return rc;
    return cmd_install_configuration(*target);
}

// THE COMMAND TREE: every command, option and argument of mcpp, its help,
// its completion and its `--agent-skill-doc` sheets. One declaration, read by
// the parse, the help, the completion, `emit surface` and the test that checks
// the sheets against it (tests/unit/test_repo_consistency.cpp). `passthrough`
// is what followed `--` on the command line; `self` is set by the caller once
// the tree is where it stays, for `emit surface`.
mcpplibs::cmdline::App command_tree(const std::vector<std::string>& passthrough,
                                    const mcpplibs::cmdline::App*& self) {
    namespace cl = mcpplibs::cmdline;
    auto app = cl::App("mcpp")
        .version(std::string{mcpp::toolchain::MCPP_VERSION})
        .description("modern C++ build tool")
        // Completion is the library's (design 2026-11-27 §4.11): `mcpp
        // __complete <words>` answers from this tree, and `mcpp self
        // completion` writes the adapter a shell reads.
        .completion({.command = ""})
        // The root's help is the command tree: each group a section of its
        // own, then where an agent and a reader go next (design 2026-11-27
        // §3.9.2).
        .help_options({.groups_as_sections = true})
        .help_epilogue("Agents: mcpp --agent-skill-doc prints how to use mcpp; every command takes the flag.\n"
                       "Docs: https://github.com/mcpp-community/mcpp/tree/main/docs")
        .option(cl::Option("quiet").short_name('q')
            .help("Suppress status output").global())
        .option(cl::Option("verbose").short_name('v')
            .help("Show detailed progress on stderr").global())
        .option(cl::Option("no-color")
            .help("Disable colored output").global())
        .option(cl::Option("offline")
            .help("Never touch the network (index refresh, downloads, toolchain install); = --deny network")
            .global())
        .option(cl::Option("deny").takes_value().value_name("EFFECTS")
            .help("Stop before any of these effects, exit 5: network, write-project, write-global-cache, exec-build-script, init-mcpp-home (also: MCPP_DENY_EFFECTS)")
            .global())
        .option(cl::Option("system")
            .help("Maintain the machine's system home (self init|doctor|store, toolchain install|remove|default, index update)")
            .global())
        // Declared here as well as read in the pre-pass: the pre-pass sets the
        // env var, and this makes the parser accept the token instead of
        // rejecting it as unknown. Both halves are needed, which is exactly the
        // arrangement `--offline` above already has.
        .option(cl::Option("locked")
            .help("Fail if dependency resolution differs from mcpp.lock")
            .global())
        .option(cl::Option("frozen")
            .help("Alias for --locked")
            .global())
        .option(cl::Option("managed-only")
            .help("Fail if a toolchain, payload or plugin tool does not come from the ecosystem")
            .global())
        .option(cl::Option("lock-wait").takes_value().value_name("DURATION")
            .help("Wait at most this long for a lock another mcpp holds, then refuse (30s, 2m, 0; also: MCPP_LOCK_WAIT)")
            .global())

        // Answers "what do you speak" without spawning a command that might
        // fail. An optimisation, NOT the client's detection rule: on any mcpp
        // predating it this is itself an unknown option, so a client must
        // still detect the protocol by parsing stdout for schemaVersion+kind.
        .option(cl::Option("protocol-version")
            .help("Print the machine-output protocol this build speaks (JSON)"))

        // ─── project commands ──────────────────────────────────────────
        .subcommand(cl::App("new").group("PROJECT COMMANDS")
            .description("Create a new mcpp package skeleton")
            // not .required(): `--list-templates` runs without a name
            // (cmd_new validates presence for project creation itself).
            .arg(cl::Arg("name").help("Package directory name"))
            .option(cl::Option("template").short_name('t').takes_value().value_name("SPEC")
                .help("bin (default) | lib | platform | [ns.]pkg[@ver][:template] — exact package template"))
            .option(cl::Option("list-templates").takes_value().value_name("PKG")
                .help("List templates from exact [ns.]pkg[@ver]"))
            .option(cl::Option("vcs").takes_value().value_name("VCS")
                .help("git (default) | none: a repository for the new project; inside another project or repository, only when stated (config.toml [new] vcs)"))
            .action(cmd_new))
        .subcommand(cl::App("build").group("PROJECT COMMANDS")
            .description("Build the current package")
            .option(cl::Option("configure-only")
                .help("Generate compile_commands.json without compiling or linking"))
            .option(cl::Option("print-fingerprint")
                .help("Show toolchain fingerprint and 11 inputs"))
            .option(cl::Option("cache").takes_value().value_name("MODE")
                .help("Global dependency cache: global (default) | local | off"))
            .option(cl::Option("jobs").short_name('j').takes_value().value_name("N")
                .help("Concurrent compiles: a number, or 'auto' to size from cores + free RAM"))
            .option(cl::Option("toolchain").complete(mcpp::cli::complete::toolchains).takes_value().value_name("SPEC")
                .help("Build with this toolchain for one build, e.g. llvm@22.1.8"))
            .option(cl::Option("sysroot").takes_value().value_name("SYSROOT")
                .help("The target's base for this invocation (= MCPP_SYSROOT): a package, glibc@system, path:<dir>, none"))
            .option(cl::Option("platform").takes_value().value_name("SPEC")
                .help("The target's platform for this invocation (= MCPP_PLATFORM): <name>@<version>, path:<dir>, none"))
            .option(cl::Option("host-platform").takes_value().value_name("SPEC")
                .help("The host graph's platform for this invocation (= MCPP_HOST_PLATFORM)"))
            .option(cl::Option("no-cache")
                .help("Deprecated alias for --cache=off (also clears the build dir)"))
            .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().multiple().help(
                "Build for <triple> (e.g. x86_64-linux-musl), or for a target set (e.g. openkal, "
                "linux-musl); repeatable: one leg per target"))
            .option(cl::Option("accel").takes_value().value_name("SPEC")
                .help("Device backends and architectures, e.g. 'cuda12.8+{sm_89}'; overrides [build] accel"))
            .option(cl::Option("no-accel")
                .help("Target no accelerator, ignoring [build] accel"))
            .option(cl::Option("static").help(
                "Force static linking (-static). On Linux, prefer pairing with --target <arch>-linux-musl"))
            .option(cl::Option("package").complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("NAME")
                .help("Build the named workspace member (namespace.name or package name, then directory); repeat to build several"))
            .option(cl::Option("profile").complete(mcpp::cli::complete::profiles).takes_value().value_name("NAME")
                .help("Build profile: dev (default) | release | dist | <[profile.*] name>"))
            .option(cl::Option("release").help("Shorthand for --profile release"))
            .option(cl::Option("dev").help("Shorthand for --profile dev (-O0 -g)"))
            .option(cl::Option("features").takes_value().value_name("LIST")
                .help("Activate root-package features, and a dependency's as <dependency>/<feature> (comma-separated)"))
            .option(cl::Option("cap").takes_value().value_name("LIST")
                .help("Pin capability providers (e.g. blas=openblas,lapack=mkl)"))
            .option(cl::Option("strict")
                .help("Treat manifest schema warnings (unknown feature/platform) as errors"))
            .option(cl::Option("workspace")
                .help("Build all workspace members"))
            .option(cl::Option("exclude").takes_value().multiple().value_name("NAME")
                .help("With --workspace (or at a virtual workspace root), leave the named member out; repeatable, refused with -p"))
            .option(cl::Option("play-game")
                .help("Play a game in the status row while it builds: --play-game=snake|stack|runner, or one at random"))
            .option(cl::Option("message-format").takes_value().value_name("FMT")
                .help("human (default) | json: NDJSON events on stdout, then the mcpp.build envelope"))
            .action([](const cl::ParsedArgs& p) {
                const int rc = cmd_build(p);
                if (rc == 0) mcpp::build::sweep_after_build();
                return rc;
            }))
        .subcommand(cl::App("fetch").group("PROJECT COMMANDS")
            .description("Put what the package's build needs in the home; write it to a directory, or take it from one")
            .option(cl::Option("to").takes_value().value_name("DIR")
                .help("Then write what the build uses (payloads, index snapshots, git clones) into DIR"))
            .option(cl::Option("from").takes_value().value_name("DIR")
                .help("First take a directory `mcpp fetch --to` wrote into the home"))
            .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().multiple().help(
                "Fetch for <triple>, or for a target set; repeatable: one leg per target"))
            .option(cl::Option("toolchain").complete(mcpp::cli::complete::toolchains).takes_value().value_name("SPEC")
                .help("Fetch for this toolchain, e.g. llvm@22.1.8"))
            .option(cl::Option("sysroot").takes_value().value_name("SYSROOT")
                .help("The target's base for this invocation (= MCPP_SYSROOT)"))
            .option(cl::Option("platform").takes_value().value_name("SPEC")
                .help("The target's platform for this invocation (= MCPP_PLATFORM)"))
            .option(cl::Option("package").complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("NAME")
                .help("Fetch for the named workspace member; repeat for several"))
            .option(cl::Option("workspace")
                .help("Fetch for all workspace members"))
            .option(cl::Option("exclude").takes_value().multiple().value_name("NAME")
                .help("With --workspace, leave the named member out; repeatable"))
            .option(cl::Option("profile").complete(mcpp::cli::complete::profiles).takes_value().value_name("NAME")
                .help("Build profile: dev (default) | release | dist | <[profile.*] name>"))
            .option(cl::Option("features").takes_value().value_name("LIST")
                .help("Activate root-package features, and a dependency's as <dependency>/<feature>"))
            .action(cmd_fetch))
        .subcommand(cl::App("run").group("PROJECT COMMANDS")
            .description("Build + run a binary target (after `--`, args are passed to it)")
            // Named `bin`, NOT `target`, and the rename is load-bearing.
            //
            // This positional is a BINARY NAME from [[bin]]/src layout. It was
            // called `target` — the same word as the cross-target axis — and
            // ParsedArgs::value() falls back from an unset option to a
            // positional OF THE SAME NAME, so adding `--target` here made
            // every ordinary invocation read the binary name as a triple:
            //
            //     $ mcpp run q
            //     error: unknown target 'q'
            //
            // The name is never read back (cmd_run takes positional(0) by
            // index); it only labels this slot and shows up in --help, where
            // `bin` is the more accurate word anyway. So renaming it is what
            // lets `run` spell the flag `--target` like every other
            // subcommand, instead of being the one command that cannot.
            .arg(cl::Arg("bin").help("Binary name (optional)"))
            .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().multiple().value_name("TRIPLE")
                .help("Cross target triple or target set (same axis as `mcpp build --target`); "
                      "of several, the first this host reaches, its own architecture first"))
            .option(cl::Option("accel").takes_value().value_name("SPEC")
                .help("Device backends and architectures (same axis as `mcpp build --accel`)"))
            .option(cl::Option("no-accel")
                .help("Run the variant built for no accelerator (same as `mcpp build --no-accel`)"))
            // Kept as an alias: it shipped in 2026.8.19.1 as the only spelling
            // `run` accepted, and scripts written against it must keep working.
            .option(cl::Option("target-triple").takes_value().value_name("TRIPLE")
                .help("Alias for --target"))
            .option(cl::Option("package").complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("NAME")
                .help("Run only the named workspace member (namespace.name or package name, then directory; one member: a second -p is refused)"))
            // DECLARED ON THE THREE COMMANDS THAT BUILD BEFORE THEY ACT, AS ON
            // `build`. The value has always reached them: the pre-parse loop
            // above publishes it as MCPP_TOOLCHAIN for every command, and
            // `MCPP_TOOLCHAIN=llvm@22.1.8 mcpp test` compiled with clang, while
            // the spelling the help of `build` teaches was refused here as an
            // unknown option (#634 A10).
            .option(cl::Option("toolchain").complete(mcpp::cli::complete::toolchains).takes_value().value_name("SPEC")
                .help("Build with this toolchain for one invocation, e.g. llvm@22.1.8"))
            .option(cl::Option("sysroot").takes_value().value_name("SYSROOT")
                .help("The target's base for this invocation (= MCPP_SYSROOT): a package, glibc@system, path:<dir>, none"))
            .option(cl::Option("platform").takes_value().value_name("SPEC")
                .help("The target's platform for this invocation (= MCPP_PLATFORM): <name>@<version>, path:<dir>, none"))
            .option(cl::Option("host-platform").takes_value().value_name("SPEC")
                .help("The host graph's platform for this invocation (= MCPP_HOST_PLATFORM)"))
            .option(cl::Option("cache").takes_value().value_name("MODE")
                .help("Global dependency cache: global (default) | local | off"))
            .option(cl::Option("no-cache")
                .help("Deprecated alias for --cache=off (also clears the build dir)"))
            .option(cl::Option("no-runner")
                .help("Execute the artifact directly, ignoring any [target.<triple>].runner (a host that runs it natively)"))
            // THE TWO AXES `build` AND `test` HAVE ALWAYS TAKEN.
            //
            // Both decide WHAT IS BUILT, so without them `run` could only
            // execute whatever a previous `build` happened to leave behind —
            // there was no spelling of `mcpp run` that ran a release artefact,
            // or one built with a feature on.
            //
            // It is the shape the device surface is built around: a board
            // package expresses "emulator" and "hardware" as features, so
            // `mcpp run --features hardware` is what a developer types when the
            // board arrives. That was the one scenario the design could not
            // actually run.
            .option(cl::Option("features").takes_value().value_name("LIST")
                .help("Activate features (comma/space separated), same axis as `mcpp build --features`"))
            .option(cl::Option("profile").complete(mcpp::cli::complete::profiles).takes_value().value_name("NAME")
                .help("Build profile to run (dev | release | <custom>)"))
            .option(cl::Option("release").help("Shorthand for --profile release"))
            .option(cl::Option("dev").help("Shorthand for --profile dev"))
            // THE WAY TO REACH THE ARTEFACT, BY NAME.
            //
            // `mcpp run` is universal — every domain has one. HOW the artefact
            // is reached is not: an MCU is flashed, a service is deployed, a
            // job is submitted. That variation belongs in an OPTION, because a
            // top-level `mcpp flash` is a dead command in every project that is
            // not firmware, and a top-level command surface that varies per
            // project is worse still.
            //
            // The engine knows no names. A package supplies them with
            // `mcpp::runner("<name>", …)`; a project overrides them under
            // `[target.<triple>.runners]`; `--list-runners` reports what THIS
            // project has, which beats a static list of what the engine
            // theoretically supports.
            .option(cl::Option("runner").takes_value().value_name("NAME")
                .help("Reach the artifact by a named runner a package supplied; see --list-runners"))
            .option(cl::Option("list-runners")
                .help("List the named runners this project supplies, and exit"))
            // #622 A10: `mcpp run --format <name>` IS `mcpp pack --format
            // <name>` — the two prepares, the staged tree, the provider's
            // action — followed by the ordinary run of the artifact THAT
            // reported, through the same runner resolution every other `run`
            // uses. Reused verbatim from `mcpp pack`'s option (same value
            // space, same refusal naming what the graph provides) rather than
            // given a run-specific spelling, because it is the same request:
            // "produce this distributable", asked from a command that also
            // executes it afterward.
            .option(cl::Option("pkg-format").takes_value().value_name("FORMAT")
                .help("Run the distributable a `--pkg-format <name>` pack would produce "
                      "(same values as `mcpp pack --pkg-format`); refused together with "
                      "--no-runner"))
            .option(cl::Option("format").takes_value()
                .help("Earlier spelling of --pkg-format"))
            .option(cl::Option("play-game")
                .help("Play a game in the status row while it builds: --play-game=snake|stack|runner, or one at random"))
            .option(cl::Option("print-launch")
                .help("Build, then print how the program would be started (argv, the environment mcpp adds, cwd, runner) as the mcpp.launch envelope, instead of starting it"))
            // RUN FILES (design 2026-11-16 §5): the spelling dirun's `--file
            // HOST=GUEST` already has, for the same concept.
            .option(cl::Option("file").takes_value().multiple().value_name("FROM[=TO]")
                .help("Copy FROM into the run's working directory as TO (default: its name); "
                      "the program then runs in a directory of the build tree, removed after it ends; repeatable"))
            .option(cl::Option("message-format").takes_value().value_name("FMT")
                .help("With --print-launch: human (default) | json (the build's events as NDJSON, then the envelope as the last line)"))
            .action([&passthrough](const cl::ParsedArgs& p) {
                return cmd_run(p, std::span<const std::string>(passthrough));
            }))
        .subcommand(cl::App("test").group("PROJECT COMMANDS")
            .description("Build + run all tests/**/*.cpp (after `--`, args go to each test binary)")
            .arg(cl::Arg("pattern")
                .help("Run only tests whose name contains a PATTERN; several select every test one of them names (optional)"))
            .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().multiple().value_name("TRIPLE")
                .help("Cross target triple or target set (same axis as `mcpp build --target`); "
                      "repeatable: every leg is built, and run where this host reaches it"))
            .option(cl::Option("accel").takes_value().value_name("SPEC")
                .help("Device backends and architectures (same axis as `mcpp build --accel`)"))
            .option(cl::Option("no-accel")
                .help("Test the variant built for no accelerator (same as `mcpp build --no-accel`)"))
            .option(cl::Option("message-format").takes_value().value_name("FMT")
                .help("Output format: human (default) | json (NDJSON, one record per test)"))
            .option(cl::Option("list")
                .help("List (filtered) tests without building or running them"))
            .option(cl::Option("case").takes_value().multiple().value_name("PATTERN")
                .help("Of each test program that implements the test protocol, run the cases PATTERN matches (`*`, `?`; a name without them matches itself and the cases below it); repeatable"))
            .option(cl::Option("cases")
                .help("Build the tests and list the cases of each program that implements the test protocol, running none"))
            .option(cl::Option("guide")
                .help("How this package's tests are written and run: its test frameworks, each with its guide and repository, and the commands for cases; builds nothing"))
            .option(cl::Option("since").takes_value().value_name("COMMIT")
                .help("Only the tests a change since COMMIT affects (committed, uncommitted and new files): a test built from a changed file, or whose files name it; a manifest, lock, build program or header affects every test"))
            .option(cl::Option("changed").takes_value().multiple().value_name("PATH")
                .help("Only the tests a change of PATH affects (relative to the project root); repeatable"))
            .option(cl::Option("seed").takes_value().value_name("N")
                .help("The seed of anything random in a protocol program's cases (MTEST_SEED)"))
            .option(cl::Option("no-runner")
                .help("Run test binaries directly, ignoring any [target.<triple>].runner (a host that runs them natively)"))
            .option(cl::Option("runner").takes_value().value_name("NAME")
                .help("Run tests through this named runner instead of the default runner"))
            .option(cl::Option("print-launch")
                .help("Build the one test PATTERN names, then print how it would be started (the mcpp.launch envelope, as `mcpp run --print-launch` prints) instead of running it; arguments after `--` are in its argv"))
            .option(cl::Option("no-run")
                .help("Build the tests for --target and stop; a build that succeeds is the result (for a target this host cannot execute)"))
            .option(cl::Option("archive").takes_value().value_name("FILE")
                .help("With --no-run: write the built tests to FILE. Without: run the tests FILE holds, building nothing (in a checkout of the same project)"))
            .option(cl::Option("no-programs")
                .help("Build none of the package's programs: the tests take each from the environment's MCPP_BIN_<NAME> (a program built elsewhere); with --no-run --archive, the archive does not carry them and its run's environment names them"))
            .option(cl::Option("shard").takes_value().value_name("I/N")
                .help("Run the I-th of N shards: the run's tests divided by the durations its store measured, longest first, so that N machines running 1/N to N/N run every test once"))
            .option(cl::Option("split").takes_value().value_name("MODE")
                .help("How a test program's cases are run as processes, for this invocation ([test] split): file | case | auto | none"))
            .option(cl::Option("failed")
                .help("Run what failed in the store's last run: its failed cases, or the program whole when it failed outside its cases"))
            .option(cl::Option("timeout").takes_value().value_name("SECS")
                .help("Kill a test still RUNNING after SECS seconds (default 300; 0 = no limit)"))
            .option(cl::Option("build-timeout").takes_value().value_name("SECS")
                .help("Kill a compile/link drive still running after SECS seconds (default 0 = no limit; POSIX only)"))
            .option(cl::Option("workspace-timeout").takes_value().value_name("SECS")
                .help("Start no further member's tests after SECS seconds since the command began, and report what did not run (default 0 = no limit); the build is bounded by --build-timeout"))
            .option(cl::Option("profile").complete(mcpp::cli::complete::profiles).takes_value().value_name("NAME")
                .help("Build profile for the test build: dev (default) | release | dist | <[profile.*] name>"))
            .option(cl::Option("features").takes_value().value_name("LIST")
                .help("Activate root-package features, and a dependency's as <dependency>/<feature>, for the test build (comma-separated)"))
            .option(cl::Option("cap").takes_value().value_name("LIST")
                .help("Pin capability providers (e.g. blas=openblas,lapack=mkl)"))
            .option(cl::Option("strict")
                .help("Treat manifest schema warnings (unknown feature/platform) as errors"))
            .option(cl::Option("package").complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("NAME")
                .help("Run the tests of the named workspace member (namespace.name or package name, then directory); repeat to test several"))
            .option(cl::Option("toolchain").complete(mcpp::cli::complete::toolchains).takes_value().value_name("SPEC")
                .help("Build the tests with this toolchain for one invocation, e.g. llvm@22.1.8"))
            .option(cl::Option("sysroot").takes_value().value_name("SYSROOT")
                .help("The target's base for this invocation (= MCPP_SYSROOT): a package, glibc@system, path:<dir>, none"))
            .option(cl::Option("platform").takes_value().value_name("SPEC")
                .help("The target's platform for this invocation (= MCPP_PLATFORM): <name>@<version>, path:<dir>, none"))
            .option(cl::Option("host-platform").takes_value().value_name("SPEC")
                .help("The host graph's platform for this invocation (= MCPP_HOST_PLATFORM)"))
            .option(cl::Option("cache").takes_value().value_name("MODE")
                .help("Global dependency cache: global (default) | local | off"))
            .option(cl::Option("no-cache")
                .help("Deprecated alias for --cache=off (also clears the build dir)"))
            .option(cl::Option("workspace")
                .help("Run tests for all workspace members"))
            .option(cl::Option("exclude").takes_value().multiple().value_name("NAME")
                .help("With --workspace (or at a virtual workspace root), leave the named member out; repeatable, refused with -p"))
            .option(cl::Option("play-game")
                .help("Play a game in the status row while it builds: --play-game=snake|stack|runner, or one at random"))
            .action([&passthrough](const cl::ParsedArgs& p) {
                const int rc = cmd_test(p, std::span<const std::string>(passthrough));
                if (rc == 0) mcpp::build::sweep_after_build();
                return rc;
            }))
        .subcommand(cl::App("clean").group("PROJECT COMMANDS")
            .description("Remove target/, or with --stale only what no configuration still uses: fingerprint directories, generated sources, build-program groups")
            .option(cl::Option("bmi-cache").help("Also wipe the global build cache (see `mcpp cache clean`)"))
            .option(cl::Option("stale").help("Only remove target/<triple>/<fingerprint>/ directories that no recorded build considers current"))
            .option(cl::Option("dry-run").help("List what would be removed and delete nothing (implies --stale)"))
            .option(cl::Option("report").help("Show where target/ holds its bytes, per configuration and area; removes nothing"))
            .option(cl::Option("older-than").takes_value().value_name("DURATION")
                .help("Keep unrecorded directories written more recently than this, e.g. 12h, 3d (default [build] keep_days, 3d; 0 keeps none; implies --stale)"))
            .action(cmd_clean))
        .subcommand(cl::App("why").group("PROJECT COMMANDS")
            .description("Explain how the target / toolchain / runtime / deps / runners / sources / flags were resolved")
            .arg(cl::Arg("topic").help("target | toolchain | sysroot | runtime | deps | runners | sources | tool | payload | build-programs | compat | flags | platform | features (default: all but flags, platform and features)"))
            .arg(cl::Arg("subject").help("for `tool` and `payload`: the name to look up; for `flags`: the unit, by the end of its path"))
            // `--target` / `--toolchain` make this a QUERY rather than a
            // report on the current directory's default: "what would a build
            // for THIS pair resolve to" is the question the target matrix asks
            // once per cell, and it builds nothing.
            .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value()
                .help("Ask about this target instead of the project's default"))
            .option(cl::Option("toolchain").complete(mcpp::cli::complete::toolchains).takes_value()
                .help("Ask about this toolchain, e.g. llvm@22.1.8"))
            .option(cl::Option("sysroot").takes_value().value_name("SYSROOT")
                .help("The target's base for this invocation (= MCPP_SYSROOT): a package, glibc@system, path:<dir>, none"))
            .option(cl::Option("platform").takes_value().value_name("SPEC")
                .help("The target's platform for this invocation (= MCPP_PLATFORM): <name>@<version>, path:<dir>, none"))
            .option(cl::Option("host-platform").takes_value().value_name("SPEC")
                .help("The host graph's platform for this invocation (= MCPP_HOST_PLATFORM)"))
            .option(cl::Option("features").takes_value().value_name("LIST")
                .help("Resolve with these features, as `build --features` does (root features and <dependency>/<feature>)"))
            .option(cl::Option("format").takes_value().value_name("json")
                .help("Machine-readable output (enveloped; see docs/50-machine-output.md)"))
            .action(cmd_why))
        .subcommand(cl::App("resolve").group("PROJECT COMMANDS")
            .description("Re-resolve the build plan and explain it")
            .option(cl::Option("explain").help("Print resolved toolchain / runtime / deps / runners"))
            .action(cmd_why))
        .subcommand(cl::App("add").group("PROJECT COMMANDS")
            .description("Add a dependency to mcpp.toml")
            .arg(cl::Arg("pkg").help(
                "Exact package spec, e.g. foo@1.0.0 or compat.gtest@1.15.2")
                .required().complete(mcpp::cli::complete::index_packages))
            .option(cl::Option("dev").help(
                "Add to [dev-dependencies] (test-only, e.g. compat.gtest)"))
            .option(cl::Option("build").help(
                "Add to [build-dependencies] (a build plugin or a tool the build runs)"))
            .action(mcpp::pm::commands::cmd_add))
        .subcommand(cl::App("remove").group("PROJECT COMMANDS")
            .description("Remove a dependency from mcpp.toml")
            .arg(cl::Arg("pkg").help("Exact package selector [ns.]name").required()
                .complete(mcpp::cli::complete::dependencies))
            .option(cl::Option("dev").help("Remove from [dev-dependencies]"))
            .option(cl::Option("build").help("Remove from [build-dependencies]"))
            .action(mcpp::pm::commands::cmd_remove))
        .subcommand(cl::App("update").group("PROJECT COMMANDS")
            .description("Re-resolve dependencies and rewrite mcpp.lock")
            .arg(cl::Arg("pkg").help("If given, update only that package"))
            .action(mcpp::pm::commands::cmd_update))
        .subcommand(cl::App("search").group("PROJECT COMMANDS")
            .description("Search packages in configured registries")
            .arg(cl::Arg("keyword").help("Search keyword (substring match); optional with --format json, which then lists every package"))
            .option(cl::Option("all-versions")
                .help("List every published version instead of the latest few"))
            .option(cl::Option("format").takes_value().value_name("FMT")
                .help("json: the mcpp.search envelope (every version, licenses, repo)"))
            .action(cmd_search))
        .subcommand(cl::App("info").group("PROJECT COMMANDS")
            .description("Show one package of the indices: versions, systems, license, features, the add line")
            .arg(cl::Arg("package").help("<namespace>.<name>[@<version>], as `mcpp add` takes it").required())
            .option(cl::Option("format").takes_value().value_name("FMT")
                .help("json: the mcpp.info envelope"))
            .action(cmd_info))
        .subcommand(cl::App("publish").group("PROJECT COMMANDS")
            .description("Publish package to default registry")
            .option(cl::Option("dry-run").help("Print xpkg.lua without uploading"))
            .option(cl::Option("allow-dirty").help("Allow uncommitted changes"))
            .option(cl::Option("tag").takes_value().value_name("TEMPLATE")
                .help("The release's tag, of {version}, {name} and {namespace} (default: v{version})"))
            .option(cl::Option("package").complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("NAME")
                .help("Publish the named workspace member; repeat to publish several under one tag"))
            .option(cl::Option("workspace")
                .help("Publish every workspace member: one archive and one descriptor each, and SHA256SUMS"))
            .option(cl::Option("exclude").takes_value().multiple().value_name("NAME")
                .help("With --workspace: leave the named member out; repeatable"))
            .action(cmd_publish))
        .subcommand(cl::App("pack").group("PROJECT COMMANDS")
            // "archive", not "tarball": a Windows target produces a .zip, and
            // the help said tarball while the code had already stopped
            // agreeing. `--format tar` likewise selects "an archive rather
            // than a plain directory" — WHICH archive follows the artifact,
            // because a .tar.gz full of DLLs is a package most Windows users
            // cannot open without installing something first.
            // Says both shapes, because `[targets.<n>].kind` picks between them
            // and the one-line help is where a reader finds that out. "Bundle
            // into a self-contained archive" described only the program case,
            // which is now half of what this command does.
            .description("Build + package: a program becomes a self-contained "
                         "bundle, a library an interface + prebuilt binaries")
            // NB: a target NAME from [targets.*], not a triple — the same
            // split `mcpp run [target]` has. Its `kind` decides what is
            // packed, so there is no --lib and no --artifact: a program
            // becomes an application bundle, a library becomes a library
            // package. Omit it and mcpp picks the only packable target.
            .arg(cl::Arg("target").help("Target name from [targets.*] (optional)"))
            .option(cl::Option("mode").takes_value()
                .help("What the machine that runs it provides: system | vendored (default) | "
                      "self-contained | static (= --linkage static --mode self-contained)"))
            .option(cl::Option("linkage").takes_value().value_name("static|shared")
                .help("The program's libraries in it (static) or beside it (shared); rebuilds "
                      "with [build] dependency_linkage (default: as the project builds)"))
            .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().multiple()
                .help("A target (x86_64-linux-gnu) or a target set (openkal, linux-musl); "
                      "repeatable: the legs"))
            .option(cl::Option("no-universal")
                .help("Deprecated: a pack of one target packs that target alone"))
            .option(cl::Option("systems").takes_value().multiple().value_name("LIST")
                .help("The runners a self-contained package carries, or the systems single files "
                      "are made for: <os>, <os>-<arch>, all (default: this machine's)"))
            .option(cl::Option("compress").takes_value().value_name("ALG[:LEVEL]")
                .help("The container's compression: gzip (tar default) | zstd | xz | none; "
                      "a zip deflates unless none"))
            .option(cl::Option("merge").takes_value().multiple().value_name("PACKAGE")
                .help("Merge packages this command wrote (legs, systems) into one; "
                      "repeatable, nothing is built"))
            // "plus any format the resolved graph provides", because the
            // values are no longer a fixed list. A package declares one with
            // `mcpp::provides_pack_format` and `--format <name>` dispatches to
            // it; an unknown value names what IS available rather than a
            // constant, so the help text does not have to enumerate them.
            .option(cl::Option("pkg-format").takes_value().value_name("FORMAT")
                .help("The package format: tar | zip | dir | single-file | polyglot | any format the "
                      "resolved graph provides (e.g. appimage, msi, okb), or a list of containers "
                      "of one tree (tar,okb); default: zip for a Windows program, tar elsewhere"))
            .option(cl::Option("format").takes_value()
                .help("Earlier spelling of --pkg-format"))
            .option(cl::Option("output").short_name('o').takes_value()
                .help("Override output path; a directory (ending in /) when the pack writes several files"))
            // Packaging builds RELEASE by default — the artifact leaves this
            // machine. `[build] default-profile` still wins when it is set;
            // this only replaces the "dev" fallback every other command uses.
            .option(cl::Option("profile").complete(mcpp::cli::complete::profiles).takes_value()
                .help("Build profile (default: [build] default-profile, else release)"))
            // The shorthands `build` and `run` take, with their precedence:
            // `--profile` wins over either (#649 E9).
            .option(cl::Option("release").help("Shorthand for --profile release"))
            .option(cl::Option("dev").help("Shorthand for --profile dev"))
            .option(cl::Option("toolchain").complete(mcpp::cli::complete::toolchains).takes_value().value_name("SPEC")
                .help("Build with this toolchain for one invocation, e.g. llvm@22.1.8"))
            .option(cl::Option("sysroot").takes_value().value_name("SYSROOT")
                .help("The target's base for this invocation (= MCPP_SYSROOT): a package, glibc@system, path:<dir>, none"))
            .option(cl::Option("platform").takes_value().value_name("SPEC")
                .help("The target's platform for this invocation (= MCPP_PLATFORM): <name>@<version>, path:<dir>, none"))
            .option(cl::Option("host-platform").takes_value().value_name("SPEC")
                .help("The host graph's platform for this invocation (= MCPP_HOST_PLATFORM)"))
            .option(cl::Option("features").takes_value().value_name("LIST")
                .help("Activate root-package features, and a dependency's as <dependency>/<feature>, for every build pass of the pack (comma-separated)"))
            // `--format` names the PACKAGE format here, so machine output is
            // asked for the way `mcpp test` asks for it (docs/50 §3).
            .option(cl::Option("list-formats")
                .help("Print the formats --format accepts here, the engine's and those the resolved graph provides, as the mcpp.pack.formats envelope"))
            .option(cl::Option("message-format").takes_value().value_name("FMT")
                .help("Output format: human (default) | json (one mcpp.pack envelope on stdout; narration on stderr)"))
            .option(cl::Option("no-strip")
                .help("Ship the artifacts as built (default: strip debug info)"))
            .option(cl::Option("all-programs")
                .help("Ship every program of the package: the one named after it (or the named one) and the others beside it"))
            .option(cl::Option("package").complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("NAME")
                .help("Pack the named workspace member (namespace.name or package name, then directory), as if run in its directory; repeat to pack several, planned and built once"))
            .option(cl::Option("workspace")
                .help("Pack every workspace member that has a program target, planned and built once"))
            .option(cl::Option("exclude").takes_value().multiple().value_name("NAME")
                .help("With --workspace, leave the named member out; repeatable, refused with -p"))
            .option(cl::Option("debug-symbols").takes_value().value_name("DIR")
                .help("Write the separated *.debug files here (default: discard)"))
            .action(cmd_pack))

        // ─── emit (one nested subcommand: xpkg) ────────────────────────
        .subcommand(cl::App("emit").group("PROJECT COMMANDS")
            .description("Generate a document describing this project (xpkg, sbom, build-database) or mcpp (surface)")
            .subcommand(cl::App("xpkg")
                .description("Generate xpkg Lua entry")
                .option(cl::Option("version").short_name('V').takes_value().value_name("VER")
                    .help("Override package version"))
                .option(cl::Option("output").short_name('o').takes_value().value_name("FILE")
                    .help("Write to file instead of stdout"))
                .option(cl::Option("namespace").takes_value().value_name("NS")
                    .help("Package namespace for the emitted descriptor "
                          "(overrides [package] namespace). Emits both "
                          "`namespace` and the fully-qualified `name`"))
                .option(cl::Option("package").takes_value().multiple().value_name("ARCHIVE")
                    .help("Describe packages `mcpp pack` wrote (repeatable): an xim-pkgindex entry "
                          "of the program, from their mcpp-package.json"))
                .option(cl::Option("url").takes_value().value_name("PREFIX")
                    .help("With --package: where the packages are published (<PREFIX>/<file>)"))
                .action(cmd_emit_xpkg))
            // `sbom` belongs HERE rather than at the top level: `emit`
            // already means "generate a document describing this project" and
            // already carries `-o`. A separate `mcpp sbom` would be a second
            // spelling of an abstraction that exists.
            .subcommand(cl::App("sbom")
                .description("Write a CycloneDX bill of materials for the recorded resolution")
                .option(cl::Option("output").short_name('o').takes_value().value_name("FILE")
                    .help("Write to file instead of stdout"))
                .action(mcpp::cli::cmd_sbom))
            // The plan as an S1 build database, planned as `build
            // --configure-only` plans it and written into nothing; the build
            // selectors are `build`'s own (docs/specs/build-database.md).
            .subcommand(cl::App("build-database")
                .description("Print the build plan as an S1 build database, without writing into the project")
                .option(cl::Option("spec").takes_value().value_name("NAME")
                    .help("Document specification: s1 (default; the S1 IDE profile of P2977R2) | compile-commands"))
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Machine-readable output (enveloped; see docs/50-machine-output.md)"))
                .option(cl::Option("output").short_name('o').takes_value().value_name("FILE")
                    .help("Write to file instead of stdout"))
                .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().value_name("TRIPLE")
                    .help("Describe the build for <triple> (same axis as `mcpp build --target`)"))
                .option(cl::Option("toolchain").complete(mcpp::cli::complete::toolchains).takes_value().value_name("SPEC")
                    .help("Describe the build with this toolchain, e.g. llvm@22.1.8"))
                .option(cl::Option("sysroot").takes_value().value_name("SYSROOT")
                    .help("The target's base for this invocation (= MCPP_SYSROOT): a package, glibc@system, path:<dir>, none"))
                .option(cl::Option("platform").takes_value().value_name("SPEC")
                    .help("The target's platform for this invocation (= MCPP_PLATFORM): <name>@<version>, path:<dir>, none"))
                .option(cl::Option("host-platform").takes_value().value_name("SPEC")
                    .help("The host graph's platform for this invocation (= MCPP_HOST_PLATFORM)"))
                .option(cl::Option("accel").takes_value().value_name("SPEC")
                    .help("Device backends and architectures (same axis as `mcpp build --accel`)"))
                .option(cl::Option("no-accel")
                    .help("Describe the variant built for no accelerator"))
                .option(cl::Option("static").help("Describe the build with --static"))
                .option(cl::Option("package").complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("NAME")
                    .help("Describe the named workspace member (namespace.name or package name, then directory); repeat to describe several"))
                .option(cl::Option("profile").complete(mcpp::cli::complete::profiles).takes_value().value_name("NAME")
                    .help("Build profile: dev (default) | release | dist | <[profile.*] name>"))
                .option(cl::Option("release").help("Shorthand for --profile release"))
                .option(cl::Option("dev").help("Shorthand for --profile dev"))
                .option(cl::Option("features").takes_value().value_name("LIST")
                    .help("Activate root-package features, and a dependency's as <dependency>/<feature> (comma-separated)"))
                .option(cl::Option("cap").takes_value().value_name("LIST")
                    .help("Pin capability providers (e.g. blas=openblas,lapack=mkl)"))
                .option(cl::Option("strict")
                    .help("Treat manifest schema warnings (unknown feature/platform) as errors"))
                .option(cl::Option("workspace")
                    .help("Describe all workspace members in one document"))
                .option(cl::Option("exclude").takes_value().multiple().value_name("NAME")
                    .help("With --workspace (or at a virtual workspace root), leave the named member out; repeatable, refused with -p"))
                .action(mcpp::cli::cmd_emit_build_database))
            // The surface is the product's, not a project's; it is a document mcpp writes about
            // itself, and `emit` already means "write a document" (design 2026-11-20 §5.16).
            .subcommand(cl::App("surface")
                .description("List mcpp's commands, flags, manifest keys and reason tokens, one per line")
                .option(cl::Option("output").short_name('o').takes_value().value_name("FILE")
                    .help("Write to file instead of stdout"))
                .action([&self](const cl::ParsedArgs& p) { return mcpp::cli::cmd_emit_surface(*self, p); })))

        // ─── xpkg (descriptor tooling: parse) ──────────────────────────
        .subcommand(cl::App("xpkg").group("PROJECT COMMANDS")
            .description("Inspect / validate xpkg descriptors")
            .subcommand(cl::App("parse")
                .description("Parse a descriptor's mcpp segment exactly as the resolver would (strict: unknown keys are errors)")
                .option(cl::Option("json")
                    .help("Emit machine-readable JSON (legacy payload, kept for ever)"))
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Machine-readable output (enveloped; see docs/50-machine-output.md)"))
                .option(cl::Option("allow-unknown")
                    .help("Downgrade unknown mcpp-segment keys from error to warning"))
                .option(cl::Option("all-os")
                    .help("Validate every per-OS section (linux/macosx/windows), "
                          "not just the running host's"))
                .option(cl::Option("allow-split-name")
                    .help("OBSOLETE (kept accepted so 0.0.105-era index CI keeps "
                          "working): skip the package.name form check. Since "
                          "0.0.106 the canonical form IS the short name, so "
                          "xlings-native descriptors pass without this flag"))
                .action(cmd_xpkg_parse)))

        // ─── resource management ───────────────────────────────────────
        .subcommand(cl::App("toolchain").group("RESOURCE MANAGEMENT")
            .description("Install / list / select / remove C++ toolchains")
            .subcommand(cl::App("list").description("List installed toolchains")
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Machine-readable output (enveloped; see docs/50-machine-output.md)")))
            .subcommand(cl::App("install")
                .description("Install a toolchain via mcpp's xlings")
                // Both `mcpp toolchain install gcc 16.1.0` and `mcpp toolchain
                // install gcc@16.1.0` are accepted, and the version may be
                // partial (`15`, `15.1`) — mcpp resolves to the highest match.
                // With --target the family may be omitted entirely (taken from
                // the target's convention pin):
                //   mcpp toolchain install --target x86_64-windows-gnu
                .arg(cl::Arg("compiler").help("gcc | llvm | msvc | emsdk | android-ndk (or gcc@16.1.0; legacy aliases accepted)"))
                .arg(cl::Arg("version").help("e.g. 16.1.0, 15, 15.1"))
                .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().help(
                    "Install the toolchain payload for <triple> (e.g. x86_64-windows-gnu)"))
                .option(cl::Option("platform").takes_value().value_name("SPEC")
                    .help("With --target: the target's platform for this invocation (= MCPP_PLATFORM)")))
            .subcommand(cl::App("default")
                .description("Set the default toolchain (and optionally the default target)")
                // Same dual-form as `install`: `gcc@16.1.0` or `gcc 16.1.0`,
                // partial versions allowed.
                .arg(cl::Arg("spec").help("<family>[@<version>] (version may be partial)").required())
                .arg(cl::Arg("version").help("(optional, alternative to @-form)"))
                .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().help(
                    "Default build target <triple> (omit = host)")))
            .subcommand(cl::App("remove")
                .description("Uninstall a toolchain")
                // Same dual-form as `default`: `gcc@16.1.0` or `gcc 16.1.0`.
                // NOT partial versions: `default` resolves `gcc 15` to the
                // highest installed 15.x.y, but a removal must name the one
                // payload it deletes, so the version here is exact.
                .arg(cl::Arg("spec")
                    .help("<family>[@<version>] (exact version)")
                    .required())
                .arg(cl::Arg("version").help("(optional, alternative to @-form)"))
                .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().help(
                    "Remove the payload for <triple> instead of the host one")))
            .action(cmd_toolchain_any))
        .subcommand(cl::App("cache").group("RESOURCE MANAGEMENT")
            .description("Inspect and manage the global build cache")
            .subcommand(cl::App("dir")
                .description("Print the cache root (and any pre-v1 cache)")
                .action(cmd_cache_dir))
            .subcommand(cl::App("list")
                .description("List cache entries with size + last-use")
                .option(cl::Option("json")
                    .help("Emit machine-readable JSON (legacy payload, kept for ever)"))
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Machine-readable output (enveloped; see docs/50-machine-output.md)"))
                .action(cmd_cache_list))
            .subcommand(cl::App("info")
                .description("Show details (incl. key inputs) for a cached package")
                .arg(cl::Arg("pkg").help("<pkg>@<ver>").required())
                .action(cmd_cache_info))
            .subcommand(cl::App("prune")
                .description("Drop entries not used within a threshold")
                .option(cl::Option("older-than").takes_value().value_name("N{s|m|h|d}")
                    .help("Age threshold (e.g. 30d)"))
                .action(cmd_cache_prune))
            .subcommand(cl::App("gc")
                .description("LRU-collect package and host tool entries to a size and/or age budget")
                .option(cl::Option("max-size").takes_value().value_name("N{MiB|GiB}")
                    .help("Keep the package cache under this size (e.g. 5GiB)"))
                .option(cl::Option("older-than").takes_value().value_name("N{s|m|h|d}")
                    .help("Also drop entries, and the store's roots, unused for longer than this"))
                .option(cl::Option("dry-run")
                    .help("Say what would be collected, and remove nothing"))
                .action(cmd_cache_gc))
            .subcommand(cl::App("clean")
                .description("Drop cache entries (default: package entries only)")
                .option(cl::Option("deps").help("Drop package entries (default)"))
                .option(cl::Option("std").help("Drop std module entries"))
                .option(cl::Option("tools").help("Drop host tool entries"))
                .option(cl::Option("all").help("Drop every kind of entry"))
                .option(cl::Option("legacy")
                    .help("Remove the unused pre-v1 cache at $MCPP_HOME/bmi"))
                .action(cmd_cache_clean))
            .subcommand(cl::App("verify")
                .description("Check every entry's manifest against the files on disk")
                .action(cmd_cache_verify)))
        .subcommand(cl::App("index").group("RESOURCE MANAGEMENT")
            .description("Manage configured package registries")
            .subcommand(cl::App("list")
                .description("List configured registries")
                .option(cl::Option("format").takes_value().value_name("FMT")
                    .help("json: the mcpp.index envelope"))
                .action(cmd_index_list))
            .subcommand(cl::App("add")
                .description("Add a custom registry")
                .arg(cl::Arg("name").help("Registry name").required())
                .arg(cl::Arg("url").help("Registry URL").required())
                .action(cmd_index_add))
            .subcommand(cl::App("remove")
                .description("Remove a registry")
                .arg(cl::Arg("name").help("Registry name").required())
                .action(cmd_index_remove))
            .subcommand(cl::App("update")
                // #540: the argument selects among the PROJECT's custom
                // indices only. The global repos are always synced wholesale,
                // because `xlings update` has no per-index mode to call — a
                // limitation index_management.cppm has recorded as a follow-up
                // since it was written, in a comment no one typing the command
                // can read. Saying it here is not the fix; it is the honest
                // description until the upstream mode exists.
                .description("Refresh local registry clones "
                             "(global repos always sync in full)")
                .arg(cl::Arg("name").help(
                    "Update only this PROJECT-level custom index "
                    "(the global repos sync regardless)"))
                .action(cmd_index_update))
            .subcommand(cl::App("status")
                .description("Show local index presence/freshness (offline)")
                .action(cmd_index_status))
            .subcommand(cl::App("pin")
                .description("Pin a custom index to a commit rev in mcpp.toml")
                .arg(cl::Arg("name").help("Index name").required())
                .arg(cl::Arg("rev").help("Commit sha (defaults to current lock rev)"))
                .action(cmd_index_pin))
            .subcommand(cl::App("unpin")
                .description("Remove rev pin from a custom index in mcpp.toml")
                .arg(cl::Arg("name").help("Index name").required())
                .action(cmd_index_unpin)))

        // ─── about mcpp itself ─────────────────────────────────────────
        .subcommand(cl::App("self").group("ABOUT MCPP ITSELF")
            .description("Inspect and manage mcpp itself")
            .subcommand(cl::App("init")
                .description("Initialize or repair mcpp sandbox")
                .option(cl::Option("home").takes_value().value_name("PATH")
                    .help("Initialize PATH and remember it from the original home (does not migrate data)"))
                .option(cl::Option("force")
                    .help("Rebuild registry/caches; with --home, replace the default without deleting data"))
                .action(cmd_self_init))
            .subcommand(cl::App("doctor")
                .description("Diagnose mcpp environment health")
                .action(cmd_doctor))
            .subcommand(cl::App("env")
                .description("Print mcpp paths and configuration; with --target, one configuration: toolchain, platform, tools, runner")
                .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().multiple().value_name("TRIPLE")
                    .help("Report this target's configuration (prepared, not built; the project's when run in one); "
                          "a target set or several reports each leg"))
                .option(cl::Option("host")
                    .help("Report the host graph's configuration: what build programs and tools are built for"))
                .option(cl::Option("platform").takes_value().value_name("SPEC")
                    .help("The target's platform for this invocation (= MCPP_PLATFORM): <name>@<version>, path:<dir>, none"))
                .option(cl::Option("host-platform").takes_value().value_name("SPEC")
                    .help("The host graph's platform for this invocation (= MCPP_HOST_PLATFORM)"))
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Machine-readable output (enveloped; see docs/50-machine-output.md)"))
                .action(cmd_env_any))
            .subcommand(cl::App("config")
                .description("Show or modify mcpp's configuration: the mirror, the indices, the retention of build outputs and the provider")
                .option(cl::Option("mirror").takes_value().value_name("CN|GLOBAL|auto")
                    .help("Where downloads are taken from first: CN (GitCode) or GLOBAL (GitHub); auto chooses again"))
                .option(cl::Option("cache-unused-days").takes_value().value_name("DAYS")
                    .help("Collect build-cache entries no build used for DAYS days (default 30; 0 keeps all)"))
                .option(cl::Option("keep-days").takes_value().value_name("DAYS")
                    .help("Sweep a project's build directories no configuration used for DAYS days (default 3; 0 keeps all)"))
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Machine-readable output (enveloped; see docs/50-machine-output.md)"))
                .action(cmd_self_config))
            .subcommand(cl::App("version")
                .description("Show mcpp version")
                .action(cmd_self_version))
            .subcommand(cl::App("completion")
                .description("Write the completion script of a shell into the home and say how to load it")
                .arg(cl::Arg("shell").values({"bash", "zsh", "fish", "powershell"})
                    .help("bash, zsh, fish or powershell; the shell $SHELL names when absent"))
                .option(cl::Option("print").help("Print the script instead of writing it"))
                .action(cmd_self_completion))
            .subcommand(cl::App("explain")
                .description("Explain a code and its remedy: an E code, an MCPP_* diagnostic code or a reason token")
                .arg(cl::Arg("code").help("An E code (E0001), the MCPP_* code of a JSON diagnostic, or a refusal's reason token (layer-cycle)").required())
                .action(cmd_explain_action))
            .subcommand(cl::App("store")
                .description("Compare this home's payloads with its upstreams")
                .subcommand(cl::App("dedupe")
                    .description("List payloads an upstream has the same of; --apply links them")
                    .option(cl::Option("apply").help("Replace each by a link to the upstream's")))
                .action(cmd_self_store)))

        // ─── top-level explain alias ──────────────────────────────────
        // Preserves `mcpp explain E0001` as a shortcut for
        // `mcpp self explain E0001`.
        .subcommand(cl::App("explain").group("ABOUT MCPP ITSELF")
            .description("Explain a code and its remedy: an E code, an MCPP_* diagnostic code or a reason token")
            .arg(cl::Arg("code").help("An E code (E0001), the MCPP_* code of a JSON diagnostic, or a refusal's reason token (layer-cycle)").required())
            .action(cmd_explain_action))

        // ─── bareword `version` alias ─────────────────────────────────
        // cmdline natively handles `--help`/`--version`/`-h`; the bareword
        // `mcpp help` is intercepted by the pre-scan above (prints the
        // canonical usage screen). `mcpp version` is wired through the
        // App so it shows up in the auto-generated subcommand list.
        .subcommand(cl::App("version").group("ABOUT MCPP ITSELF")
            .description("Show mcpp version")
            .action(cmd_self_version))

        // ─── hidden / internal ─────────────────────────────────────────
        .subcommand(cl::App("dyndep").hidden()
            .description("(internal: invoked by ninja) Emit ninja dyndep file from .ddi inputs")
            .option(cl::Option("output").short_name('o').takes_value().value_name("PATH")
                .help("Path to write dyndep file"))
            .option(cl::Option("single").help("Single-file mode: one .ddi → one .dd"))
            .option(cl::Option("bmi-dir").takes_value().value_name("DIR")
                .help("BMI cache directory name (default: gcm.cache)"))
            .option(cl::Option("bmi-ext").takes_value().value_name("EXT")
                .help("BMI file extension (default: .gcm)"))
            .option(cl::Option("module-map").takes_value().value_name("FILE")
                .help("Module name -> BMI path, one `<name> <path>` per line (mcpp#732)"))
            .option(cl::Option("split-module")
                .help("Also emit a record for the provided BMI (two-phase "
                      "schedule: BMI and object are separate edges)"))
            .option(cl::Option("expect-provides").takes_value().value_name("NAME")
                .help("(verification) planned provided module for this TU"))
            .option(cl::Option("expect-imports").takes_value().value_name("CSV")
                .help("(verification) planned imports for this TU, comma-separated"))
            .option(cl::Option("expect-none")
                .help("(verification) planner assumed no provides/imports"))
            .action(cmd_dyndep))
        // Named by generated build.ninja edges and, since 2026.9.13.1, by a
        // build program's own actions through `${mcpp.self}` (docs/30), so
        // the argument shape below is a contract: `stage --verify content
        // --output <dst> <src>` copies one file, creates the destination's
        // parent, and writes only when the bytes differ.
        .subcommand(cl::App("stage").group("TOOLS FOR ACTIONS")
            .description("Copy one file into place: create the destination's parent, write only when the content differs (invoked by build.ninja and by ${mcpp.self} actions)")
            .option(cl::Option("output").short_name('o').takes_value().value_name("PATH")
                .help("Destination path; its parent directory is created"))
            .option(cl::Option("verify").takes_value().value_name("MODE")
                .help("How an existing destination is judged up to date: content (default) | size"))
            .option(cl::Option("list").takes_value().value_name("FILE")
                .help("Place every `<source>\\t<destination>` pair of FILE in one process (#734 E4); several lines naming one destination are its sources"))
            .action(cmd_stage))
        // Named by a build program's actions through `${mcpp.self}` (SPEC-007
        // R3.8): one output, its content decided by the lines after `--` and
        // the files named by `--append`, written only when the bytes differ.
        .subcommand(cl::App("write").group("TOOLS FOR ACTIONS")
            .description("Write the lines after `--`, then each --append file, to --output; write only when the content differs (invoked by ${mcpp.self} actions)")
            .option(cl::Option("output").short_name('o').takes_value().value_name("PATH")
                .help("Destination path; its parent directory is created"))
            .option(cl::Option("append").takes_value().multiple().value_name("FILE")
                .help("A file whose bytes follow the lines, in the order given; declare it as the action's input"))
            .action([&passthrough](const cl::ParsedArgs& p) {
                return cmd_write(p, std::span<const std::string>(passthrough));
            }))
        .subcommand(cl::App("link-output").hidden()
            .description("(internal: invoked by ninja) Remove the row's companions, move a linked artifact aside, then run the linker command after `--` (a running program keeps its file)")
            .option(cl::Option("output").takes_value().value_name("PATH").help("the artifact the command links"))
            .option(cl::Option("companions").takes_value().value_name("SUFFIXES").help("the row's companions, removed before the link (`.wasm`)"))
            .option(cl::Option("aside").help("move the previous artifact aside first (a Windows host)"))
            .option(cl::Option("temporary").help("link under a temporary name in the artifact's directory, then rename it over the artifact (POSIX)"))
            .option(cl::Option("text").takes_value().value_name("ENCODING").help("`console`: the command writes its text in the console's code page, which is read as UTF-8 (link.exe, lib.exe)"))
            .option(cl::Option("expand").help("replace each `@file` with the words it holds, and run an archiver's command once per batch the host's command line holds (an archiver that takes no response file)"))
            .action([&passthrough](const cl::ParsedArgs& p) {
                return cmd_link_output(p, std::span<const std::string>(passthrough));
            }))
        .subcommand(cl::App("platform-step").hidden()
            .description("(internal: invoked by ninja for a platform's link) `capture --out F -- argv…` saves a program's output; `seal --steps F -- <linked> <artifact> [needed…]` runs the platform's seal steps, then publishes")
            .arg(cl::Arg("mode").help("capture | seal"))
            .option(cl::Option("out").takes_value().value_name("PATH").help("capture: the file the output is saved as"))
            .option(cl::Option("steps-hex").takes_value().value_name("HEX").help("seal: the steps, one per line, words separated by a tab, hex-encoded (the command is the steps, so a changed step reseals)"))
            .action([&passthrough](const cl::ParsedArgs& p) {
                return cmd_platform_step(p, std::span<const std::string>(passthrough));
            }))
        .subcommand(cl::App("place-dlls").hidden()
            .description("(internal: invoked by ninja) Place beside a Windows program the DLLs it imports from its runtime search directories")
            .option(cl::Option("output").takes_value().value_name("PATH").help("the stamp to write"))
            .option(cl::Option("depfile").takes_value().value_name("PATH").help("the depfile naming every DLL placed"))
            .option(cl::Option("crt").takes_value().value_name("RULE")
                .help("how the contract governs the MSVC C++ runtime's names: carry | system | static | not-applicable"))
            .option(cl::Option("toolset-crt").takes_value().value_name("DIR")
                .help("the selected toolset's C++ runtime directory"))
            .action(cmd_place_dlls))
        .subcommand(cl::App("coff-def").hidden()
            .description("(internal: invoked by ninja) Discover exports in COFF and LLVM bitcode objects")
            .option(cl::Option("output").takes_value().value_name("PATH").help("the .def to write"))
            .option(cl::Option("name").takes_value().value_name("DLL").help("LIBRARY name recorded in the .def"))
            .option(cl::Option("llvm-cxx").takes_value().value_name("PATH").help("selected LLVM compiler for bitcode inspection"))
            .option(cl::Option("llvm-nm").takes_value().value_name("PATH").help("llvm-nm from the selected LLVM installation"))
            .option(cl::Option("llvm-target").takes_value().value_name("TRIPLE").help("selected target triple"))
            .option(cl::Option("exports-file").takes_value().value_name("PATH").help("the target's `exports` patterns, one per line"))
            .option(cl::Option("required").help("a consumer of this build links the DLL: an empty export surface is an error"))
            .action(cmd_coff_def))
        // The three edges of the detach-codegen schedule. Internal, and named as
        // such: they are only ever invoked by a generated build.ninja.
        .subcommand(cl::App("bmi-compile").hidden()
            .description("(internal) Compile a module interface and return when its BMI is published")
            .option(cl::Option("bmi").takes_value().value_name("PATH").help("BMI this unit publishes"))
            .option(cl::Option("object").takes_value().value_name("PATH"))
            .option(cl::Option("slot").takes_value().value_name("PATH").help("where .log/.rc are kept"))
            .option(cl::Option("self").takes_value().value_name("PATH").help("path to mcpp, re-invoked as supervisor"))
            .option(cl::Option("sem").takes_value().value_name("DIR").help("concurrency token directory"))
            .option(cl::Option("cap").takes_value().value_name("N").help("max concurrent compilers"))
            .option(cl::Option("command-file").takes_value().value_name("PATH").help("file holding the compiler command line"))
            .option(cl::Option("dep-from").takes_value().value_name("PATH").help("scanner depfile to adopt"))
            .option(cl::Option("dep-to").takes_value().value_name("PATH").help("where ninja expects this edge's depfile"))
            .option(cl::Option("relocate").takes_value().value_name("NAMING").help("write below an attempt of its own and publish (design 2026-11-19 §10.6)"))
            .action(cmd_bmi_compile))
        .subcommand(cl::App("bmi-supervise").hidden()
            .description("(internal) Run a compiler to completion and record its status")
            .option(cl::Option("slot").takes_value().value_name("PATH"))
            .option(cl::Option("sem").takes_value().value_name("PATH"))
            .option(cl::Option("cap").takes_value().value_name("N"))
            .option(cl::Option("object").takes_value().value_name("PATH"))
            .option(cl::Option("command-file").takes_value().value_name("PATH"))
            .option(cl::Option("relocation").takes_value().value_name("DIR"))
            .action(cmd_bmi_supervise))
        .subcommand(cl::App("bmi-await").hidden()
            .description("(internal) Join a detached compiler and replay its diagnostics")
            .option(cl::Option("slot").takes_value().value_name("PATH"))
            .option(cl::Option("object").takes_value().value_name("PATH"))
            .action(cmd_bmi_await))
    ;

    // `--agent-skill-doc` at every level of the tree answers from the sheets
    // the build rendered into the binary (docs/mcpp-skills; build.mcpp): no
    // file is read and nothing is asked of the home or the network. The root's
    // index lists the commands in the order the help does.
    std::vector<std::string> listed;
    for (const auto& command : cl::snapshot(app).subcommands) listed.push_back(command.name);
    cl::agent_skills::install_default(app, mcpp::skills::sheets,
        {.help = "Print the command's usage sheet: when to use it, examples, refusals and remedies",
         .root_commands = std::move(listed)});
    return app;
}

int run(int argc, char** argv) {
    namespace cl = mcpplibs::cmdline;

    // `mcpp help <command>...` is `mcpp <command>... --help`, and a bare
    // `mcpp help` the root's: one help, printed from the command tree (design
    // 2026-11-27 §3.9.2). Rewritten before anything reads the words, so the
    // help of `pack` is the one `mcpp pack --help` prints.
    static char helpFlag[] = "--help";
    std::vector<char*> helpWords;
    if (argc > 1 && std::string_view(argv[1]) == "help") {
        helpWords.push_back(argv[0]);
        for (int i = 2; i < argc; ++i) helpWords.push_back(argv[i]);
        helpWords.push_back(helpFlag);
        helpWords.push_back(nullptr);
        argc = static_cast<int>(helpWords.size()) - 1;
        argv = helpWords.data();
    }

    // Internal split-schedule executor. Everything after `--` is the
    // compiler's argv, including flags with the same names as these options.
    // Dispatch before global option scans: child words never configure mcpp.
    if (argc > 1 && std::string_view(argv[1]) == "__compiler-cap") {
        std::filesystem::path semaphore;
        std::filesystem::path output;
        std::filesystem::path depfile;
        std::filesystem::path bmi;
        std::string relocate;
        mcpp::build::schedule::detach::Reading reading;
        bool object = false;
        int cap = 0, i = 2;
        for (; i < argc && std::string_view(argv[i]) != "--"; ++i) {
            const std::string_view option = argv[i];
            // `--output` is an object of a compile: it is kept when the
            // compiler writes the bytes it had.
            if (option == "--object") { object = true; continue; }
            if ((option != "--sem" && option != "--cap" && option != "--output" && option != "--depfile"
                 && option != "--bmi" && option != "--relocate" && option != "--source-dependencies"
                 && option != "--text") || i + 1 >= argc) {
                std::println(libc::stderr(), "error: __compiler-cap: expected --sem <dir> [--cap <N>] [--object] [--bmi <file>] [--relocate <naming>] [--source-dependencies <file>] [--text console] -- <compiler>...");
                return 2;
            }
            const std::string_view value = argv[++i];
            if (option == "--sem") semaphore = value;
            else if (option == "--output") output = value;
            else if (option == "--depfile") depfile = value;
            else if (option == "--bmi") bmi = value;
            else if (option == "--relocate") relocate = value;
            else if (option == "--source-dependencies") reading.sourceDependencies = value;
            else if (option == "--text") {
                if (value != "console") {
                    std::println(libc::stderr(), "error: __compiler-cap: --text takes `console`, not `{}`", value);
                    return 2;
                }
                reading.text = mcpplibs::os::text::encoding::console;
            } else {
                const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), cap);
                if (ec != std::errc{} || end != value.data() + value.size()) return 2;
            }
        }
        // No --cap: the generation's, or MCPP_COMPILER_CAP outside one.
        if (semaphore.empty() || cap < 0 || i + 1 >= argc) return 2;
        std::vector<std::string> command;
        for (++i; i < argc; ++i) command.emplace_back(argv[i]);
        // THE EDGE, MEASURED (design 2026-11-20 §5.6): its start, for the
        // progress line of a long compile, and, once the compiler is reaped,
        // its processor time and largest resident set -- this process starts
        // no other program, so its children's use is the compiler's.
        mcpp::build::progress::record_action_start(output.generic_string());
        const auto unixMs = [] {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::system_clock::now().time_since_epoch()).count();
        };
        const auto started = unixMs();
        // THE UNIT CACHE (design 2026-11-20 §5.3): a compile whose command and
        // read files hold the contents an earlier one's did is placed, not run.
        std::optional<mcpp::build::unit_cache::Cache> units;
        mcpp::build::unit_cache::Unit unit{command, std::filesystem::current_path(), object ? output : std::filesystem::path{}, bmi};
        if (const auto dir = mcpp::invocation::get(mcpp::build::unit_cache::kDirEnv); dir && !dir->empty() && object) {
            std::vector<std::filesystem::path> roots;
            std::istringstream in(mcpp::invocation::get(mcpp::build::unit_cache::kRootsEnv).value_or(""));
            for (std::string line; std::getline(in, line);)
                if (!line.empty()) roots.push_back(mcpp::home::from_utf8(line));
            units.emplace(mcpp::home::from_utf8(*dir), std::move(roots), unit.cwd);
            if (units->serve(unit)) {
                if (const auto file = mcpp::invocation::get(mcpp::build::record::kUsageEnv); file && !file->empty()) {
                    mcpp::build::record::Usage u{output.generic_string(), started, unixMs()};
                    u.served = true;
                    (void)mcpplibs::os::fs::append(mcpp::home::from_utf8(*file), mcpp::build::record::usage_line(u));
                }
                return 0;
            }
        }
        const int status = mcpp::build::schedule::detach::run_capped(command, semaphore, cap, output, depfile, bmi,
                                                                     object, relocate, reading);
        if (status == 0 && units) units->keep(unit);
        else if (object) mcpp::build::unit_cache::Cache::forget(unit);
        if (const auto file = mcpp::invocation::get(mcpp::build::record::kUsageEnv); file && !file->empty()) {
            mcpp::build::record::Usage u{output.generic_string(), started, unixMs()};
            if (const auto used = mcpplibs::os::process::resources(mcpplibs::os::process::of::children)) {
                u.cpuMs = std::chrono::duration<double, std::milli>(used->user + used->system).count();
                u.peakBytes = used->peak_memory;
            }
            (void)mcpplibs::os::fs::append(mcpp::home::from_utf8(*file), mcpp::build::record::usage_line(u));
        }
        return status;
    }

    ReportUnnarrowablePaths reportUnnarrowable_;

    // What a build that waits for this one is told it waits for (mcpp#839):
    // the command as typed, cut where a long argument list would bury it.
    {
        std::string command = "mcpp";
        for (int i = 1; i < argc && command.size() < 80; ++i) {
            command += ' ';
            command += argv[i];
        }
        mcpp::build::dirlock::set_command(std::move(command));
    }

    // THE ONE SHAPE OF A WAIT (design 2026-11-27 §3.7 point 4). The first
    // report names what is waited for, the lock file as given, the last
    // recorded holder and whether that process is visible here, and how to
    // bound the wait; each later report is one line. A holder that is not
    // visible is not known to be gone: it may run in another process
    // namespace, a container, or on a machine sharing the home. The machine
    // stream gets the same facts as `waiting` events.
    mcpp::home::set_wait_reporter([](const mcpp::home::WaitReport& r) {
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        const auto holder = mcpp::home::parse_holder(r.record);
        const bool visible = mcpp::home::holder_visible(holder);
        const auto who = mcpp::home::describe(holder, now);
        if (r.first) {
            mcpp::ui::status("Waiting", std::format("for {}  ({})", r.resource, r.file.string()));
            std::string more = std::format("             last recorded holder: {}{}\n", who,
                holder.pid.empty() ? "" : visible ? ", a process visible here" : ", not a process visible here");
            if (!holder.pid.empty() && !visible)
                more += std::format(
                    "             it may run where this process cannot see it (another process namespace, a "
                    "container, or a machine sharing this home), or be a process that inherited the file; "
                    "`{}` lists the holders on this system\n", mcpp::home::holder_listing(r.file));
            more += "             help: it ends when that process lets go; to stop waiting after a limit, "
                    "--lock-wait <duration>\n";
            mcpp::ui::block(more);
        } else {
            mcpp::ui::status("Waiting", std::format("{}s for {}, held by {}",
                std::chrono::duration_cast<std::chrono::seconds>(r.waited).count(), r.resource, who));
        }
        mcpp::build::result::emit("waiting", {
            {"holder", {{"pid", holder.pid}, {"command", holder.command}, {"client", holder.client},
                        {"startedAt", holder.startedAt}}},
            {"waitedMs", r.waited.count()}, {"path", r.file.string()}, {"resource", r.resource},
            {"holderVisible", visible}});
    });

    // ─── --home <dir>: this run's home (design 2026-10-26 §9.1, SPEC-010) ──
    // Exactly MCPP_HOME for this process: the raw home of the two-step
    // selection, so its locator is still followed. Taken out of argv before
    // anything parses it. After `self init` the flag is that command's own --
    // the home to select persistently -- and stays; a global one naming a
    // different directory beside it is a usage error, the same one naming the
    // same directory is that command's flag written twice.
    std::vector<char*> homeFiltered(argv, argv + argc);
    {
        std::optional<std::string> global;
        std::vector<char*> kept{homeFiltered.front()};
        std::vector<std::string_view> words;
        bool initArgs = false;
        for (std::size_t i = 1; i < homeFiltered.size(); ++i) {
            const std::string_view a = homeFiltered[i];
            if (a == "--") { kept.insert(kept.end(), homeFiltered.begin() + static_cast<std::ptrdiff_t>(i), homeFiltered.end()); break; }
            if (!a.starts_with("-")) {
                words.push_back(a);
                initArgs = initArgs || (words.size() == 2 && words[0] == "self" && words[1] == "init");
            }
            if (!initArgs && (a == "--home" || a.starts_with("--home="))) {
                if (a == "--home") {
                    if (i + 1 >= homeFiltered.size()) {
                        mcpp::ui::error("--home needs a directory");
                        return 2;
                    }
                    global = std::string(homeFiltered[++i]);
                } else global = std::string(a.substr(7));
                continue;
            }
            kept.push_back(homeFiltered[i]);
        }
        if (global) {
            std::error_code ec;
            const auto absolute = std::filesystem::absolute(*global, ec).lexically_normal();
            for (std::size_t i = 1; initArgs && i < kept.size(); ++i) {
                const std::string_view a = kept[i];
                std::string other;
                if (a == "--home" && i + 1 < kept.size()) other = kept[i + 1];
                else if (a.starts_with("--home=")) other = std::string(a.substr(7));
                else continue;
                if (std::filesystem::absolute(other, ec).lexically_normal() != absolute) {
                    mcpp::ui::error(std::format("--home names {} and `self init --home` names {}; give one of them",
                                                absolute.string(), other));
                    return 2;
                }
            }
            mcpp::invocation::set("MCPP_HOME", absolute.string());
            homeFiltered = std::move(kept);
            argc = static_cast<int>(homeFiltered.size());
            argv = homeFiltered.data();
        }
    }

    // A SELF-CONTAINED HOME IS STATED for the programs mcpp starts. It is
    // derived from where this engine is (`<home>/bin/mcpp`), and a build
    // directory's graph runs the engine through its own link (2026-11-12 §17),
    // from which the same home cannot be derived.
    mcpp::home::state_portable_home();

    // ─── --deny <effects> (design 2026-10-26 §5.5) ───────────────────────
    // Published as MCPP_DENY_EFFECTS, the union of what the caller's
    // environment already denies and what the flag adds, for the reason
    // --offline is an env var: the consumers sit in every subsystem. A name
    // that is not a deniable effect is a usage error, before anything runs.
    {
        auto valid = [](std::string_view list) -> std::optional<std::string> {
            std::size_t pos = 0;
            while (pos <= list.size()) {
                auto comma = list.find(',', pos);
                auto item = list.substr(pos, comma == std::string_view::npos ? std::string_view::npos : comma - pos);
                while (!item.empty() && item.front() == ' ') item.remove_prefix(1);
                while (!item.empty() && item.back() == ' ') item.remove_suffix(1);
                const auto& names = mcpp::effects::deniable_effects();
                if (!item.empty() && std::ranges::find(names, item) == names.end())
                    return std::string(item);
                if (comma == std::string_view::npos) break;
                pos = comma + 1;
            }
            return std::nullopt;
        };
        std::string denied = mcpp::invocation::get("MCPP_DENY_EFFECTS").value_or("");
        for (int i = 1; i < argc; ++i) {
            const std::string_view a = argv[i];
            if (a == "--") break;
            std::string value;
            if (a == "--deny") {
                if (i + 1 >= argc) { mcpp::ui::error("--deny needs a list of effects"); return 2; }
                value = argv[i + 1];
            } else if (a.starts_with("--deny=")) value = std::string(a.substr(7));
            else continue;
            denied += (denied.empty() ? "" : ",") + value;
        }
        if (auto bad = valid(denied)) {
            mcpp::ui::error(std::format(
                "--deny / MCPP_DENY_EFFECTS: '{}' is not an effect that can be denied; expected "
                "init-mcpp-home, write-project, write-global-cache, network, exec-build-script", *bad));
            return 2;
        }
        if (!denied.empty()) mcpp::invocation::set("MCPP_DENY_EFFECTS", denied);
    }

    // ─── --lock-wait <duration> (design 2026-11-27 §3.7.2, D10) ───────────
    // The longest any wait of this command for a lock another process holds
    // lasts; published as MCPP_LOCK_WAIT, which the provider's own lock reads
    // as XLINGS_LOCK_TIMEOUT, so one limit governs every wait of the command.
    // A value that is not a duration is a usage error before anything runs.
    {
        std::optional<std::string> stated = mcpp::invocation::get("MCPP_LOCK_WAIT");
        bool fromFlag = false;
        for (int i = 1; i < argc; ++i) {
            const std::string_view a = argv[i];
            if (a == "--") break;
            if (a == "--lock-wait") {
                if (i + 1 >= argc) { mcpp::ui::error("--lock-wait needs a duration (30s, 2m, 1h, 0)"); return 2; }
                stated = argv[i + 1];
                fromFlag = true;
            } else if (a.starts_with("--lock-wait=")) {
                stated = std::string(a.substr(12));
                fromFlag = true;
            }
        }
        if (stated && !stated->empty()) {
            const auto limit = mcpp::home::parse_wait(*stated);
            if (!limit) {
                mcpp::ui::error(std::format("{}: '{}' is not a duration; expected a number with s, m, h or "
                                            "ms (30s, 2m, 1h, 500ms), or 0 for no wait",
                                            fromFlag ? "--lock-wait" : "MCPP_LOCK_WAIT", *stated));
                return 2;
            }
            mcpp::home::state_wait_limit(mcpp::home::WaitSource::Override, limit,
                                         fromFlag ? "--lock-wait" : "MCPP_LOCK_WAIT");
            mcpp::invocation::set("MCPP_LOCK_WAIT", *stated);
        }
    }

    // ─── --quiet / --no-color: pre-scan ─────────────────────────────────
    // The cmdline lib propagates global options into nested subcommand
    // ParsedArgs, but we set ui:: state up-front so that *every* line
    // emitted from the action lambdas (including the very first
    // "Resolving toolchain" banner) honours the user's intent. This is
    // a side-channel only — the global options are still declared on
    // the App below so they show up in --help and pass schema checks.
    for (int i = 1; i < argc; ++i) {
        std::string_view a = argv[i];
        // Everything after a bare `--` belongs to the program being run or the
        // test binary being invoked, not to mcpp. Without this, `mcpp run -- -j 4`
        // reads the child's flag as mcpp's own concurrency setting — `-j` is a
        // common enough flag that this is a matter of when, not whether.
        if (a == "--") break;
        if      (a == "--quiet" || a == "-q") mcpp::ui::set_quiet(true);
        else if (a == "--no-color")           mcpp::ui::disable_color();
        else if (a == "--verbose" || a == "-v") mcpp::log::set_verbose(true);
        // --offline is published as the env var rather than plumbed through
        // BuildOverrides: its consumers are index refresh, package install and
        // toolchain auto-install, which sit in three subsystems and would each
        // need a parameter threaded down. Same shape as MCPP_VERBOSE above, and
        // it makes `MCPP_OFFLINE=1` and `--offline` literally the same switch.
        else if (a == "--offline") mcpp::invocation::set("MCPP_OFFLINE", "1");
        // `--locked` rides the same side channel, and for the stronger form
        // of the same reason: its consumer is the resolution write point deep
        // in mcpp.build.prepare, and it applies to every command that resolves
        // — build, run, test, flash, monitor, debug — so a per-subcommand
        // option would have to be declared six times and threaded six times.
        //
        // It asserts rather than pins: the resolution that happens must equal
        // the one mcpp.lock records, and a difference is reported naming the
        // package that moved. See the check itself for why assertion is the
        // half that reproducibility needs first.
        else if (a == "--locked" || a == "--frozen")
            mcpp::invocation::set("MCPP_LOCKED", "1");
        // `--managed-only` (mcpp#755) rides the same channel: its consumer is
        // the decision record at the end of prepare, for every command that
        // prepares, and the fast paths that would skip that record.
        else if (a == "--managed-only")
            mcpp::invocation::set("MCPP_MANAGED_ONLY", "1");
        // --jobs rides the same side channel as --offline, for the same reason
        // recorded there: its consumer is deep in mcpp.build.execute and
        // threading a parameter down would touch every caller in between.
        // Accepts `--jobs N`, `--jobs=N`, `-j N` and `-jN`.
        else if (a == "--jobs" || a == "-j") {
            if (i + 1 < argc) mcpp::invocation::set("MCPP_JOBS", argv[++i]);
        }
        else if (a.starts_with("--jobs=")) mcpp::invocation::set("MCPP_JOBS", std::string(a.substr(7)));
        // --toolchain rides the same channel, for the same reason: its consumer
        // is deep inside prepare's resolution and threading a parameter down
        // would touch every caller in between.
        else if (a == "--toolchain") {
            if (i + 1 < argc) mcpp::invocation::set("MCPP_TOOLCHAIN", argv[++i]);
        }
        else if (a.starts_with("--toolchain=")) mcpp::invocation::set("MCPP_TOOLCHAIN", std::string(a.substr(12)));
        // --sysroot is `MCPP_SYSROOT` for this invocation (design 2026-10-23
        // §3.3), for the reason --toolchain is: its consumer is the base
        // statement deep in prepare, and the fast paths read the variable to
        // know a build's base changed.
        else if (a == "--sysroot") {
            if (i + 1 < argc) mcpp::invocation::set("MCPP_SYSROOT", argv[++i]);
        }
        else if (a.starts_with("--sysroot=")) mcpp::invocation::set("MCPP_SYSROOT", std::string(a.substr(10)));
        // --platform and --host-platform are `MCPP_PLATFORM` and
        // `MCPP_HOST_PLATFORM` for this invocation (SPEC-013 §3, §6.1), for
        // the reason --sysroot is: the selection is made deep in prepare, and
        // the fast paths read the variables to know the configuration moved.
        else if (a == "--platform") {
            if (i + 1 < argc) mcpp::invocation::set("MCPP_PLATFORM", argv[++i]);
        }
        else if (a.starts_with("--platform=")) mcpp::invocation::set("MCPP_PLATFORM", std::string(a.substr(11)));
        else if (a == "--host-platform") {
            if (i + 1 < argc) mcpp::invocation::set("MCPP_HOST_PLATFORM", argv[++i]);
        }
        else if (a.starts_with("--host-platform="))
            mcpp::invocation::set("MCPP_HOST_PLATFORM", std::string(a.substr(16)));
        else if (a.starts_with("-j") && a.size() > 2)
            mcpp::invocation::set("MCPP_JOBS", std::string(a.substr(2)));
        // --play-game rides the same channel: its value is optional
        // (`--play-game` chooses a game, `--play-game=snake` names one), which
        // the parser's options do not express, and its consumer is the build's
        // report deep in mcpp.build.progress (build output design revision 3,
        // §5.14). The option is also declared on build, run and test below, so
        // that --help lists it and the parser accepts both spellings.
        else if (a == "--play-game") mcpp::invocation::set("MCPP_PLAY_GAME", "random");
        else if (a.starts_with("--play-game="))
            mcpp::invocation::set("MCPP_PLAY_GAME", std::string(a.substr(12)));
    }
    // `--system` (design 2026-10-16 §9.2): the maintenance commands act on
    // the machine's system home, whatever the caller's HOME and MCPP_HOME
    // say. Building as root would write root's files into a user's project,
    // so no other command takes it.
    if (std::ranges::any_of(std::span(argv + 1, argv + argc), [](const char* a) { return std::string_view(a) == "--system"; })) {
        if (std::ranges::any_of(std::span(argv + 1, argv + argc), [](const char* a) {
                const std::string_view arg{a};
                return arg == "--home" || arg.starts_with("--home=");
            })) {
            mcpp::ui::error("--home cannot be combined with --system");
            return 2;
        }
        if (int rc = enter_system_home(argc, argv); rc != 0) return rc;
    }
    // Decline xlings' linker-wrapper path injection, for this process and
    // everything it spawns (openxlings/xlings#540).
    //
    // That wrapper appends `-rpath "$XLINGS_SUBOS_LIB"` to every link it sees.
    // mcpp wants the TAG half of what it does and must refuse the PATH half:
    // `$XLINGS_SUBOS_LIB` names the ACTIVE SHELL's SubOS, which is measurably
    // not the one mcpp resolved — mcpp keeps its own xlings home under
    // `<mcpp home>/registry`, so on an ordinary developer machine the variable
    // points at a different farm backed by a DIFFERENT PHYSICAL glibc payload.
    // Inheriting it would put a second libc on the artifact's search path,
    // which is the one thing rule B exists to prevent. mcpp emits its own farm
    // entry, derived from the binding it actually selected.
    //
    // Set here rather than per link command: the link line has a hard 128KiB
    // ceiling that real workspaces already spend 43% of, and children inherit
    // the environment for free. "The exit must be declared, not inferred" is
    // the rule that negotiation established; the wrapper the index's binutils
    // carries (for xlings 2026.12.5.1 and later) honours it.
    mcpp::invocation::set(
        std::string(mcpp::runtime::search::kLinkerPathInjectionOptOut),
        std::string(mcpp::runtime::search::kLinkerPathInjectionOptOutValue));

    // Env override (observability, esp. CI): MCPP_VERBOSE=<non-empty, not "0">
    // turns on verbose logging for EVERY mcpp invocation — including the ones
    // nested inside e2e test scripts that call $MCPP without flags. Lets a
    // workflow flip on diagnostics globally with one env var. An explicit
    // --quiet still wins (it is processed above and gates the verbose sinks).
    if (auto v = mcpp::invocation::get("MCPP_VERBOSE"); v && *v != "0")
        mcpp::log::set_verbose(true);

    // ─── `pack --help` and the version line ─────────────────────────────
    // The root's help and every other command's come from the command tree.
    // `pack --help` lists its options in two groups, which the tree does not
    // state; the version line is `mcpp X.Y.Z`, the name first, which scripts
    // read.
    if (argc >= 2) {
        std::string_view a = argv[1];
        if (a == "pack")
            for (int i = 2; i < argc; ++i)
                if (std::string_view h = argv[i]; h == "--help" || h == "-h") {
                    print_pack_usage();
                    return 0;
                } else if (h == "--") {
                    break;
                }
        if (a == "--version" || a == "-V") {
            std::println("mcpp {}", mcpp::toolchain::MCPP_VERSION);
            return 0;
        }
    }

    // Every action returns its status, and `App::run` dispatches to the
    // deepest named command at any depth (mcpplibs.cmdline 0.0.4): a parent
    // such as `cache` or `self` carries no dispatch table of its own.

    // ─── `--` passthrough for `mcpp run` / `mcpp test` ──────────────────
    // cmdline natively recognises `--` and dumps everything after it
    // into `parsed.positionals` (with the bare `--` token dropped). For
    // `mcpp run [target] -- args...` we need to distinguish the
    // optional `target` (a real positional) from the passthrough
    // tokens (which must reach the executed binary verbatim, even when
    // they look like `-x` / `--foo`). We split ourselves at the first
    // `--` and present cmdline only the pre-`--` slice; post-args go
    // into `passthrough` and are handed to the action helper directly.
    std::vector<std::string> passthrough;
    std::vector<char*> trimmed_argv(argv, argv + argc);
    {
        for (std::size_t i = 1; i < trimmed_argv.size(); ++i) {
            if (std::string_view(trimmed_argv[i]) != "--") continue;
            for (std::size_t j = i + 1; j < trimmed_argv.size(); ++j)
                passthrough.emplace_back(trimmed_argv[j]);
            trimmed_argv.resize(i);  // drop `--` and everything after
            break;
        }
    }
    int      trimmed_argc = static_cast<int>(trimmed_argv.size());
    char**   trimmed_argp = trimmed_argv.empty() ? nullptr : trimmed_argv.data();

    // ─── The command tree ───────────────────────────────────────────────
    // `emit surface` lists the definition it is part of; it is set once the
    // definition is where it stays.
    const cl::App* self = nullptr;
    auto app = command_tree(passthrough, self);
    self = &app;

    if (argc <= 1) {
        app.print_help();
        return 0;
    }

    // `mcpp __action-stamp [--require-dir <dir>] <stamp>... -- <argv>...` —
    // internal, and absent from the usage text on purpose: nobody types it,
    // ninja does.
    //
    // WHY IT EXISTS. A `role = "check"` action's output is a stamp file, and
    // until now the COMMAND had to create it. Analysers do not: clang-tidy's
    // verdict is its exit code and it writes nothing on success. So every
    // check needed a wrapper script — and an action's command is an argv with
    // no shell assumed, which is right for Windows and is exactly what made
    // the wrapper unwritable there. The role with no ecosystem consumer also
    // had no portable way to acquire one, and that was not a coincidence.
    // `role = "prepare"` (mcpp#702) shares the same stamp -- its command
    // populates a directory rather than writing the stamp itself either.
    //
    // The engine is the portable wrapper. It is already on disk on every
    // platform mcpp runs on, so this needs no shell, no `touch`, and no
    // per-platform spelling.
    //
    // A command that writes its own stamp is unaffected: a stamp the command
    // created or rewrote is left as the command left it, so the
    // pre-2026.8.29.1 wrapper scripts keep working byte-for-byte.
    //
    // EVERY STAMP IS NEWER THAN EVERY INPUT AFTER SUCCESS (R2, design §5.4),
    // in its simple form: the engine creates each stamp that is missing and
    // sets the modification time of each EXISTING one to the present,
    // whether or not the command wrote it. No record of a stamp's time
    // before the run is needed — a stamp feeds no compile or link edge (a
    // blocking `check` or a `prepare` action orders edges through an
    // order-only edge instead), so unconditionally touching a stamp the
    // command already wrote changes no build. Until 2026.9.26.2 an existing
    // stamp was left alone whatever the command did, and every check whose
    // command writes nothing -- clang-tidy, an installer run through
    // `mcpp-deps` -- re-ran on every build after its first input change,
    // because its output stayed older than that input forever.
    // `mcpp __action [--env NAME=VALUE]... [--cwd <dir>] [--require-dir <dir>]
    // [--path-prepend <dir>]... [--stamp <stamp>]... -- <argv>...` is the same
    // wrapper with every part named (mcpp#708): an action that declares `env`
    // or `cwd` is run through it whatever its role, and so is every action of
    // a build for a Windows target whose toolset has a C++ runtime directory:
    // `--path-prepend` puts that directory first on the command's PATH, so a
    // tool the action runs (Qt's moc.exe, a vcpkg port's generator) starts
    // with the toolset's runtime and not with whatever copy a library package
    // happened to ship beside it (the 2026-09-28 design, §2.9). Elsewhere, an
    // action that declares neither keeps the positional `__action-stamp`
    // spelling above, so its command line -- and ninja's command hash for its
    // edge -- is the one an earlier engine wrote, and upgrading re-runs no
    // check and no `prepare`. On the MSVC ABI the first build after upgrading
    // to 2026.9.28.2 re-runs each action once, because its command line gained
    // the directory.
    // `mcpp depfile-filter --raw <file> --out <file> -- <compiler argv>...`
    // (internal: written into build.ninja for GCC on a Windows host, WS2 of
    // the 2026-09-28 design). Runs the compile with inherited stdio and no
    // shell, and on success writes the first record of the raw depfile to
    // `--out` and removes the raw file (mcpp.build.depfile). POSIX chains the
    // equivalent awk program in the rule's shell command instead. Handled
    // before the command-line parser, as `__action` is: everything after `--`
    // is the compiler's argv, and a flag there is not this command's.
    if (std::string_view(argv[1]) == "depfile-filter") {
        std::string raw, out;
        int i = 2;
        for (; i < argc && std::string_view(argv[i]) != "--"; ++i) {
            const std::string_view a = argv[i];
            if ((a == "--raw" || a == "--out") && i + 1 < argc) {
                (a == "--raw" ? raw : out) = argv[++i];
                continue;
            }
            std::println(libc::stderr(), "error: depfile-filter: unknown option '{}'", a);
            return 2;
        }
        if (raw.empty() || out.empty() || i + 1 >= argc) {
            std::println(libc::stderr(),
                "error: depfile-filter requires --raw <file> --out <file> -- <command>...");
            return 2;
        }
        std::vector<std::string> cmd;
        for (++i; i < argc; ++i) cmd.emplace_back(argv[i]);
        bool timedOut = false;
        const int r = mcpp::run::run_exec_deadline(
            cmd, {}, std::chrono::milliseconds(0), &timedOut);
        if (r != 0) return r;
        std::string text;
        {
            std::ifstream in(std::filesystem::path{raw}, std::ios::binary);
            if (!in) {
                std::println(libc::stderr(), "error: depfile-filter: the compile wrote no '{}'", raw);
                return 1;
            }
            text.assign(std::istreambuf_iterator<char>(in), {});
        }
        {
            std::ofstream o(std::filesystem::path{out}, std::ios::binary | std::ios::trunc);
            o << mcpp::build::depfile::first_record(text);
            if (!o) {
                std::println(libc::stderr(), "error: depfile-filter: cannot write '{}'", out);
                return 1;
            }
        }
        std::error_code ec;
        std::filesystem::remove(std::filesystem::path{raw}, ec);
        return 0;
    }

    if (std::string_view(argv[1]) == "__action-stamp"
        || std::string_view(argv[1]) == "__action") {
        const bool named = std::string_view(argv[1]) == "__action";
        int i = 2;
        // `prepare` only: the directory its command populates
        // (`mcpp::action::output_dir`). A flag in both spellings, so it cannot
        // be mistaken for a positional stamp path.
        std::string requireDir;
        std::string progressOutput;
        std::string cwd;
        std::vector<std::pair<std::string, std::string>> env;
        std::vector<std::string> stamps;
        std::vector<std::string> pathPrepend;
        for (; i < argc && std::string_view(argv[i]) != "--"; ++i) {
            const std::string_view a = argv[i];
            const bool takesValue = a == "--require-dir"
                || (named && (a == "--env" || a == "--cwd" || a == "--stamp"
                              || a == "--path-prepend" || a == "--progress"));
            if (!takesValue) {
                if (named) {
                    std::println(libc::stderr(), "error: __action: unknown option '{}'", a);
                    return 2;
                }
                stamps.emplace_back(a);
                continue;
            }
            if (i + 1 >= argc) {
                std::println(libc::stderr(), "error: {} requires a value", a);
                return 2;
            }
            const std::string v = argv[++i];
            if (a == "--require-dir") requireDir = v;
            else if (a == "--progress") progressOutput = v;
            else if (a == "--cwd")    cwd = v;
            else if (a == "--stamp")  stamps.push_back(v);
            else if (a == "--path-prepend") pathPrepend.push_back(v);
            else {
                const auto eq = v.find('=');
                if (eq == std::string::npos || eq == 0) {
                    std::println(libc::stderr(), "error: --env requires NAME=VALUE, got '{}'", v);
                    return 2;
                }
                env.emplace_back(v.substr(0, eq), v.substr(eq + 1));
            }
        }
        if (i >= argc || (!named && stamps.empty())) {
            std::println(libc::stderr(),
                "error: {} requires <stamp>... -- <command>...", argv[1]);
            return 2;
        }
        std::vector<std::string> cmd;
        for (++i; i < argc; ++i) cmd.emplace_back(argv[i]);
        if (cmd.empty()) {
            std::println(libc::stderr(), "error: {} has no command to run", argv[1]);
            return 2;
        }
        // The prepended directories go before the PATH the command would
        // otherwise see: the action's own `env` PATH when it declares one,
        // the inherited one when it does not. On Windows the name is compared
        // without case, as the environment compares it.
        if (!pathPrepend.empty()) {
            constexpr char sep = mcpplibs::os::is_windows ? ';' : ':';
            auto is_path = [](std::string_view k) {
                if (!mcpplibs::os::is_windows) return k == "PATH";
                return k.size() == 4
                    && std::ranges::equal(k, std::string_view("path"), [](char x, char y) {
                           return std::tolower(static_cast<unsigned char>(x)) == y; });
            };
            std::string current;
            auto declared = std::ranges::find_if(env, [&](auto const& kv) { return is_path(kv.first); });
            if (declared != env.end()) current = declared->second;
            else if (auto p = mcpp::invocation::get("PATH")) current = *p;
            std::string joined;
            for (auto const& d : pathPrepend) joined += d + sep;
            joined += current;
            if (declared != env.end()) declared->second = std::move(joined);
            else env.emplace_back("PATH", std::move(joined));
        }
        // The build's report learns that this action started (build progress
        // design 2026-09-29, §6.4), by its first stamp as build.ninja spells
        // it: the step's first output. Nothing is written when the build that
        // runs it reads no progress.
        if (!progressOutput.empty())
            mcpp::build::progress::record_action_start(progressOutput);
        else if (!stamps.empty()) mcpp::build::progress::record_action_start(stamps.front());
        namespace telemetry = mcpp::build::action_progress;
        std::string progressFile;
        if (!progressOutput.empty()) {
            if (auto root = mcpp::invocation::get(telemetry::kRootEnv); root && !root->empty())
                progressFile = mcpplibs::os::fs::utf8(telemetry::channel(
                    mcpplibs::os::fs::from_utf8(*root), progressOutput));
        }
        // A command cannot inherit a parent's channel or allocate siblings.
        std::erase_if(env, [](const auto& entry) {
            return entry.first == telemetry::kFileEnv || entry.first == telemetry::kRootEnv;
        });
        env.emplace_back(std::string(telemetry::kFileEnv), std::move(progressFile));
        env.emplace_back(std::string(telemetry::kRootEnv), "");
        // The command's own ninja, if it runs one (a CMake or vcpkg build),
        // prints ninja's usual status and reports into no file of this
        // build. An action that declares either variable keeps its value.
        auto declares = [&](std::string_view name) {
            return std::ranges::any_of(env, [&](auto const& kv) { return kv.first == name; });
        };
        if (auto ns = mcpp::invocation::get("NINJA_STATUS");
            ns && ns->find("@@mcpp") != std::string_view::npos
            && !declares("NINJA_STATUS"))
            env.emplace_back("NINJA_STATUS", "[%f/%t] ");
        if (!declares(mcpp::build::progress::kStartsEnv))
            env.emplace_back(std::string(mcpp::build::progress::kStartsEnv), "");
        // Stamps and the required directory are named relative to the build
        // directory, where ninja started this process. Anchored before the
        // command's own directory is entered, so `cwd` moves the command and
        // nothing else.
        {
            std::error_code aec;
            for (auto& st : stamps)
                st = std::filesystem::absolute(std::filesystem::path{st}, aec).string();
            if (!requireDir.empty())
                requireDir = std::filesystem::absolute(
                    std::filesystem::path{requireDir}, aec).string();
        }
        if (!cwd.empty()) {
            // The directory the command inherits is a plain absolute path, not
            // `extended_length`'s `\\?\` form: that form is a spelling for
            // opening files. Windows accepts it as the current directory, but
            // a child started there does not recognise it -- an MSYS shell ran
            // in C:\Windows instead (e2e 799) -- and a working directory is
            // limited to MAX_PATH in either spelling.
            std::error_code cec;
            const auto dir = std::filesystem::absolute(std::filesystem::path{cwd}, cec)
                                 .lexically_normal();
            if (!cec) std::filesystem::current_path(dir, cec);
            if (cec) {
                std::println(libc::stderr(), "error: cannot enter the action's directory '{}': {}",
                             cwd, cec.message());
                return 1;
            }
        }
    // `run_exec`: no shell, stdio inherited. The analyser's own output has
        // to reach the terminal unchanged — a check that fails is read by a
        // human, and capturing would either swallow it or reprint it wrapped.
        const int r = mcpp::run::run_exec(cmd, env);
        // The stamps are written ONLY on success. Writing them anyway would
        // make ninja consider the edge satisfied, so the next build would skip
        // a check (or a `prepare`) that had never passed.
        if (r != 0) return r;
        // `prepare`'s post-condition (design §5.4 P, SPEC-007 R3.2/R3.3): the
        // declared directory must exist once the command has succeeded,
        // whether or not the command itself created it — a Qt `lupdate`
        // action's directory, for instance, is an existing source tree it
        // rewrites, never a fresh one. Checked BEFORE any stamp is written,
        // so a missing directory fails the edge exactly as a failing command
        // does: no stamp, and the next build tries again.
        //
        // POPULATED, NOT MERELY PRESENT. ninja creates the parent directory of
        // every declared output before it runs the command, so a stamp declared
        // inside the directory makes the directory exist whatever the command
        // did. The directory therefore has to hold at least one file that is
        // not one of this action's stamps; directories alone do not count.
        // The walk stops at the first such file, so an installed prefix of
        // thousands of files costs one lookup.
        if (!requireDir.empty()) {
            std::error_code ec;
            const auto dir =
                mcpplibs::os::fs::extended(std::filesystem::path{requireDir});
            std::vector<std::filesystem::path> stampPaths;
            for (auto const& s : stamps)
                stampPaths.push_back(std::filesystem::absolute(
                    mcpplibs::os::fs::extended(std::filesystem::path{s}), ec)
                    .lexically_normal());
            bool populated = false;
            if (std::filesystem::is_directory(dir, ec)) {
                for (auto it = std::filesystem::recursive_directory_iterator(
                         dir, std::filesystem::directory_options::skip_permission_denied, ec);
                     !ec && it != std::filesystem::recursive_directory_iterator();
                     it.increment(ec)) {
                    std::error_code tec;
                    if (it->is_directory(tec)) continue;
                    const auto entry = std::filesystem::absolute(it->path(), tec).lexically_normal();
                    if (std::ranges::find(stampPaths, entry) != stampPaths.end()) continue;
                    populated = true;
                    break;
                }
            }
            if (!populated) {
                std::println(libc::stderr(),
                    "error: prepare action succeeded, but its declared "
                    "directory '{}' does not exist or holds no file", requireDir);
                return 1;
            }
        }
        for (auto const& s : stamps) {
            std::error_code ec;
            // Relative to the build directory, which can be deep enough to
            // take the stamp past the Windows path limit (mcpp#641, item 3).
            const auto p = mcpplibs::os::fs::extended(std::filesystem::path{s});
            if (!p.parent_path().empty())
                std::filesystem::create_directories(p.parent_path(), ec);
            if (std::filesystem::exists(p, ec)) {
                std::filesystem::last_write_time(
                    p, std::filesystem::file_time_type::clock::now(), ec);
                if (ec) {
                    std::println(libc::stderr(), "error: cannot update check stamp '{}': {}", s, ec.message());
                    return 1;
                }
                continue;
            }
            std::ofstream out(p, std::ios::trunc);
            if (!out) {
                std::println(libc::stderr(), "error: cannot write check stamp '{}'", s);
                return 1;
            }
        }
        return 0;
    }

    // Legacy `--explain CODE` form (still tested by e2e #22). cmdline
    // wouldn't naturally accept this as a top-level option taking a
    // value (it'd require declaring it on the root App, but then it'd
    // also need to coexist with the `explain` subcommand, which is
    // the form documented going forward). Special-case here before
    // invoking the App.
    if (std::string_view(argv[1]) == "--explain") {
        if (argc < 3) {
            mcpp::ui::error("--explain needs a code: an E code (E0001), an MCPP_* code, or a reason token (layer-cycle)");
            return 2;
        }
        return cmd_explain(argv[2]);
    }

    // What each machine-output command does before it prints anything.
    //
    // Declared here, beside the commands themselves, rather than inside
    // mcpp.wire: the effects of `self env` are a fact about `self env`. A
    // protocol module that knew the command list would mean adding a command
    // in one file and remembering to describe it in another.
    //
    // Path and toolchain queries read defaults in memory. Only commands
    // that request initialization or provisioning declare home creation.
    auto protocol_commands = [] {
        using mcpp::wire::Effect;
        return std::vector<mcpp::wire::CommandEffects>{
            {"self env",       {}},
            {"self config",    {}},
            {"xpkg parse",     {}},
            {"cache list",     {}},
            {"toolchain list", {}},
            // `why toolchain` DECLARES MORE THAN IT USUALLY DOES, AND THAT
            // IS THE CORRECT DIRECTION.
            //
            // It answers a question without building, which reads like a pure
            // query — but the answer comes from `prepare_build`, which resolves
            // the dependency graph. That can fetch packages, install a toolchain
            // payload, write the global cache, and run a dependency's build
            // program during tool provisioning.
            //
            // A client gates on this table BEFORE running anything, so an
            // omission here is a safety claim that is not true. Over-declaring
            // costs one prompt; under-declaring costs the gate.
            {"why toolchain",  {Effect::InitMcppHome, Effect::ReadProject,
                                Effect::Network, Effect::WriteGlobalCache,
                                Effect::ExecBuildScript}},
            // The same prepare, read for its decision record (mcpp#755).
            {"why sources",    {Effect::InitMcppHome, Effect::ReadProject,
                                Effect::Network, Effect::WriteGlobalCache,
                                Effect::ExecBuildScript}},
            // The same resolution as `why toolchain` and as `build
            // --configure-only`, and therefore the same declaration, with one
            // difference that is the command's reason to exist: no
            // `write-project`. Planning writes under the mcpp home.
            {"emit build-database", {Effect::InitMcppHome, Effect::ReadProject,
                                     Effect::Network, Effect::WriteGlobalCache,
                                     Effect::ExecBuildScript}},
            // A build, then a package under `target/dist`: the build's
            // declaration plus `write-project`.
            {"pack",           {Effect::InitMcppHome, Effect::ReadProject,
                                Effect::WriteProject, Effect::Network,
                                Effect::WriteGlobalCache, Effect::ExecBuildScript}},
            // `--message-format json` (design 2026-10-26 §5.1): a build, so
            // everything a build may do.
            {"build",          {Effect::InitMcppHome, Effect::ReadProject,
                                Effect::WriteProject, Effect::Network,
                                Effect::WriteGlobalCache, Effect::ExecBuildScript}},
            // `--print-launch` builds the program and starts nothing.
            {"run --print-launch", {Effect::InitMcppHome, Effect::ReadProject,
                                    Effect::WriteProject, Effect::Network,
                                    Effect::WriteGlobalCache, Effect::ExecBuildScript}},
            // ...and of a test, the one it names.
            {"test --print-launch", {Effect::InitMcppHome, Effect::ReadProject,
                                     Effect::WriteProject, Effect::Network,
                                     Effect::WriteGlobalCache, Effect::ExecBuildScript}},
            // The index is refreshed when older than the search TTL.
            {"search",         {Effect::InitMcppHome, Effect::Network}},
            {"info",           {Effect::InitMcppHome, Effect::ReadProject, Effect::Network}},
            {"index list",     {Effect::InitMcppHome, Effect::ReadProject}},
            // The same planning as `pack`, which runs the build programs that
            // declare formats; nothing is built.
            {"pack --list-formats", {Effect::InitMcppHome, Effect::ReadProject,
                                     Effect::Network, Effect::WriteGlobalCache,
                                     Effect::ExecBuildScript}},
        };
    };

    mcpp::cli::record_global_flags(app, argc, argv);
    // `--protocol-version` is answered before anything else parses, and
    // before any command can decide it needs a project. A client asks this
    // first, in a directory that may not be one.
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--protocol-version") {
            std::println("{}",
                mcpp::wire::protocol_document(protocol_commands()).dump(2));
            return 0;
        }
    }

    // Parse and dispatch separately, rather than `app.run(argc, argv)`.
    //
    // `App::run` prints its parse errors with `std::println` -- to STDOUT --
    // and returns 1. stdout is the channel a machine-readable request owns, so
    // a client doing `mcpp cache list --format json | jq` got
    // `Error: unknown option: --format` fed to its parser, with nothing to
    // distinguish "this mcpp is too old" from "the command failed". stderr was
    // empty.
    //
    // That print lives in mcpplibs.cmdline, a published dependency. Taking the
    // ParseResult here fixes it without a cross-package release, and keeps one
    // rule for the whole CLI: anything mcpp says ABOUT ITSELF goes to stderr.
    //
    // Exit 2 for a usage error, matching `pack --format bogus` -- which was
    // already right, and was the only one of the two that was.
    auto parsed = app.parse(trimmed_argc, trimmed_argp);
    if (!parsed) {
        // `--help` / `--version` come back as a non-error "failure": the
        // parser handled them and printed. Nothing to add, nothing to report.
        if (!parsed.error().is_error()) return 0;
        return usage_error(parsed.error(), std::span(trimmed_argp + 1, trimmed_argp + trimmed_argc));
    }
    // `--agent-skill-doc` is answered here, after the parse and before any
    // action: the sheet needs no project, no home and no network.
    if (auto answered = app.answer_flags(*parsed)) return *answered;
    mcpp::cli::record_invocation(app, *parsed);
    const int action_rc = app.run(*parsed);
    // The run's closing notices come last, after everything the command
    // printed, whatever its exit status (see mcpp::diag::closing).
    mcpp::diag::print_closing(action_rc != 0);
    // A run that stopped before an effect its caller denied exits 5
    // (SPEC-003, design 2026-10-26 D23): the caller's constraint, not a
    // failure of the project, and a script tells the two apart by the status.
    if (action_rc != 0)
        if (auto refused = mcpp::effects::effect_refused()) {
            mcpp::diag::note("cli", std::format("stopped before a denied effect ({}); exit status 5", *refused));
            return 5;
        }
    return action_rc;
}

} // namespace mcpp::cli
