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
import mcpplibs.cmdline;

export namespace mcpp::cli {

int run(int argc, char** argv);
mcpplibs::cmdline::App command_tree(const std::vector<std::string>& passthrough,
                                    const mcpplibs::cmdline::App*& self);

} // namespace mcpp::cli

module :private;

import mcpplibs.mwrap.libc;
import mcpp.build.depfile;
import mcpp.build.schedule.detach_codegen;
import mcpp.cli.cmd_build;
import mcpp.cli.cmd_cache;
import mcpp.cli.cmd_new;
import mcpp.cli.cmd_publish;
import mcpp.cli.cmd_xpkg;
import mcpp.cli.cmd_registry;
import mcpp.cli.cmd_self;
import mcpp.cli.cmd_self_update;
import mcpp.cli.complete;
import mcpp.cli.cmd_toolchain;
import mcpp.pm.commands;
import mcpp.cli.sheet_subjects;  // `--agent-skill-doc` of what a command's argument names
import mcpp.toolchain.fingerprint;   // MCPP_VERSION
import mcpp.toolchain.platform;      // kOkImage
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
import mcpp.ui.terminal;
import mcpplibs.cliui.help.cmdline;
import mcpp.log;
import mcpp.home;              // --system: the system home
import mcpp.diag;               // the single sink for the report below
import mcpp.libs.path_identity;
import mcpp.modgraph.glob;      // take_unnarrowable_paths()

namespace libc = mcpplibs::mwrap::libc::macros;

namespace mcpp::cli {

// The help the words ask for, as a page: a command, what it takes, and where to go on.
mcpplibs::cliui::help::Page help_page(const mcpplibs::cmdline::completions::Command& tree, const mcpplibs::cliui::help::Asked& asked) {
    namespace cliui = mcpplibs::cliui;
    const auto plural = [](std::size_t n, std::string_view what) { return std::format("{} more {}{}", n, what, n == 1 ? "" : "s"); };
    auto page = cliui::help::page(asked, {
        .usage = "Usage", .commands = "Commands", .arguments = "Arguments", .options = "Options", .examples = "Examples",
        .more = [&](std::size_t commands, std::size_t options) {
            return commands == 0 ? plural(options, "option") : options == 0 ? plural(commands, "command")
                                 : std::format("{}, {}", plural(commands, "command"), plural(options, "option"));
        },
        .expert = [&](std::size_t count) { return std::format("{} for experts", plural(count, "command or option")); }});
    if (&asked.command() == &tree)
        page.next.insert(page.next.begin(), {{"mcpp <command> -h", "a command's options and examples"},
                                             {"mcpp --agent-skill-doc", "how an agent uses mcpp; every command takes it"},
                                             {"https://github.com/mcpp-community/mcpp/tree/main/docs", "the documentation"}});
    return page;
}
void show_help(const mcpplibs::cmdline::App& app, std::span<const std::string> words) {
    const auto tree = mcpplibs::cmdline::snapshot(app);
    mcpplibs::cliui::show(help_page(tree, mcpplibs::cliui::help::asked(tree, words)), mcpplibs::cliui::screen::Kind::Text);
}

// A command that only holds others, named without one of them: they are listed. 2, as every usage error.
std::optional<int> missing_command(const mcpplibs::cmdline::App& app, std::span<const std::string> words) {
    namespace cliui = mcpplibs::cliui;
    const auto tree = mcpplibs::cmdline::snapshot(app);
    const auto asked = cliui::help::asked(tree, words);
    if (asked.path.size() == 1 || !asked.command().args.empty()) return std::nullopt;
    const auto page = help_page(tree, asked);
    if (page.groups.empty()) return std::nullopt;
    std::string names;
    for (const auto& entry : page.groups | std::views::transform(&cliui::help::Group::entries) | std::views::join)
        names += (names.empty() ? "" : ", ") + entry.syntax;
    const auto summary = std::format("`{}` takes a command", asked.line());
    const auto help = std::format("{} <command> -h", asked.line());
    if (!mcpp::ui::in_blocks(mcpp::ui::terminal::Stream::Err)) {
        mcpp::ui::error(std::format("{}: {}\n  help: `{}` prints what one takes", summary, names, help));
        return 2;
    }
    cliui::show(cliui::Message{.mark = cliui::Mark::Failed, .summary = summary}, cliui::screen::Kind::Message, cliui::screen::Stream::Err);
    cliui::show(cliui::help::Page{.groups = page.groups, .next = {{help, "what one takes"}}}, cliui::screen::Kind::Text, cliui::screen::Stream::Err);
    return 2;
}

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
    if (!e.suggestions.empty() && mcpp::ui::in_blocks(mcpp::ui::terminal::Stream::Err)) {
        for (const auto& name : e.suggestions)
            text += std::format("\n  help: `{}` is the closest {}", unknownCommand ? std::format("{} {}", command, name) : name,
                                unknownCommand ? "command" : "option");
    } else if (!e.suggestions.empty()) {
        std::string names;
        for (const auto& name : e.suggestions) names += std::format("{}`{}`", names.empty() ? "" : ", ", name);
        text += std::format("\n  help: the closest {}{}: {}", unknownCommand ? "command" : "option",
                            e.suggestions.size() == 1 ? "" : "s", names);
    }
    // A word that is a topic or a package has a sheet, and an agent that typed it as a command
    // was looking for one.
    if (unknownCommand && command == "mcpp") {
        const auto word = std::ranges::find_if(words, [](std::string_view w) { return !w.starts_with('-'); });
        if (word != words.end() && mcpp::cli::answers_word(*word))
            text += std::format("\n  help: `mcpp --agent-skill-doc {}` prints how to use it", *word);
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
    // inherited from the directory decides. An ok image cannot set the mask:
    // openkal states no creation mask (mcpplibs.os leaves it undefined there),
    // so the inherited one stands, and is said.
    if constexpr (mcpp::toolchain::platform::kOkImage) {
        if (mcpplibs::os::host() != mcpplibs::os::platform::windows)
            mcpp::diag::degraded("home/creation-mask",
                "this mcpp is an ok image, which cannot set the process's creation mask (umask)",
                "the system home's files take the mask this command inherited; one that denies more than 022 "
                "leaves them unreadable to the machine's other users",
                "run `umask 022` before the command, or maintain the system home with a native mcpp");
    } else if constexpr (mcpplibs::os::is_posix) {
        mcpplibs::os::posix::set_creation_mask(022);
    }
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
        .description("build tool and package manager for C++23 modules")
        // Completion is the library's (design 2026-11-27 §4.11): `mcpp
        // __complete <words>` answers from this tree, and `mcpp self
        // completion` writes the adapter a shell reads.
        .completion({.command = ""})
        // The help is an index (design 2026-12-06 §4.2): five sections by what
        // a command acts on, one line a command, the rest under `--help --all`
        // and in the sheets. Its page is drawn by mcpplibs.cliui (`show_help`).
        .help_options({.groups_as_sections = true, .help_command = true,
                       .layout = cl::HelpLayout::compact})
        .option(cl::Option("quiet").short_name('q').global()
            .help("Print results and errors only"))
        .option(cl::Option("verbose").short_name('v').global()
            .help("Print each step"))
        .option(cl::Option("offline").global()
            .help("Use no network"))
        // Declared here as well as read in the pre-pass: the pre-pass sets the
        // env var, and this makes the parser accept the token instead of
        // rejecting it as unknown. Both halves are needed, which is exactly the
        // arrangement `--offline` above already has.
        .option(cl::Option("locked").global()
            .help("Refuse a resolution that differs from mcpp.lock"))
        .option(cl::Option("no-color").global()
            .help("Print without colours"))
        .option(cl::Option("deny").takes_value().value_name("effects").global().level(cl::Level::more)
            .help("Stop before these effects, exit 5 (MCPP_DENY_EFFECTS)"))
        .option(cl::Option("system").global().level(cl::Level::more)
            .help("Maintain the machine's system home"))
        .option(cl::Option("frozen").global().level(cl::Level::more)
            .help("Alias for --locked"))
        .option(cl::Option("managed-only").global().level(cl::Level::more)
            .help("Refuse a tool that does not come from the indices"))
        .option(cl::Option("reproducibility").takes_value().value_name("strict|default|relaxed").global().level(cl::Level::more)
            .help("How fixed a build's inputs are (MCPP_REPRODUCIBILITY)"))
        .option(cl::Option("lock-wait").takes_value().value_name("duration").global().level(cl::Level::more)
            .help("Wait this long for another mcpp's lock (MCPP_LOCK_WAIT)"))

        // Answers "what do you speak" without spawning a command that might
        // fail. An optimisation, NOT the client's detection rule: on any mcpp
        // predating it this is itself an unknown option, so a client must
        // still detect the protocol by parsing stdout for schemaVersion+kind.
        .option(cl::Option("protocol-version").level(cl::Level::more)
            .help("Print the machine-output protocol (JSON)"))

        .subcommand(cl::App("new").group("Project")
            .description("Create a package from a template")
            .example("mcpp new hello")
            .example("mcpp new mathlib --template lib")
            .related({"build", "run", "add"})
            // not .required(): `--list-templates` runs without a name
            // (cmd_new validates presence for project creation itself).
            .arg(cl::Arg("name").help("Package directory name"))
            .option(cl::Option("template").short_name('t').takes_value().value_name("spec")
                .help("bin (default), lib, platform, or <pkg>[@<ver>][:<name>]"))
            .option(cl::Option("list-templates").takes_value().value_name("package")
                .help("List the templates of a package"))
            .option(cl::Option("vcs").takes_value().value_name("git|none")
                .help("Whether the package gets a repository (default git)"))
            .action(cmd_new))
        .subcommand(cl::App("build").group("Project")
            .description("Build the package")
            .example("mcpp build")
            .example("mcpp build --release")
            .example("mcpp build --target x86_64-linux-musl --static")
            .related({"run", "test", "why"})
            .option(cl::Option("configure-only").level(cl::Level::more)
                .help("Generate compile_commands.json without compiling or linking"))
            .option(cl::Option("print-fingerprint").level(cl::Level::more)
                .help("Show toolchain fingerprint and 11 inputs"))
            .option(cl::Option("cache").level(cl::Level::more).takes_value().value_name("global|local|off")
                .help("The dependency cache (default global)"))
            .option(cl::Option("jobs").short_name('j').takes_value().value_name("n|auto")
                .help("Concurrent compiles; auto sizes from cores and memory"))
            .option(cl::Option("toolchain").complete(mcpp::cli::complete::toolchains).takes_value().value_name("spec")
                .help("Build with this toolchain, e.g. llvm@22.1.8"))
            .option(cl::Option("sysroot").level(cl::Level::more).takes_value().value_name("sysroot")
                .help("The target's base: a package, path:<dir> or none"))
            .option(cl::Option("platform").level(cl::Level::more).takes_value().value_name("spec")
                .help("The target's platform: <name>@<version>, path:<dir>, none"))
            .option(cl::Option("host-platform").level(cl::Level::more).takes_value().value_name("spec")
                .help("The host graph's platform"))
            .option(cl::Option("no-cache").level(cl::Level::more)
                .help("Deprecated: --cache off"))
            .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().value_name("triple").multiple().help("A target triple or a target set; repeatable"))
            .option(cl::Option("accel").level(cl::Level::more).takes_value().value_name("spec")
                .help("Device backends and architectures (cuda12.8+{sm_89})"))
            .option(cl::Option("no-accel").level(cl::Level::more)
                .help("Target no accelerator, ignoring [build] accel"))
            .option(cl::Option("static").help("Link statically (-static); pair with a musl target"))
            .option(cl::Option("package").complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("name")
                .help("Build this workspace member; repeatable"))
            .option(cl::Option("profile").complete(mcpp::cli::complete::profiles).takes_value().value_name("name")
                .help("dev (default), release, dist or a [profile.*] name"))
            .option(cl::Option("release").help("Shorthand for --profile release"))
            .option(cl::Option("dev").help("Shorthand for --profile dev (-O0 -g)"))
            .option(cl::Option("features").takes_value().value_name("list")
                .help("Features, and <dependency>/<feature>, comma-separated"))
            .option(cl::Option("cap").level(cl::Level::more).takes_value().value_name("list")
                .help("Pin capability providers (blas=openblas)"))
            .option(cl::Option("strict").level(cl::Level::more)
                .help("Treat manifest warnings as errors"))
            .option(cl::Option("workspace")
                .help("Build all workspace members"))
            .option(cl::Option("exclude").takes_value().multiple().value_name("name")
                .help("With --workspace, leave this member out; repeatable"))
            .option(cl::Option("play-game").level(cl::Level::more)
                .help("Play a game while it builds: snake, stack or runner"))
            .option(cl::Option("message-format").level(cl::Level::more).takes_value().value_name("human|json")
                .help("json: NDJSON events, then the mcpp.build envelope"))
            .action([](const cl::ParsedArgs& p) {
                const int rc = cmd_build(p);
                if (rc == 0) mcpp::build::sweep_after_build();
                return rc;
            }))
        .subcommand(cl::App("run").group("Project")
            .description("Build and run a program")
            .example("mcpp run")
            .example("mcpp run server -- --port 8080")
            .example("mcpp run --release")
            .related({"build", "test", "pack"})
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
            .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().multiple().value_name("triple")
                .help("A target triple or set; the first this host reaches"))
            .option(cl::Option("accel").level(cl::Level::more).takes_value().value_name("spec")
                .help("Device backends and architectures, as for build"))
            .option(cl::Option("no-accel").level(cl::Level::more)
                .help("Run the variant built for no accelerator"))
            // Kept as an alias: it shipped in 2026.8.19.1 as the only spelling
            // `run` accepted, and scripts written against it must keep working.
            .option(cl::Option("target-triple").level(cl::Level::more).takes_value().value_name("triple")
                .help("Alias for --target"))
            .option(cl::Option("package").complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("name")
                .help("Run this workspace member"))
            // DECLARED ON THE THREE COMMANDS THAT BUILD BEFORE THEY ACT, AS ON
            // `build`. The value has always reached them: the pre-parse loop
            // above publishes it as MCPP_TOOLCHAIN for every command, and
            // `MCPP_TOOLCHAIN=llvm@22.1.8 mcpp test` compiled with clang, while
            // the spelling the help of `build` teaches was refused here as an
            // unknown option (#634 A10).
            .option(cl::Option("toolchain").complete(mcpp::cli::complete::toolchains).takes_value().value_name("spec")
                .help("Build with this toolchain, e.g. llvm@22.1.8"))
            .option(cl::Option("sysroot").level(cl::Level::more).takes_value().value_name("sysroot")
                .help("The target's base: a package, path:<dir> or none"))
            .option(cl::Option("platform").level(cl::Level::more).takes_value().value_name("spec")
                .help("The target's platform: <name>@<version>, path:<dir>, none"))
            .option(cl::Option("host-platform").level(cl::Level::more).takes_value().value_name("spec")
                .help("The host graph's platform"))
            .option(cl::Option("cache").level(cl::Level::more).takes_value().value_name("global|local|off")
                .help("The dependency cache (default global)"))
            .option(cl::Option("no-cache").level(cl::Level::more)
                .help("Deprecated: --cache off"))
            .option(cl::Option("no-runner").level(cl::Level::more)
                .help("Run the program directly, ignoring a runner"))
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
            .option(cl::Option("features").takes_value().value_name("list")
                .help("Features, and <dependency>/<feature>, comma-separated"))
            .option(cl::Option("profile").complete(mcpp::cli::complete::profiles).takes_value().value_name("name")
                .help("dev (default), release, dist or a [profile.*] name"))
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
            .option(cl::Option("runner").takes_value().value_name("name")
                .help("Reach the program through a named runner"))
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
            .option(cl::Option("pkg-format").level(cl::Level::more).takes_value().value_name("format")
                .help("Run the package a pack of this format produces"))
            .option(cl::Option("format").level(cl::Level::more).takes_value().value_name("format")
                .help("Earlier spelling of --pkg-format"))
            .option(cl::Option("play-game").level(cl::Level::more)
                .help("Play a game while it builds: snake, stack or runner"))
            .option(cl::Option("print-launch").level(cl::Level::more)
                .help("Print how the program would start; start nothing"))
            // RUN FILES (design 2026-11-16 §5): the spelling dirun's `--file
            // HOST=GUEST` already has, for the same concept.
            .option(cl::Option("file").level(cl::Level::more).takes_value().multiple().value_name("from[=to]")
                .help("Copy a file into the run's directory; repeatable"))
            .option(cl::Option("message-format").level(cl::Level::more).takes_value().value_name("human|json")
                .help("With --print-launch: events, then the envelope"))
            .action([&passthrough](const cl::ParsedArgs& p) {
                return cmd_run(p, std::span<const std::string>(passthrough));
            }))
        .subcommand(cl::App("test").group("Project")
            .description("Build and run the tests")
            .example("mcpp test")
            .example("mcpp test unit/math")
            .example("mcpp test --list")
            .related({"build", "run"})
            .arg(cl::Arg("pattern")
                .help("Run only the tests whose name contains it"))
            .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().multiple().value_name("triple")
                .help("A target triple or set; repeatable"))
            .option(cl::Option("accel").level(cl::Level::more).takes_value().value_name("spec")
                .help("Device backends and architectures, as for build"))
            .option(cl::Option("no-accel").level(cl::Level::more)
                .help("Test the variant built for no accelerator"))
            .option(cl::Option("message-format").level(cl::Level::more).takes_value().value_name("human|json")
                .help("json: one record per test (NDJSON)"))
            .option(cl::Option("list")
                .help("List (filtered) tests without building or running them"))
            .option(cl::Option("case").takes_value().multiple().value_name("pattern")
                .help("Run the cases a pattern matches (*, ?); repeatable"))
            .option(cl::Option("cases").level(cl::Level::more)
                .help("List the cases of each protocol program; run none"))
            .option(cl::Option("guide")
                .help("How this package's tests are written and run"))
            .option(cl::Option("since").takes_value().value_name("commit")
                .help("Only the tests a change since this commit affects"))
            .option(cl::Option("changed").level(cl::Level::more).takes_value().multiple().value_name("path")
                .help("Only the tests a change of this path affects"))
            .option(cl::Option("seed").level(cl::Level::more).takes_value().value_name("n")
                .help("The seed of random cases (MTEST_SEED)"))
            .option(cl::Option("no-runner").level(cl::Level::more)
                .help("Run the tests directly, ignoring a runner"))
            .option(cl::Option("runner").level(cl::Level::more).takes_value().value_name("name")
                .help("Run the tests through this named runner"))
            .option(cl::Option("print-launch").level(cl::Level::more)
                .help("Print how the named test would start; run nothing"))
            .option(cl::Option("no-run").level(cl::Level::more)
                .help("Build the tests and stop"))
            .option(cl::Option("archive").level(cl::Level::more).takes_value().value_name("file")
                .help("With --no-run, write the tests here; else run them"))
            .option(cl::Option("no-programs").level(cl::Level::more)
                .help("Take the package's programs from MCPP_BIN_<NAME>"))
            .option(cl::Option("shard").level(cl::Level::more).takes_value().value_name("i/n")
                .help("Run the i-th of n shards, balanced by duration"))
            .option(cl::Option("split").level(cl::Level::more).takes_value().value_name("file|case|auto|none")
                .help("How a program's cases run as processes"))
            .option(cl::Option("failed")
                .help("Run what failed in the last run"))
            .option(cl::Option("timeout").takes_value().value_name("secs")
                .help("Kill a test running longer (default 300; 0: none)"))
            .option(cl::Option("build-timeout").level(cl::Level::more).takes_value().value_name("secs")
                .help("Kill a compile running longer (default 0: none)"))
            .option(cl::Option("workspace-timeout").level(cl::Level::more).takes_value().value_name("secs")
                .help("Start no member's tests after this long (0: none)"))
            .option(cl::Option("profile").complete(mcpp::cli::complete::profiles).takes_value().value_name("name")
                .help("dev (default), release, dist or a [profile.*] name"))
            .option(cl::Option("features").takes_value().value_name("list")
                .help("Features, and <dependency>/<feature>, comma-separated"))
            .option(cl::Option("cap").level(cl::Level::more).takes_value().value_name("list")
                .help("Pin capability providers (blas=openblas)"))
            .option(cl::Option("strict").level(cl::Level::more)
                .help("Treat manifest warnings as errors"))
            .option(cl::Option("package").complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("name")
                .help("Test this workspace member; repeatable"))
            .option(cl::Option("toolchain").complete(mcpp::cli::complete::toolchains).takes_value().value_name("spec")
                .help("Build with this toolchain, e.g. llvm@22.1.8"))
            .option(cl::Option("sysroot").level(cl::Level::more).takes_value().value_name("sysroot")
                .help("The target's base: a package, path:<dir> or none"))
            .option(cl::Option("platform").level(cl::Level::more).takes_value().value_name("spec")
                .help("The target's platform: <name>@<version>, path:<dir>, none"))
            .option(cl::Option("host-platform").level(cl::Level::more).takes_value().value_name("spec")
                .help("The host graph's platform"))
            .option(cl::Option("cache").level(cl::Level::more).takes_value().value_name("global|local|off")
                .help("The dependency cache (default global)"))
            .option(cl::Option("no-cache").level(cl::Level::more)
                .help("Deprecated: --cache off"))
            .option(cl::Option("workspace")
                .help("Run tests for all workspace members"))
            .option(cl::Option("exclude").takes_value().multiple().value_name("name")
                .help("With --workspace, leave this member out; repeatable"))
            .option(cl::Option("play-game").level(cl::Level::more)
                .help("Play a game while it builds: snake, stack or runner"))
            .action([&passthrough](const cl::ParsedArgs& p) {
                const int rc = cmd_test(p, std::span<const std::string>(passthrough));
                if (rc == 0) mcpp::build::sweep_after_build();
                return rc;
            }))
        .subcommand(cl::App("clean").group("Project")
            .description("Remove build outputs")
            .example("mcpp clean")
            .example("mcpp clean --stale")
            .example("mcpp clean --report")
            .related({"cache", "build"})
            .option(cl::Option("bmi-cache").help("Also remove the global build cache"))
            .option(cl::Option("stale").help("Remove only what no recorded build uses"))
            .option(cl::Option("dry-run").help("List what --stale would remove; remove nothing"))
            .option(cl::Option("keep-latest").help("Keep the last build of each target and profile"))
            .option(cl::Option("report").help("Show where target/ holds its bytes; remove nothing"))
            .option(cl::Option("older-than").takes_value().value_name("duration")
                .help("With --stale, keep what is newer (default 3d)"))
            .action(cmd_clean))
        .subcommand(cl::App("search").group("Packages")
            .description("Find packages by keyword")
            .example("mcpp search cmdline")
            .example("mcpp search json --format json")
            .related({"info", "add", "index"})
            .arg(cl::Arg("keyword").help("A word of the name or the description"))
            .option(cl::Option("all-versions")
                .help("List every version"))
            .option(cl::Option("format").takes_value().value_name("json")
                .help("Print the mcpp.search envelope"))
            .action(cmd_search))
        .subcommand(cl::App("info").group("Packages")
            .description("Show one package")
            .example("mcpp info mcpplibs.cmdline")
            .example("mcpp info xim:fx")
            .example("mcpp info mcpplibs.cmdline --agent-skill-doc")
            .related({"search", "add"})
            .arg(cl::Arg("package").help("namespace.name or index:name, then @version").required())
            .option(cl::Option("fetch")
                .help("Download the package to read its manifest and files"))
            .option(cl::Option("lines").takes_value().value_name("n|all")
                .help("Lines of the package's sheet, with --agent-skill-doc"))
            .option(cl::Option("format").takes_value().value_name("json")
                .help("Print the mcpp.info envelope"))
            .action(cmd_info))
        .subcommand(cl::App("add").group("Packages")
            .description("Add a dependency or a tool")
            .example("mcpp add mcpplibs.cmdline")
            .example("mcpp add compat.gtest@1.15.2 --dev")
            .example("mcpp add xim:fx@39.2.0 --when run")
            .related({"search", "info", "remove"})
            .arg(cl::Arg("pkg").help("A package, @version optional: mcpplibs.cmdline, xim:fx")
                .required().complete(mcpp::cli::complete::index_packages))
            .option(cl::Option("dev").help("Add to [dev-dependencies]: a library the tests use"))
            .option(cl::Option("build").help("Add to [build-dependencies]: a plugin or a build tool"))
            .option(cl::Option("when").takes_value().value_name("build|run|dev")
                .help("When a tool is installed (default build)"))
            .action(mcpp::pm::commands::cmd_add))
        .subcommand(cl::App("remove").group("Packages")
            .description("Remove a dependency or a tool")
            .example("mcpp remove mcpplibs.cmdline")
            .example("mcpp remove xim:fx")
            .related({"add", "update"})
            .arg(cl::Arg("pkg").help("The dependency: namespace.name or index:name").required()
                .complete(mcpp::cli::complete::dependencies))
            .option(cl::Option("dev").help("Remove from [dev-dependencies]"))
            .option(cl::Option("build").help("Remove from [build-dependencies]"))
            .action(mcpp::pm::commands::cmd_remove))
        .subcommand(cl::App("update").group("Packages")
            .description("Update the locked versions")
            .example("mcpp update")
            .example("mcpp update mcpplibs.cmdline")
            .related({"add", "resolve"})
            .arg(cl::Arg("pkg").help("If given, update only that package"))
            .action(mcpp::pm::commands::cmd_update))
        .subcommand(cl::App("fetch").group("Packages")
            .description("Download what a build needs")
            .example("mcpp fetch")
            .example("mcpp fetch --to bundle/")
            .example("mcpp fetch --from bundle/")
            .related({"build", "cache"})
            .option(cl::Option("to").takes_value().value_name("dir")
                .help("Then write what the build uses into this directory"))
            .option(cl::Option("from").takes_value().value_name("dir")
                .help("First take what `mcpp fetch --to` wrote"))
            .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().value_name("triple").multiple().help("A target triple or set; repeatable"))
            .option(cl::Option("toolchain").complete(mcpp::cli::complete::toolchains).takes_value().value_name("spec")
                .help("Fetch for this toolchain, e.g. llvm@22.1.8"))
            .option(cl::Option("sysroot").level(cl::Level::more).takes_value().value_name("sysroot")
                .help("The target's base: a package, path:<dir> or none"))
            .option(cl::Option("platform").level(cl::Level::more).takes_value().value_name("spec")
                .help("The target's platform: <name>@<version>, path:<dir>, none"))
            .option(cl::Option("package").complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("name")
                .help("Fetch for this workspace member; repeatable"))
            .option(cl::Option("workspace")
                .help("Fetch for all workspace members"))
            .option(cl::Option("exclude").level(cl::Level::more).takes_value().multiple().value_name("name")
                .help("With --workspace, leave this member out; repeatable"))
            .option(cl::Option("profile").level(cl::Level::more).complete(mcpp::cli::complete::profiles).takes_value().value_name("name")
                .help("dev (default), release, dist or a [profile.*] name"))
            .option(cl::Option("features").level(cl::Level::more).takes_value().value_name("list")
                .help("Features, and <dependency>/<feature>, comma-separated"))
            .action(cmd_fetch))
        .subcommand(cl::App("index").group("Packages")
            .description("Manage the package indices")
            .example("mcpp index list")
            .example("mcpp index update")
            .related({"search", "info"})
            .subcommand(cl::App("list")
                .description("List the indices")
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Print the mcpp.index envelope"))
                .action(cmd_index_list))
            .subcommand(cl::App("add")
                .description("Add an index")
                .arg(cl::Arg("name").help("Registry name").required())
                .arg(cl::Arg("url").help("Registry URL").required())
                .action(cmd_index_add))
            .subcommand(cl::App("remove")
                .description("Remove an index")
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
                .description("Refresh the indices")
                .arg(cl::Arg("name").help("Update only this project index"))
                .action(cmd_index_update))
            .subcommand(cl::App("status")
                .description("Show the indices' state")
                .action(cmd_index_status))
            .subcommand(cl::App("pin")
                .description("Pin a project index to a commit")
                .arg(cl::Arg("name").help("Index name").required())
                .arg(cl::Arg("rev").help("Commit sha (defaults to current lock rev)"))
                .action(cmd_index_pin))
            .subcommand(cl::App("unpin")
                .description("Unpin a project index")
                .arg(cl::Arg("name").help("Index name").required())
                .action(cmd_index_unpin)))
        .subcommand(cl::App("why").group("Inspect")
            .description("Show how a build input was resolved")
            .example("mcpp why")
            .example("mcpp why toolchain")
            .example("mcpp why deps")
            .related({"explain", "build"})
            .arg(cl::Arg("topic").help("target, toolchain, deps, flags, ... (default: most)"))
            .arg(cl::Arg("subject").help("The name for tool and payload; the unit for flags"))
            // `--target` / `--toolchain` make this a QUERY rather than a
            // report on the current directory's default: "what would a build
            // for THIS pair resolve to" is the question the target matrix asks
            // once per cell, and it builds nothing.
            .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().value_name("triple")
                .help("Ask about this target instead of the project's default"))
            .option(cl::Option("toolchain").complete(mcpp::cli::complete::toolchains).takes_value().value_name("spec")
                .help("Ask about this toolchain, e.g. llvm@22.1.8"))
            .option(cl::Option("sysroot").level(cl::Level::more).takes_value().value_name("sysroot")
                .help("The target's base: a package, path:<dir> or none"))
            .option(cl::Option("platform").level(cl::Level::more).takes_value().value_name("spec")
                .help("The target's platform: <name>@<version>, path:<dir>, none"))
            .option(cl::Option("host-platform").level(cl::Level::more).takes_value().value_name("spec")
                .help("The host graph's platform"))
            .option(cl::Option("profile").complete(mcpp::cli::complete::profiles).takes_value().value_name("name")
                .help("Ask about this build profile"))
            .option(cl::Option("features").takes_value().value_name("list")
                .help("Resolve with these features, as build does"))
            .option(cl::Option("format").takes_value().value_name("json")
                .help("Print the JSON envelope (docs/50)"))
            .action(cmd_why))
        .subcommand(cl::App("resolve").group("Inspect")
            .description("Show the resolved build plan")
            .example("mcpp resolve --explain")
            .related({"update", "why"})
            .option(cl::Option("explain").help("Print resolved toolchain / runtime / deps / runners"))
            .action(cmd_why))
        // Preserves `mcpp explain E0001` as a shortcut for
        // `mcpp self explain E0001`.
        .subcommand(cl::App("explain").group("Inspect")
            .description("Explain an error code or a reason token")
            .example("mcpp explain E0003")
            .example("mcpp explain layer-cycle")
            .related({"why", "build"})
            .arg(cl::Arg("code").help("An E code, an MCPP_* code or a reason token").required())
            .action(cmd_explain_action))
        .subcommand(cl::App("pack").group("Distribute")
            .description("Package a program or a library")
            .example("mcpp pack")
            .example("mcpp pack --target x86_64-linux-musl --mode static")
            .example("mcpp pack --pkg-format tar,okb")
            .related({"build", "publish"})
            // NB: a target NAME from [targets.*], not a triple — the same
            // split `mcpp run [target]` has. Its `kind` decides what is
            // packed, so there is no --lib and no --artifact: a program
            // becomes an application bundle, a library becomes a library
            // package. Omit it and mcpp picks the only packable target.
            .arg(cl::Arg("target").help("Target name from [targets.*] (optional)"))
            .option(cl::Option("from").takes_value().value_name("package@version")
                .help("Pack a library of an index, not the project's"))
            .option(cl::Option("mode").takes_value().value_name("system|vendored|self-contained|static")
                .help("What the machine that runs it provides (default vendored)"))
            .option(cl::Option("linkage").takes_value().value_name("static|shared")
                .help("Libraries in the program or beside it; a library's forms"))
            .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().value_name("triple").multiple()
                .help("A target or a target set; repeatable: the legs"))
            .option(cl::Option("no-universal").level(cl::Level::more)
                .help("Deprecated: a pack of one target packs that target alone"))
            .option(cl::Option("systems").takes_value().multiple().value_name("list")
                .help("The systems a package is made for (default this one)"))
            .option(cl::Option("compress").level(cl::Level::more).takes_value().value_name("alg[:level]")
                .help("The container's compression (tar: gzip)"))
            .option(cl::Option("merge").level(cl::Level::more).takes_value().multiple().value_name("package")
                .help("Merge packages this command wrote; builds nothing"))
            // "plus any format the resolved graph provides", because the
            // values are no longer a fixed list. A package declares one with
            // `mcpp::provides_pack_format` and `--format <name>` dispatches to
            // it; an unknown value names what IS available rather than a
            // constant, so the help text does not have to enumerate them.
            .option(cl::Option("pkg-format").takes_value().value_name("format")
                .help("tar, zip, dir, single-file, or a format a package adds"))
            .option(cl::Option("format").level(cl::Level::more).takes_value().value_name("format")
                .help("Earlier spelling of --pkg-format"))
            .option(cl::Option("output").short_name('o').takes_value().value_name("path")
                .help("The package's path; a directory (ending in /) for several"))
            // Packaging builds RELEASE by default — the artifact leaves this
            // machine. `[build] default-profile` still wins when it is set;
            // this only replaces the "dev" fallback every other command uses.
            .option(cl::Option("profile").level(cl::Level::more).complete(mcpp::cli::complete::profiles).takes_value().value_name("name")
                .help("Build profile (default release)"))
            // The shorthands `build` and `run` take, with their precedence:
            // `--profile` wins over either (#649 E9).
            .option(cl::Option("release").level(cl::Level::more).help("Shorthand for --profile release"))
            .option(cl::Option("dev").level(cl::Level::more).help("Shorthand for --profile dev"))
            .option(cl::Option("toolchain").level(cl::Level::more).complete(mcpp::cli::complete::toolchains).takes_value().value_name("spec")
                .multiple().help("Build with this toolchain; repeatable: a library's legs"))
            .option(cl::Option("sysroot").level(cl::Level::more).takes_value().value_name("sysroot")
                .help("The target's base: a package, path:<dir> or none"))
            .option(cl::Option("platform").level(cl::Level::more).takes_value().value_name("spec")
                .help("The target's platform: <name>@<version>, path:<dir>, none"))
            .option(cl::Option("host-platform").level(cl::Level::more).takes_value().value_name("spec")
                .help("The host graph's platform"))
            .option(cl::Option("features").level(cl::Level::more).takes_value().value_name("list")
                .help("Features, and <dependency>/<feature>, comma-separated"))
            // `--format` names the PACKAGE format here, so machine output is
            // asked for the way `mcpp test` asks for it (docs/50 §3).
            .option(cl::Option("list-formats").level(cl::Level::more)
                .help("Print the formats --pkg-format accepts here"))
            .option(cl::Option("message-format").level(cl::Level::more).takes_value().value_name("human|json")
                .help("json: one mcpp.pack envelope on stdout"))
            .option(cl::Option("no-strip").level(cl::Level::more)
                .help("Ship the artifacts as built (default: strip debug info)"))
            .option(cl::Option("all-programs").level(cl::Level::more)
                .help("Ship every program of the package"))
            .option(cl::Option("package").level(cl::Level::more).complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("name")
                .help("Pack this workspace member; repeatable"))
            .option(cl::Option("workspace").level(cl::Level::more)
                .help("Pack every member that has a program"))
            .option(cl::Option("exclude").level(cl::Level::more).takes_value().multiple().value_name("name")
                .help("With --workspace, leave this member out; repeatable"))
            .option(cl::Option("debug-symbols").level(cl::Level::more).takes_value().value_name("dir")
                .help("Write the separated *.debug files here (default: discard)"))
            .action(cmd_pack))
        .subcommand(cl::App("publish").group("Distribute")
            .description("Publish the package to an index")
            .example("mcpp publish --dry-run")
            .example("mcpp publish")
            .related({"pack", "emit"})
            .option(cl::Option("dry-run").help("Print xpkg.lua without uploading"))
            .option(cl::Option("allow-dirty").help("Allow uncommitted changes"))
            .option(cl::Option("tag").takes_value().value_name("template")
                .help("The release tag of {version}, {name}, {namespace}"))
            .option(cl::Option("package").complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("name")
                .help("Publish this workspace member; repeatable"))
            .option(cl::Option("workspace")
                .help("Publish every member: archives, descriptors, SHA256SUMS"))
            .option(cl::Option("exclude").takes_value().multiple().value_name("name")
                .help("With --workspace, leave this member out; repeatable"))
            .action(cmd_publish))
        .subcommand(cl::App("emit").group("Distribute")
            .description("Write a description of the project")
            .example("mcpp emit sbom -o sbom.json")
            .example("mcpp emit build-database --format json")
            .related({"pack", "publish"})
            .subcommand(cl::App("xpkg")
                .description("Write the xpkg descriptor")
                .option(cl::Option("version").short_name('V').takes_value().value_name("version")
                    .help("Override package version"))
                .option(cl::Option("output").short_name('o').takes_value().value_name("file")
                    .help("Write to file instead of stdout"))
                .option(cl::Option("namespace").takes_value().value_name("namespace")
                    .help("The descriptor's namespace (overrides [package])"))
                .option(cl::Option("name").takes_value().value_name("name")
                    .help("The descriptor's package name (overrides [package])"))
                .option(cl::Option("package").takes_value().multiple().value_name("archive")
                    .help("Describe packages `mcpp pack` wrote; repeatable"))
                .option(cl::Option("url").takes_value().value_name("prefix")
                    .help("With --package: where the packages are published"))
                .action(cmd_emit_xpkg))
            // `sbom` belongs HERE rather than at the top level: `emit`
            // already means "generate a document describing this project" and
            // already carries `-o`. A separate `mcpp sbom` would be a second
            // spelling of an abstraction that exists.
            .subcommand(cl::App("sbom")
                .description("Write a CycloneDX bill of materials")
                .option(cl::Option("output").short_name('o').takes_value().value_name("file")
                    .help("Write to file instead of stdout"))
                .action(mcpp::cli::cmd_sbom))
            // The plan as an S1 build database, planned as `build
            // --configure-only` plans it and written into nothing; the build
            // selectors are `build`'s own (docs/specs/build-database.md).
            .subcommand(cl::App("build-database")
                .description("Print the plan as an S1 build database")
                .option(cl::Option("spec").takes_value().value_name("s1|compile-commands")
                    .help("Document specification (default s1)"))
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Print the JSON envelope (docs/50)"))
                .option(cl::Option("output").short_name('o').takes_value().value_name("file")
                    .help("Write to file instead of stdout"))
                .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().value_name("triple")
                    .help("Describe the build for this target triple"))
                .option(cl::Option("toolchain").complete(mcpp::cli::complete::toolchains).takes_value().value_name("spec")
                    .help("Describe the build with this toolchain, e.g. llvm@22.1.8"))
                .option(cl::Option("sysroot").level(cl::Level::more).takes_value().value_name("sysroot")
                    .help("The target's base: a package, path:<dir> or none"))
                .option(cl::Option("platform").level(cl::Level::more).takes_value().value_name("spec")
                    .help("The target's platform: <name>@<version>, path:<dir>, none"))
                .option(cl::Option("host-platform").level(cl::Level::more).takes_value().value_name("spec")
                    .help("The host graph's platform"))
                .option(cl::Option("accel").level(cl::Level::more).takes_value().value_name("spec")
                    .help("Device backends and architectures, as for build"))
                .option(cl::Option("no-accel").level(cl::Level::more)
                    .help("Describe the variant built for no accelerator"))
                .option(cl::Option("static").level(cl::Level::more).help("Describe the build with --static"))
                .option(cl::Option("package").complete(mcpp::cli::complete::members).short_name('p').takes_value().multiple().value_name("name")
                    .help("Describe this workspace member; repeatable"))
                .option(cl::Option("profile").complete(mcpp::cli::complete::profiles).takes_value().value_name("name")
                    .help("dev (default), release, dist or a [profile.*] name"))
                .option(cl::Option("release").level(cl::Level::more).help("Shorthand for --profile release"))
                .option(cl::Option("dev").level(cl::Level::more).help("Shorthand for --profile dev"))
                .option(cl::Option("features").level(cl::Level::more).takes_value().value_name("list")
                    .help("Features, and <dependency>/<feature>, comma-separated"))
                .option(cl::Option("cap").level(cl::Level::more).takes_value().value_name("list")
                    .help("Pin capability providers (blas=openblas)"))
                .option(cl::Option("strict").level(cl::Level::more)
                    .help("Treat manifest warnings as errors"))
                .option(cl::Option("workspace").level(cl::Level::more)
                    .help("Describe all workspace members in one document"))
                .option(cl::Option("exclude").level(cl::Level::more).takes_value().multiple().value_name("name")
                    .help("With --workspace, leave this member out; repeatable"))
                .action(mcpp::cli::cmd_emit_build_database))
            // The surface is the product's, not a project's; it is a document mcpp writes about
            // itself, and `emit` already means "write a document" (design 2026-11-20 §5.16).
            .subcommand(cl::App("surface")
                .description("List mcpp's commands, keys and reasons")
                .option(cl::Option("output").short_name('o').takes_value().value_name("file")
                    .help("Write to file instead of stdout"))
                .action([&self](const cl::ParsedArgs& p) { return mcpp::cli::cmd_emit_surface(*self, p); })))
        .subcommand(cl::App("xpkg").group("Distribute")
            .description("Check an xpkg descriptor")
            .example("mcpp xpkg parse pkgs/c/cmdline.lua")
            .related({"emit", "publish"})
            .subcommand(cl::App("parse")
                .description("Parse a descriptor as the resolver does")
                .option(cl::Option("json").level(cl::Level::more)
                    .help("Print the legacy JSON"))
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Print the JSON envelope (docs/50)"))
                .option(cl::Option("allow-unknown")
                    .help("Downgrade unknown mcpp-segment keys from error to warning"))
                .option(cl::Option("all-os")
                    .help("Validate every OS section, not only this host's"))
                .option(cl::Option("allow-split-name").level(cl::Level::more)
                    .help("Obsolete; accepted and ignored"))
                .action(cmd_xpkg_parse)))
        .subcommand(cl::App("toolchain").group("Machine")
            .description("Install and select toolchains")
            .example("mcpp toolchain list")
            .example("mcpp toolchain install gcc 16")
            .example("mcpp toolchain install llvm 22")
            .related({"build", "why"})
            .subcommand(cl::App("list").description("List the installed toolchains")
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Print the JSON envelope (docs/50)")))
            .subcommand(cl::App("install")
                .description("Install a toolchain")
                // Both `mcpp toolchain install gcc 16.1.0` and `mcpp toolchain
                // install gcc@16.1.0` are accepted, and the version may be
                // partial (`15`, `15.1`) — mcpp resolves to the highest match.
                // With --target the family may be omitted entirely (taken from
                // the target's convention pin):
                //   mcpp toolchain install --target x86_64-windows-gnu
                .arg(cl::Arg("compiler").help("gcc, llvm, msvc, emsdk, android-ndk (or gcc@16.1.0)"))
                .arg(cl::Arg("version").help("e.g. 16.1.0, 15, 15.1"))
                .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().value_name("triple").help("Install the toolchain for this target triple"))
                .option(cl::Option("platform").takes_value().value_name("spec")
                    .help("With --target: the target's platform")))
            .subcommand(cl::App("default")
                .description("Set the default toolchain")
                // Same dual-form as `install`: `gcc@16.1.0` or `gcc 16.1.0`,
                // partial versions allowed.
                .arg(cl::Arg("spec").help("<family>[@<version>] (version may be partial)").required())
                .arg(cl::Arg("version").help("(optional, alternative to @-form)"))
                .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().value_name("triple").help(
                    "Default build target <triple> (omit = host)")))
            .subcommand(cl::App("remove")
                .description("Remove a toolchain")
                // Same dual-form as `default`: `gcc@16.1.0` or `gcc 16.1.0`.
                // NOT partial versions: `default` resolves `gcc 15` to the
                // highest installed 15.x.y, but a removal must name the one
                // payload it deletes, so the version here is exact.
                .arg(cl::Arg("spec")
                    .help("<family>[@<version>] (exact version)")
                    .required())
                .arg(cl::Arg("version").help("(optional, alternative to @-form)"))
                .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().value_name("triple").help(
                    "Remove the payload for <triple> instead of the host one")))
            .action(cmd_toolchain_any))
        .subcommand(cl::App("cache").group("Machine")
            .description("Inspect and collect the build cache")
            .example("mcpp cache dir")
            .example("mcpp cache list")
            .example("mcpp cache gc --max-size 5GiB")
            .related({"clean", "fetch"})
            .subcommand(cl::App("dir")
                .description("Print the cache's directory")
                .action(cmd_cache_dir))
            .subcommand(cl::App("list")
                .description("List the entries")
                .option(cl::Option("json").level(cl::Level::more)
                    .help("Print the legacy JSON"))
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Print the JSON envelope (docs/50)"))
                .action(cmd_cache_list))
            .subcommand(cl::App("info")
                .description("Show the entries a name or a key names")
                .arg(cl::Arg("entry").help("<pkg>@<ver>, or a key of `cache list`").required())
                .action(cmd_cache_info))
            .subcommand(cl::App("stats")
                .description("Say what the cache holds and occupies")
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Print the JSON envelope (docs/50)"))
                .action(cmd_cache_stats))
            .subcommand(cl::App("prune")
                .description("Drop entries older than a threshold")
                .option(cl::Option("older-than").takes_value().value_name("duration")
                    .help("Age threshold (e.g. 30d)"))
                .action(cmd_cache_prune))
            .subcommand(cl::App("gc")
                .description("Collect entries by config.toml's limits")
                .option(cl::Option("max-size").takes_value().value_name("size")
                    .help("Hold the cache to this size (e.g. 5GiB)"))
                .option(cl::Option("older-than").takes_value().value_name("duration")
                    .help("Drop entries unused for longer than this"))
                .option(cl::Option("dry-run")
                    .help("Say what would be collected, and remove nothing"))
                .action(cmd_cache_gc))
            .subcommand(cl::App("clean")
                .description("Drop entries of the chosen kinds")
                .option(cl::Option("deps").help("Drop package entries (default)"))
                .option(cl::Option("std").help("Drop std module entries"))
                .option(cl::Option("tools").help("Drop host tool entries"))
                .option(cl::Option("all").help("Drop every kind of entry"))
                .option(cl::Option("legacy")
                    .help("Remove the unused pre-v1 cache at $MCPP_HOME/bmi"))
                .action(cmd_cache_clean))
            .subcommand(cl::App("verify")
                .description("Check the entries against their files")
                .action(cmd_cache_verify)))
        .subcommand(cl::App("self").group("Machine")
            .description("Configure and diagnose mcpp")
            .example("mcpp self doctor")
            .example("mcpp self env")
            .example("mcpp self config")
            .example("mcpp self update")
            .related({"toolchain", "cache"})
            .subcommand(cl::App("init")
                .description("Create or repair the home")
                .option(cl::Option("home").takes_value().value_name("path")
                    .help("Initialize this home and remember it"))
                .option(cl::Option("force")
                    .help("Rebuild the registry and caches"))
                .option(cl::Option("provider").takes_value().value_name("builtin|xlings")
                    .help("mcpp's own registry, or this machine's xlings and home"))
                .option(cl::Option("xlings-home").takes_value().value_name("path")
                    .help("The home of the xlings to use (with --provider xlings)"))
                .action(cmd_self_init))
            .subcommand(cl::App("doctor")
                .description("Check the home and report problems")
                .action(cmd_doctor))
            .subcommand(cl::App("env")
                .description("Print the paths and the toolchain in use")
                .option(cl::Option("target").complete(mcpp::cli::complete::targets).takes_value().multiple().value_name("triple")
                    .help("Report this target's configuration; repeatable"))
                .option(cl::Option("host")
                    .help("Report the host graph's configuration"))
                .option(cl::Option("platform").takes_value().value_name("spec")
                    .help("The target's platform: <name>@<version>, path:<dir>, none"))
                .option(cl::Option("host-platform").takes_value().value_name("spec")
                    .help("The host graph's platform"))
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Print the JSON envelope (docs/50)"))
                .action(cmd_env_any))
            .subcommand(cl::App("config")
                .description("Show or change the configuration")
                .option(cl::Option("mirror").takes_value().value_name("CN|GLOBAL|auto")
                    .help("Where downloads come from first"))
                .option(cl::Option("yes").short_name('y')
                    .help("Confirm a change of the machine's xlings' mirror in advance"))
                .option(cl::Option("cache-unused-days").takes_value().value_name("days")
                    .help("Collect cache entries unused this long (default 30)"))
                .option(cl::Option("cache-max-size").takes_value().value_name("size")
                    .help("Hold the build cache to this size (default 50GiB)"))
                .option(cl::Option("keep-days").takes_value().value_name("days")
                    .help("Sweep build directories unused this long (default 3)"))
                .option(cl::Option("update-notice").takes_value().value_name("true|false")
                    .help("Say when the index offers a newer mcpp (default on)"))
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Print the JSON envelope (docs/50)"))
                .action(cmd_self_config))
            .subcommand(cl::App("update")
                .description("Update an xlings-installed mcpp")
                .option(cl::Option("format").takes_value().value_name("json")
                    .help("Print the JSON envelope (docs/50)"))
                .action(cmd_self_update))
            .subcommand(cl::App("version")
                .description("Print the version")
                .action(cmd_self_version))
            .subcommand(cl::App("completion")
                .description("Install the completion of a shell")
                .arg(cl::Arg("shell").values({"bash", "zsh", "fish", "powershell"})
                    .help("bash, zsh, fish or powershell (default: $SHELL)"))
                .option(cl::Option("print").help("Print the script instead of writing it"))
                .action(cmd_self_completion))
            .subcommand(cl::App("explain")
                .description("Explain an error code or a reason token")
                .arg(cl::Arg("code").help("An E code, an MCPP_* code or a reason token").required())
                .action(cmd_explain_action))
            .subcommand(cl::App("store")
                .description("Compare payloads with the upstreams")
                .subcommand(cl::App("dedupe")
                    .description("Link payloads an upstream also holds")
                    .option(cl::Option("apply").help("Replace each by a link to the upstream's")))
                .action(cmd_self_store)))
        // cmdline natively handles `--help`/`--version`/`-h`; the bareword
        // `mcpp help` is intercepted by the pre-scan above (prints the
        // canonical usage screen). `mcpp version` is wired through the
        // App so it shows up in the auto-generated subcommand list.
        .subcommand(cl::App("version").group("Machine").level(cl::Level::more)
            .description("Print the version")
            .example("mcpp version")
            .related({"self"})
            .action(cmd_self_version))

        // ─── hidden / internal ─────────────────────────────────────────
        .subcommand(cl::App("dyndep").hidden()
            .description("(internal: invoked by ninja) Emit ninja dyndep file from .ddi inputs")
            .option(cl::Option("output").short_name('o').takes_value().value_name("path")
                .help("Path to write dyndep file"))
            .option(cl::Option("single").help("Single-file mode: one .ddi → one .dd"))
            .option(cl::Option("bmi-dir").takes_value().value_name("dir")
                .help("BMI cache directory name (default: gcm.cache)"))
            .option(cl::Option("bmi-ext").takes_value().value_name("EXT")
                .help("BMI file extension (default: .gcm)"))
            .option(cl::Option("module-map").takes_value().value_name("file")
                .help("Module name -> BMI path, one `<name> <path>` per line (mcpp#732)"))
            .option(cl::Option("split-module")
                .help("Also emit a record for the provided BMI (two-phase "
                      "schedule: BMI and object are separate edges)"))
            .option(cl::Option("expect-provides").takes_value().value_name("name")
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
        .subcommand(cl::App("stage").group("Actions").level(cl::Level::more)
            .description("Copy one file when its content changed")
            .example("mcpp stage --list placements.tsv")
            .related({"write", "build"})
            .option(cl::Option("output").short_name('o').takes_value().value_name("path")
                .help("Destination path; its parent directory is created"))
            .option(cl::Option("verify").takes_value().value_name("content|size")
                .help("How a destination is judged up to date"))
            .option(cl::Option("list").takes_value().value_name("file")
                .help("Place every <source><TAB><destination> pair of a file"))
            .action(cmd_stage))
        // Named by a build program's actions through `${mcpp.self}` (SPEC-007
        // R3.8): one output, its content decided by the lines after `--` and
        // the files named by `--append`, written only when the bytes differ.
        .subcommand(cl::App("write").group("Actions").level(cl::Level::more)
            .description("Write lines to a file when they changed")
            .example("mcpp write -o target/gen/version.txt -- 2026.12.4.1")
            .related({"stage", "build"})
            .option(cl::Option("output").short_name('o').takes_value().value_name("path")
                .help("Destination path; its parent directory is created"))
            .option(cl::Option("append").takes_value().multiple().value_name("file")
                .help("A file to append after the lines; repeatable"))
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
            .option(cl::Option("elf-rewrite").takes_value().value_name("DIR").help("ELF objects: write a version script and rewritten copies here"))
            .action(cmd_coff_def))
        .subcommand(cl::App("carried-files").hidden()
            .description("(internal: invoked by ninja) Write the object by which a program carries files in its own bytes")
            .option(cl::Option("target").takes_value().value_name("TRIPLE").help("whose object format and architecture it has"))
            .option(cl::Option("output").takes_value().value_name("PATH").help("the object to write"))
            .action(cmd_carried_files))
        // The three edges of the detach-codegen schedule. Internal, and named as
        // such: they are only ever invoked by a generated build.ninja.
        .subcommand(cl::App("bmi-compile").hidden()
            .description("(internal) Compile a module interface and return when its BMI is published")
            .option(cl::Option("bmi").takes_value().value_name("PATH").help("BMI this unit publishes"))
            .option(cl::Option("object").takes_value().value_name("PATH"))
            .option(cl::Option("slot").takes_value().value_name("PATH").help("where .log/.rc are kept"))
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

    // `--agent-skill-doc` at every level of the tree (mcpp.cli.sheet_subjects). The root's index
    // lists the commands in the order the help does.
    std::vector<std::string> listed;
    for (const auto& command : cl::snapshot(app).subcommands) listed.push_back(command.name);
    mcpp::cli::install_sheets(app, std::move(listed));
    return app;
}

int run(int argc, char** argv) {
    namespace cl = mcpplibs::cmdline;

    // A question of identity the system could not answer is decided by the spellings, and
    // said, for every package that asks one (SPEC-020): the path package imports nothing of
    // mcpp, so the report is installed here.
    mcpp::libs::path_identity::on_undecided(+[](std::string_view question) {
        mcpp::diag::degraded("path", std::string(question), "it was decided by the paths as they are spelled");
    });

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
            // `--output` is the program's standard output (a scan program's record).
            if (option == "--stdout-record") { reading.stdoutRecord = true; continue; }
            if ((option != "--sem" && option != "--cap" && option != "--output" && option != "--depfile"
                 && option != "--bmi" && option != "--relocate" && option != "--source-dependencies"
                 && option != "--text") || i + 1 >= argc) {
                std::println(libc::stderr(), "error: __compiler-cap: expected --sem <dir> [--cap <N>] [--object] [--stdout-record] [--bmi <file>] [--relocate <naming>] [--source-dependencies <file>] [--text console] -- <compiler>...");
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
        mcpp::build::unit_cache::Unit unit{command, std::filesystem::current_path(), object ? output : std::filesystem::path{}, bmi};
        auto units = object ? mcpp::build::schedule::detach::stated_unit_cache(unit.cwd) : std::nullopt;
        if (units && units->serve(unit)) {
            if (const auto file = mcpp::invocation::get(mcpp::build::record::kUsageEnv); file && !file->empty()) {
                mcpp::build::record::Usage u{output.generic_string(), started, unixMs()};
                u.served = true;
                (void)mcpplibs::os::fs::append(mcpp::home::from_utf8(*file), mcpp::build::record::usage_line(u));
            }
            return 0;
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
        if (r.first && !mcpp::ui::is_quiet()) {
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
        // `--reproducibility` is `MCPP_REPRODUCIBILITY` for this invocation: the
        // override tier of `[build] reproducibility`, read by prepare and by
        // the sweep after a build.
        else if (a == "--reproducibility") {
            if (i + 1 < argc) mcpp::invocation::set("MCPP_REPRODUCIBILITY", argv[++i]);
        }
        else if (a.starts_with("--reproducibility="))
            mcpp::invocation::set("MCPP_REPRODUCIBILITY", std::string(a.substr(18)));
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

    // ─── The version line ───────────────────────────────────────────────
    // Every help comes from the command tree (`pack`'s two groups are its
    // levels). The version line is `mcpp X.Y.Z`, the name first, which scripts
    // read.
    if (argc >= 2) {
        std::string_view a = argv[1];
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
        show_help(app, {});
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
            const char sep = mcpplibs::os::conventions().path_list_separator;
            auto is_path = [](std::string_view k) {
                if (mcpplibs::os::host() != mcpplibs::os::platform::windows) return k == "PATH";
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
                mcpp::libs::path_identity::opened(std::filesystem::path{requireDir});
            std::vector<std::filesystem::path> stampPaths;
            for (auto const& s : stamps)
                stampPaths.push_back(std::filesystem::absolute(
                    mcpp::libs::path_identity::opened(std::filesystem::path{s}), ec)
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
            const auto p = mcpp::libs::path_identity::opened(std::filesystem::path{s});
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
            mcpp::ui::document(mcpp::wire::protocol_document(protocol_commands()).dump(2) + "\n");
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
    const std::vector<std::string> words(trimmed_argp, trimmed_argp + trimmed_argc);
    auto parsed = app.parse_silent(words);
    if (!parsed && parsed.error().kind == cl::ParseError::help) show_help(app, std::span(words).subspan(1));
    else if (!parsed && !parsed.error().is_error()) (void)app.parse_from(words);   // the version, a completion: printed
    if (!parsed) {
        // `--help` / `--version` come back as a non-error "failure": the
        // parser handled them and printed. Nothing to add; `help <command>`
        // is a command of the surface and is recorded as one.
        if (!parsed.error().is_error()) {
            mcpp::cli::record_answered(app, parsed.error(), trimmed_argc, trimmed_argp);
            return 0;
        }
        return usage_error(parsed.error(), std::span(trimmed_argp + 1, trimmed_argp + trimmed_argc));
    }
    // `--agent-skill-doc` is answered here, after the parse and before any
    // action: the sheet needs no project, no home and no network.
    if (auto answered = app.answer_flags(*parsed)) return *answered;
    if (auto missing = missing_command(app, std::span(words).subspan(1))) return *missing;
    mcpp::cli::record_invocation(app, *parsed);
    // --jobs rides the same side channel as --offline, for the same reason
    // recorded there: its consumer is deep in mcpp.build.execute and threading
    // a parameter down would touch every caller in between. It is taken from
    // the parse: cmdline 0.5.0 reads `-j4` and `-vj4` as POSIX does, so no
    // word is split here a second time (mcpplibs/cmdline#21).
    for (const auto* m = &*parsed; m; m = m->subcommand_matches.get())
        if (auto jobs = m->value("jobs")) mcpp::invocation::set("MCPP_JOBS", std::string(*jobs));
    // A command that builds, and one a build runs, narrates; any other answers in blocks (mcpp.ui).
    constexpr std::array<std::string_view, 7> kNarrated{"build", "run", "test", "pack", "publish", "emit", "fetch"};
    const std::string named(parsed->subcommand_name());
    const auto listed = cl::snapshot(app).subcommands;
    // A question about a run or a test builds nothing.
    const auto& asked = parsed->subcommand_matches ? *parsed->subcommand_matches : *parsed;
    const bool question = (named == "run" && asked.is_flag_set("list-runners")) || (named == "test" && asked.is_flag_set("guide"));
    if (!question && (std::ranges::contains(kNarrated, named) || std::ranges::none_of(listed, [&](const auto& c) { return c.named(named); })))
        mcpp::ui::set_voice(mcpp::ui::Voice::Narration);
    const int action_rc = app.run(*parsed);
    // The run's closing notices come last, after everything the command
    // printed, whatever its exit status (see mcpp::diag::closing).
    // When this run refreshed the index and it offers a newer mcpp, the line that says so is the
    // last closing notice.
    mcpp::cli::say_update_notice(*parsed);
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
