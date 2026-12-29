// mcpp.cli.cmd_self_update — `mcpp self update`, and the notice that the package index offers a
// newer mcpp (design 2026-12-18 §5.15). What needs no provider and no terminal is mcpp.upgrade's.

export module mcpp.cli.cmd_self_update;

import std;
import mcpplibs.cmdline;

namespace mcpp::cli {

// `mcpp self update [--format json]`: `xlings update mcpp -y` with the xlings of the home whose
// store holds this mcpp (its environment's, then its entry), else the one on PATH, run in that home
// with XLINGS_HOME naming it; the status is xlings'. An xlings that would leave a declared mcpp
// where it is updates itself first. An mcpp another channel installed, and an mcpp with no xlings
// to update it, are refused with the way out.
export int cmd_self_update(const mcpplibs::cmdline::ParsedArgs& parsed);

// At the end of a command that refreshed the package index: when the index offers this host a
// newer mcpp, a closing notice for a terminal's standard error naming the command that installs it.
// Called before the run's closing notices are said.
export void say_update_notice(const mcpplibs::cmdline::ParsedArgs& parsed);

} // namespace mcpp::cli

module :private;

import mcpp.upgrade;
import mcpp.version;
import mcpp.invocation;
import mcpp.config;
import mcpp.provider;
import mcpp.provider.select;
import mcpp.run;
import mcpp.ui;
import mcpplibs.cliui;
import mcpp.ui.terminal;
import mcpp.wire;
import mcpp.build.refusal;
import mcpp.home;
import mcpplibs.os.platform;
import mcpp.diag;
import nlohmann.json;

namespace mcpp::cli {

namespace {

namespace fs = std::filesystem;
namespace up = mcpp::upgrade;

bool on_windows() { return mcpplibs::os::host() == mcpplibs::os::platform::windows; }

// Whether a command of the chain asked for a machine-readable answer.
bool machine_output(const mcpplibs::cmdline::ParsedArgs& parsed) {
    for (const auto* m = &parsed; m; m = m->subcommand_matches.get())
        for (const char* name : {"format", "message-format"})
            if (auto v = m->value(name); v && *v == "json") return true;
    return false;
}

// The xlings an update runs: the home's own, else the one on PATH.
std::optional<fs::path> xlings_for(const up::Install& install) {
    std::error_code ec;
    for (const auto& c : up::home_xlings(install.home, on_windows()))
        if (fs::is_regular_file(c, ec)) return c;
    return mcpp::invocation::which("xlings");
}

// The steps from here to an mcpp xlings installed.
std::string steps_to_xlings(bool haveXlings) {
    std::string s;
    if (!haveXlings) s += std::format("\n         {}", up::xlings_install_command(on_windows()));
    s += "\n         xlings install mcpp";
    return s;
}

// A project whose xlings declaration names mcpp chooses its version: the shim that ran this mcpp
// states the project's directory.
bool pinned_by_project() {
    const auto dir = mcpp::invocation::get("XLINGS_PROJECT_DIR");
    return dir && !dir->empty() && up::project_names_mcpp(*dir);
}

// The running program's file, absolute: an image is named as its runner was given it, which may be
// relative (mcpplibs.os env::image).
fs::path own_file() {
    std::error_code ec;
    const auto exe = mcpp::invocation::self_exe_path();
    const auto absolute = fs::absolute(exe, ec);
    return ec ? exe : absolute;
}

std::int64_t now_seconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

}  // namespace

int cmd_self_update(const mcpplibs::cmdline::ParsedArgs& parsed) {
    bool json = false;
    if (auto f = parsed.value("format")) {
        if (!mcpp::wire::parse_format(*f)) {
            mcpp::ui::error(mcpp::wire::unsupported_format(*f));
            return 2;
        }
        json = true;
    }
    const auto exe = own_file();
    const auto install = up::install_of(exe);
    nlohmann::json data{{"channel", std::string(up::describe(install.channel))},
                        {"program", mcpp::home::spelling(exe)}};
    // The refusal's first line carries its token; `help` gives the way out.
    const auto refuse = [&](mcpp::build::refusal::Code code, const std::string& what, const std::string& help) {
        mcpp::build::refusal::record(code);
        const auto token = std::string(mcpp::build::refusal::name(code));
        const auto text = std::format("{} [{}]\n  help: {}", what, token, help);
        if (json) {
            data["reason"] = token;
            data["message"] = text;
            mcpp::wire::emit({.kind = "mcpp.self.update", .effects = {}, .data = data});
        } else {
            mcpp::ui::error(text);
        }
        return 2;
    };

    if (install.channel != up::Channel::xlings) {
        const bool haveXlings = mcpp::invocation::which("xlings").has_value();
        const auto how = install.channel == up::Channel::development
            ? std::string("is a development build, which a build of its tree updates")
            : std::format("came through {}, which updates it", up::describe(install.channel));
        return refuse(mcpp::build::refusal::Code::SelfUpdateOtherChannel,
            std::format("this mcpp ({}) {}; `{}` updates an mcpp xlings installed",
                        mcpp::home::spelling(exe), how, up::command()),
            std::format("an mcpp xlings installs and updates:{}", steps_to_xlings(haveXlings)));
    }
    const auto xlings = xlings_for(install);
    data["home"] = mcpp::home::spelling(install.home);
    if (!xlings)
        return refuse(mcpp::build::refusal::Code::SelfUpdateNoXlings,
            std::format("no xlings to update this mcpp with: the home {} holds none, and PATH names none",
                        mcpp::home::spelling(install.home)),
            std::format("install xlings, then mcpp through it:{}", steps_to_xlings(false)));

    std::vector<std::string> argv{xlings->string(), "update", "mcpp", "-y"};
    const mcpp::run::Options options{
        .env = {{"XLINGS_HOME", install.home.string()}},
        // In the home, outside any project: the update is of the home's mcpp.
        .unset = {"XLINGS_PROJECT_DIR"},
        .cwd = install.home.string(),
        .input = mcpp::run::Input::inherit,
        // A machine-readable answer keeps standard output for the envelope; xlings' own output
        // is read and given to standard error.
        .streams = json ? mcpp::run::Streams::merged : mcpp::run::Streams::inherit,
    };
    const auto step = [&](const std::vector<std::string>& words) {
        // xlings draws on the terminal itself.
        mcpplibs::cliui::screen::release();
        const auto r = mcpp::run::execute(words, options);
        if (json) mcpp::ui::block(r.output);
        return r.exit_code;
    };
    int status = 0;
    const auto version = mcpp::run::execute({xlings->string(), "--version"}, {.env = options.env, .unset = options.unset, .cwd = options.cwd});
    if (up::keeps_declared(version.output)) {
        if (!json) mcpp::ui::status("Updating", std::format("xlings first: this one leaves a declared mcpp where it is ({})",
                                                            mcpp::home::spelling(*xlings)));
        const std::vector<std::string> own{xlings->string(), "self", "update"};
        if (status = step(own); status != 0) argv = own;
    }
    if (status == 0) {
        if (!json) mcpp::ui::status("Updating", std::format("mcpp {} through {}", mcpp::MCPP_VERSION,
                                                            mcpp::home::spelling(*xlings)));
        status = step(argv);
    }
    if (json) {
        data["xlings"] = mcpp::home::spelling(*xlings);
        data["command"] = argv;
        data["exitCode"] = status;
        data["reason"] = "none";
        mcpp::wire::emit({.kind = "mcpp.self.update", .effects = {}, .data = data});
    }
    return status;
}

void say_update_notice(const mcpplibs::cmdline::ParsedArgs& parsed) {
    if (!up::index_synced() || mcpp::ui::is_quiet() || machine_output(parsed)) return;
    if (!mcpp::ui::terminal::is_terminal(mcpp::ui::terminal::Stream::Err)) return;
    if (auto ci = mcpp::invocation::get("CI"); ci && !ci->empty()) return;
    const auto stated = mcpp::invocation::get("MCPP_UPDATE_NOTICE");
    if (stated && *stated == "0") return;
    const auto install = up::install_of(own_file());
    if (install.channel != up::Channel::xlings || pinned_by_project()) return;
    auto cfg = mcpp::config::load_or_init(true, {}, {}, mcpp::config::Initialization::ReadOnly);
    if (!cfg || (!cfg->updateNotice && !(stated && *stated == "1"))) return;
    const auto ref = mcpp::provider::parse_ref("xim:mcpp");
    const auto status = mcpp::provider::open(mcpp::config::make_xlings_env(*cfg))->status(std::span(&ref, 1));
    if (status.size() != 1 || !status[0].error.empty() || status[0].version.empty()) return;
    const auto& latest = status[0].version;
    const auto record = cfg->mcppHome / "state" / "notices.json";
    const auto now = now_seconds();
    if (!up::due(mcpp::MCPP_VERSION, latest, up::read_said(record), now)) return;
    // One sentence, said after the command's output with the run's other closing notices; a tip is
    // broken at words to the terminal's width.
    mcpp::diag::closing("upgrade/newer-release", std::format("mcpp {} is available (this is mcpp {}); `{}` installs it",
                                                             latest, mcpp::MCPP_VERSION, up::command()));
    (void)up::write_said(record, up::Said{latest, now});
}

} // namespace mcpp::cli
