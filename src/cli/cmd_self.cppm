// mcpp.cli.cmd_self — CLI parsing + routing for the `mcpp self` family,
// doctor, why, env and explain. Implementations live in mcpp.doctor.

export module mcpp.cli.cmd_self;

import std;
import mcpplibs.cmdline;

namespace mcpp::cli {

export int cmd_env(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_doctor(const mcpplibs::cmdline::ParsedArgs& /*parsed*/);

export int cmd_why(const mcpplibs::cmdline::ParsedArgs& parsed);

// Also called directly by the dispatcher for the legacy `--explain CODE` form.
// A code it does not hold is answered with the closest it holds: the three
// kinds share one registry (mcpp.explain), so the closest may be of any kind.
export int cmd_explain(std::string_view code);

export int cmd_self_version(const mcpplibs::cmdline::ParsedArgs& /*parsed*/);

// `mcpp self completion [shell]` (design 2026-11-27 §4.11): the adapter a shell
// reads to complete mcpp, written to `<home>/config/shell/`, and the line that
// loads it. The adapter asks `mcpp __complete`, so it is written once: a
// release that adds a command completes it with the same file. The shell's own
// configuration is the user's, and is not edited.
export int cmd_self_completion(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_self_init(const mcpplibs::cmdline::ParsedArgs& parsed);

export int cmd_self_config(const mcpplibs::cmdline::ParsedArgs& parsed);

// `mcpp self store dedupe [--apply]`.
export int cmd_self_store(const mcpplibs::cmdline::ParsedArgs& parsed);

// Used both by `mcpp explain <CODE>` (top-level) and `mcpp self explain
// <CODE>` (legacy alias).
export int cmd_explain_action(const mcpplibs::cmdline::ParsedArgs& parsed);

} // namespace mcpp::cli

module :private;

import mcpplibs.mwrap.libc;
import mcpp.provider;
import mcpp.provider.select;
import mcpp.build.engine_package;
import mcpp.doctor;
import mcpp.config;                    // load_or_init: the configured toolchain
import mcpp.explain;
import mcpp.toolchain.fingerprint;   // MCPP_VERSION
import mcpp.home;
import mcpplibs.os.platform;
import mcpplibs.os.env;            // image(): the program that is running
import mcpplibs.os.windows;
import mcpp.ui.terminal;
import mcpp.toolchain.triple;          // pins::host_default_toolchain (WS8)
import mcpp.toolchain.msvc;            // msvc_available_here
import mcpp.wire;
import nlohmann.json;
import mcpp.toolchain.platform;
import mcpp.invocation;
import mcpp.ui;

namespace libc = mcpplibs::mwrap::libc::macros;

namespace mcpp::cli {

// `self env --format json`.
//
// Both human and machine queries are read-only. This serializer reads paths
// and existing configuration directly, without toolchain detection; a cold home
// reports initialized=false and is left untouched.
namespace {

mcpp::wire::Envelope env_readonly() {
    namespace fs = std::filesystem;
    const auto selected = mcpp::home::selection();
    const auto home = selected.effective;
    std::error_code ec;

    const auto registry = home / "registry";
    const auto config   = home / "config.toml";
    const bool initialized = fs::exists(config, ec);
    // The provider of the home and its toolchain are the configuration's, read by the function a build
    // reads them with. One that cannot be read, or whose provider cannot serve, has neither: why is said.
    const auto cfg = mcpp::config::load_or_init(/*quiet=*/true, {}, {}, mcpp::config::Initialization::ReadOnly);

    auto s = [](const fs::path& p) { return p.string(); };
    // This path creates nothing (see above): no effect is stated.
    mcpp::wire::Envelope env{.kind = "mcpp.env", .effects = {}};
    if (!cfg)
        env.diagnostics.push_back({.code = "MCPP_CONFIGURATION_FAILED", .severity = mcpp::wire::Severity::Error,
                                   .message = cfg.error().message, .path = s(config)});
    env.data = nlohmann::json{
        {"initialized",  initialized},
        {"mcppHome",     s(home)},
        {"originalHome", mcpp::home::spelling(selected.original)},
        {"homeSource", selected.redirected ? "locator" : selected.source},
        {"homeLocator", selected.redirected ? mcpp::home::spelling(selected.original / "home.toml") : ""},
        {"registry",     s(registry)},
        // The machine's xlings where this home reuses it (docs/25 §5), its home and its program; else the
        // registry, which the linked libxlings serves: no program is the provider's.
        {"xlingsHome",   cfg ? s(cfg->xlingsHome()) : ""},
        {"xlingsBinary", cfg ? s(cfg->xlingsBinary) : ""},
        {"config",       s(config)},
        {"buildCache",   s(mcpp::home::cache_root())},
        // The engine interface a build program imports, as a package directory
        // (mcpp#797): written by the first build program of this version, read
        // by an editor (`mcpp:core` in the build database).
        {"engineModules", s(mcpp::build::engine::package_dir())},
        {"mcppVersion",  std::string(mcpp::toolchain::MCPP_VERSION)},
        // The program that is running, whatever started it: a client that ran
        // `mcpp` through a version manager's shim reads which mcpp the shim
        // chose for the directory (design 2026-10-30 part 2 §4.2).
        {"program",      [] {
            auto self = mcpplibs::os::env::image();
            return self ? self->generic_string() : std::string();
        }()},
        // What a build with nothing configured resolves on this host (WS8):
        // the one function the first run uses. Probing for a usable MSVC is
        // read-only, as the rest of this path is.
        {"defaultToolchain", std::string(mcpp::toolchain::triple::pins::host_default_toolchain(
            mcpp::toolchain::msvc::msvc_available_here(mcpp::provider::layout().store_of_home(registry))))},
        // The toolchain the configuration names (`[toolchain] default` of
        // config.toml or the system home's), which a build without one of its
        // own uses; empty: none, and the first build resolves `defaultToolchain`.
        {"configuredToolchain", cfg ? cfg->defaultToolchain : std::string()},
        // An Android host (Termux): the same default toolchain as GNU/Linux on
        // this architecture; reported because the shell and the loader rules
        // differ (D21, D28).
        {"android",      mcpp::toolchain::platform::is_android_host()},
    };
    return env;
}

}  // namespace

int cmd_env(const mcpplibs::cmdline::ParsedArgs& parsed) {
    if (auto f = parsed.value("format")) {
        auto fmt = mcpp::wire::parse_format(*f);
        if (!fmt) {
            std::println(libc::stderr(), "error: {}",
                         mcpp::wire::unsupported_format(*f));
            return 2;
        }
        mcpp::wire::emit(env_readonly());
        return 0;
    }
    return mcpp::doctor::env_report();
}

int cmd_doctor(const mcpplibs::cmdline::ParsedArgs& /*parsed*/) {
    return mcpp::doctor::doctor_report();
}

int cmd_why(const mcpplibs::cmdline::ParsedArgs& parsed) {
    // What the question states about the build, the same for every topic.
    const mcpp::doctor::WhyRequest request{
        .target   = parsed.option_or_empty("target").value(),
        .profile  = parsed.option_or_empty("profile").value(),
        .features = parsed.option_or_empty("features").value(),
    };
    // `--format` IS ONLY DEFINED FOR THE `toolchain` TOPIC, and saying so
    // beats emitting an envelope whose `data` silently omits what was asked
    // for. `runtime` and `deps` have their own shapes and no consumer yet;
    // inventing one here would publish a contract nobody has read.
    if (auto f = parsed.value("format")) {
        auto fmt = mcpp::wire::parse_format(*f);
        if (!fmt) {
            std::println(libc::stderr(), "error: {}",
                         mcpp::wire::unsupported_format(*f));
            return 2;
        }
        const std::string topic = parsed.positional(0);
        if (topic == "sysroot")
            return mcpp::doctor::why_sources_json("sources", "sysroot", request);
        if (topic == "sources" || topic == "tool" || topic == "payload")
            return mcpp::doctor::why_sources_json(topic, parsed.positional(1), request);
        if (topic == "build-programs" || topic == "compat" || topic == "features")
            return mcpp::doctor::why_records_json(topic, request);
        if (topic == "target" || topic == "flags" || topic == "platform")
            return mcpp::doctor::why_target_or_flags_json(topic, request, parsed.positional(1));
        if (!topic.empty() && topic != "toolchain") {
            std::println(libc::stderr(),
                "error: --format json is defined for `mcpp why toolchain`, "
                "`mcpp why target`, `mcpp why flags`, `mcpp why sources|tool|payload`, "
                "`mcpp why build-programs`, `mcpp why compat` and `mcpp why features`; '{}' has no machine-readable "
                "shape yet", topic);
            return 2;
        }
        return mcpp::doctor::why_toolchain_json(request,
                                                parsed.option_or_empty("toolchain").value());
    }
    return mcpp::doctor::why_report(parsed.positional(0), request, parsed.positional(1));
}

int cmd_explain(std::string_view code) {
    if (const auto* entry = mcpp::explain::find(code)) {
        mcpp::ui::document(std::format("{}: {}\n\n{}\n", entry->code, entry->title, entry->body));
        return 0;
    }
    std::vector<std::string_view> known;
    for (const auto& entry : mcpp::explain::entries()) known.push_back(entry.code);
    std::string text = std::format("unknown code '{}'", code);
    if (const auto close = mcpplibs::cmdline::similar_names(code, known); !close.empty()) {
        std::string names;
        for (const auto& name : close) names += std::format("{}`{}`", names.empty() ? "" : ", ", name);
        text += std::format("\n  help: the closest code{}: {}", close.size() == 1 ? "" : "s", names);
    }
    text += "\n  help: a code is an E code (E0001), the MCPP_* code of a JSON diagnostic, "
            "or the reason token in brackets at the end of a refusal";
    mcpp::ui::error(text);
    return 2;
}

int cmd_self_version(const mcpplibs::cmdline::ParsedArgs& /*parsed*/) {
    std::println("mcpp {}", mcpp::toolchain::MCPP_VERSION);
    return 0;
}

int cmd_self_completion(const mcpplibs::cmdline::ParsedArgs& parsed) {
    namespace cmp = mcpplibs::cmdline::completions;
    std::string name = parsed.positional(0);
    if (name.empty())
        if (auto sh = mcpp::invocation::get("SHELL"); sh && !sh->empty())
            name = std::filesystem::path(*sh).filename().string();
    // Without `SHELL`, PowerShell is known by its module path: every session it
    // starts states one, and Windows states one in every process.
    if (name.empty())
        if (auto ps = mcpp::invocation::get("PSModulePath"); ps && !ps->empty()) name = "powershell";
    if (name == "pwsh") name = "powershell";
    auto shell = mcpplibs::cmdline::shell_from_string(name);
    if (!shell) {
        mcpp::ui::error(std::format(
            "no completion for the shell '{}'\n  help: name one: mcpp self completion bash|zsh|fish|powershell",
            name.empty() ? std::string("(none)") : name));
        return 2;
    }
    const auto script = cmp::adapter(*shell, "mcpp", "__complete");
    if (parsed.is_flag_set("print")) {
        mcpp::ui::document(script);
        return 0;
    }
    const auto ext = *shell == mcpplibs::cmdline::Shell::powershell ? std::string("ps1") : name;
    const auto file = mcpp::home::root() / "config" / "shell" / std::format("mcpp.{}", ext);
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    {
        std::ofstream os(file, std::ios::binary | std::ios::trunc);
        os << script;
        if (!os) {
            mcpp::ui::error(std::format("cannot write '{}'", mcpp::home::spelling(file)));
            return 1;
        }
    }
    // One spelling for every shell, forward slashes and UTF-8: the POSIX shells
    // of a Windows machine (Git Bash, MSYS2) read `C:/...` and not `C:\...`, and
    // PowerShell reads both.
    const auto at = mcpp::home::spelling(file);
    mcpp::ui::status("Wrote", at);
    const auto load = *shell == mcpplibs::cmdline::Shell::bash ? std::format("source '{}'   # in ~/.bashrc", at)
                    : *shell == mcpplibs::cmdline::Shell::zsh  ? std::format("source '{}'   # in ~/.zshrc, after compinit", at)
                    : *shell == mcpplibs::cmdline::Shell::fish ? std::format("source '{}'   # in ~/.config/fish/config.fish", at)
                                                               : std::format(". '{}'   # in $PROFILE", at);
    std::println("{}", load);
    return 0;
}

int cmd_self_init(const mcpplibs::cmdline::ParsedArgs& parsed) {
    std::string target = parsed.option_or_empty("home").value();
    if (parsed.value("home") && target.empty()) {
        std::println(libc::stderr(), "error: --home requires a non-empty directory");
        return 2;
    }
    // Native Windows only: an ok image reaches no Win32 function, and mcpplibs.os leaves the
    // code pages, long paths, the registry and the drives undefined there (okrun's affair).
    if constexpr (mcpplibs::os::is_windows) {
        const auto origin = mcpp::home::original_root();
        std::error_code ec;
        const auto explicitHome = mcpp::invocation::get("MCPP_HOME");
        // Only the user-directory fallback participates. An installed portable
        // tree and an explicitly selected original home retain their behavior.
        const bool userFallback = mcpp::home::original_source() == "user";
        if (target.empty() && !explicitHome && userFallback
            && !mcpp::home::initialized(origin)
            && !std::filesystem::exists(origin / "home.toml", ec) && !ec
            && mcpp::ui::terminal::input_is_terminal()
            && mcpp::ui::terminal::is_terminal(mcpp::ui::terminal::Stream::Err)
            && mcpplibs::os::windows::writable_fixed_drive('D', L"mcpp")) {
            auto fallback = mcpp::home::spelling(origin);
            std::ranges::replace(fallback, '/', '\\');
            mcpp::ui::terminal::write(mcpp::ui::terminal::Stream::Err,
                std::format("        Home No existing home found\n"
                            "       Drive D:\\ is a writable local fixed drive\n\n"
                            "      Choose the mcpp home:\n\n"
                            "             1) D:\\mcpp                  [default]\n"
                            "             2) {}\n\n"
                            "      Select [1/2, Enter=1]: ", fallback));
            std::cerr.flush();
            std::string input;
            if (!std::getline(std::cin, input)) return 1;
            const auto first = input.find_first_not_of(" \t\r");
            input = first == std::string::npos ? ""
                  : input.substr(first, input.find_last_not_of(" \t\r") - first + 1);
            if (input.empty() || input == "1") target = "D:/mcpp";
            else if (input == "2") target = fallback;
            else {
                std::println(libc::stderr(), "       Error Invalid selection; expected 1 or 2\n"
                                     "        Hint For a custom path, run: mcpp self init --home <path>");
                return 2;
            }
        }
    }
    return mcpp::doctor::self_init(parsed.is_flag_set("force"), target,
                                   parsed.option_or_empty("provider").value(),
                                   parsed.option_or_empty("xlings-home").value());
}

int cmd_self_config(const mcpplibs::cmdline::ParsedArgs& parsed) {
    auto days = [&](const char* name) -> std::optional<std::int64_t> {
        auto v = parsed.value(name);
        if (!v) return std::nullopt;
        try { return std::stoll(*v); } catch (...) { return -1; }   // refused as not a count
    };
    bool json = false;
    if (auto f = parsed.value("format")) {
        if (!mcpp::wire::parse_format(*f)) {
            mcpp::ui::error(mcpp::wire::unsupported_format(*f));
            return 2;
        }
        // The document is the configuration shown; a change reports one line.
        if (parsed.value("mirror") || parsed.value("cache-unused-days") || parsed.value("cache-max-size")
            || parsed.value("keep-days") || parsed.value("update-notice")) {
            mcpp::ui::error("--format shows the configuration; it does not apply to "
                            "--mirror, --cache-unused-days, --cache-max-size, --keep-days or --update-notice");
            return 2;
        }
        json = true;
    }
    std::optional<bool> notice;
    if (auto v = parsed.value("update-notice")) {
        if (*v != "true" && *v != "false") {
            mcpp::ui::error(std::format("--update-notice {}: expected true or false", *v));
            return 2;
        }
        notice = *v == "true";
    }
    return mcpp::doctor::self_config(parsed.option_or_empty("mirror").value(),
                                     days("cache-unused-days"), days("keep-days"), json, notice,
                                     parsed.is_flag_set("yes"), parsed.value("cache-max-size"));
}

int cmd_self_store(const mcpplibs::cmdline::ParsedArgs& parsed) {
    auto sub = parsed.has_subcommand() && parsed.subcommand_name() == "dedupe" ? parsed.subcommand() : std::nullopt;
    if (!sub) {
        std::println(libc::stderr(), "error: `mcpp self store` requires a subcommand: dedupe");
        return 2;
    }
    return mcpp::doctor::store_dedupe(sub->get().is_flag_set("apply"));
}

int cmd_explain_action(const mcpplibs::cmdline::ParsedArgs& parsed) {
    std::string code = parsed.positional(0);
    if (code.empty()) {
        mcpp::ui::error("explain needs a code: an E code (E0001), an MCPP_* code, or a reason token (layer-cycle)");
        return 2;
    }
    return cmd_explain(code);
}

} // namespace mcpp::cli

