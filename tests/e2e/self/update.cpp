// A newer mcpp reaches this one through xlings (design 2026-12-18 §5.15): `mcpp self update` runs
// `xlings update mcpp -y` with the xlings of the home whose store holds it, in that home, after that
// xlings' own update where it is one that leaves a declared mcpp where it is; an mcpp another
// channel installed, and one with no xlings, are refused with the way out; and a command
// that refreshed the package index says once, on a terminal, that the index offers a newer mcpp.
// The mcpp under test is copied to where each channel places it; the xlings is a stand-in that
// records what it was asked, so the case's outcome depends on no xlings release.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

using env_list = std::vector<std::pair<std::string, std::optional<std::string>>>;

// The mcpp under test, copied to `dir/bin/mcpp`.
fs::path copied_to(const fs::path& dir) {
    const auto program = dir / "bin" / "mcpp";
    fs::create_directories(program.parent_path());
    fs::copy_file(s::mcpp_path(), program, fs::copy_options::overwrite_existing);
    return program;
}

// mcpp run as the copy at `program`: the case's command, its use of the surface recorded.
s::options as(const fs::path& program, const fs::path& home, env_list env = {}) {
    env.emplace_back("MCPP_HOME", home.string());
    return {.env = std::move(env), .wrap = {"sh", "-c", "program=$1; shift 2; exec \"$program\" \"$@\"", "sh",
                                            program.string()}};
}

// The text of a pseudo-terminal's screen, escapes and carriage returns removed.
std::string on_terminal(std::vector<std::string> args, const fs::path& cwd, const s::options& o) {
    const auto label = args.empty() ? std::string() : args.front();
    auto c = s::mcpp_command(std::move(args), cwd, o);
    s::spawn sp{.argv = c.argv, .cwd = cwd, .env = c.env};
    sp.in = s::stream::null;
    sp.out = sp.err = s::stream::terminal;
    sp.session = true;
    auto proc = s::process::start(sp);
    const int status = proc.wait(std::chrono::minutes{5});
    expect(fatal(eq(status, 0))) << label << ": " << proc.terminal();
    auto plain = s::strip_escapes(proc.terminal());
    std::erase(plain, '\r');
    return plain;
}

E2E update{"update", s::home_fixture, [] {
    "self update runs the xlings of the home that holds it"_test[s::unix_shell] = [] {
        const auto root = s::case_dir();
        const auto xh = root / "xlings-home";
        const auto mcpp = copied_to(xh / "data/xpkgs/xim-x-mcpp/9.9.9");
        const auto asked = root / "asked.log";
        s::write_executable(xh / "subos/current/bin/xlings", std::format(
            "#!/bin/sh\n[ \"$1\" = --version ] && {{ echo \"xlings ${{FAKE_VERSION:-9999.1.1.1}}\"; exit 0; }}\n"
            "echo \"$*|$XLINGS_HOME|$(pwd -P)|${{XLINGS_PROJECT_DIR:-}}\" >> \"{}\"\nexit \"${{FAKE_STATUS:-0}}\"\n",
            asked.generic_string()));
        const auto home = root / "mcpp-home";
        // From inside a project of xlings: the update is still the home's, run in the home.
        auto r = s::mcpp({"self", "update"}, root, as(mcpp, home, {{"XLINGS_PROJECT_DIR", root.string()}}));
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        // The arguments, the home in XLINGS_HOME, the home as the working directory, no project.
        const auto line = s::read_file(asked);
        std::vector<std::string> fields;
        for (auto part : std::views::split(std::string_view(line).substr(0, line.find('\n')), '|'))
            fields.emplace_back(part.begin(), part.end());
        expect(fatal(eq(fields.size(), 4u))) << line;
        expect(eq(fields[0], std::string("update mcpp -y"))) << line;
        expect(fs::equivalent(fields[1], xh)) << line;
        expect(fs::equivalent(fields[2], xh)) << line;
        expect(eq(fields[3], std::string())) << line;
        // Its status is xlings'; the envelope names the xlings, the command and the status.
        r = s::mcpp({"self", "update", "--format", "json"}, root, as(mcpp, home, {{"FAKE_STATUS", "7"}}));
        expect(fatal(eq(r.status, 7))) << s::text(r);
        expect(e2e::contains(r.out, R"("kind": "mcpp.self.update")")) << r.out;
        expect(e2e::contains(r.out, R"("exitCode": 7)")) << r.out;
        expect(e2e::contains(r.out, R"("channel": "xlings")")) << r.out;
        expect(e2e::contains(r.out, "subos/current/bin/xlings")) << r.out;
        // An xlings before 2026.12.23.1 kept a declared mcpp and said it had succeeded: it is updated first, and
        // where that fails nothing else is asked of it.
        const auto asked_of = [&](std::string_view version, std::string_view status) {
            fs::remove(asked);
            r = s::mcpp({"self", "update"}, root, as(mcpp, home, {{"FAKE_VERSION", std::string(version)}, {"FAKE_STATUS", std::string(status)}}));
            std::string words;
            std::istringstream lines{s::read_file(asked)};
            for (std::string one; std::getline(lines, one);) words += one.substr(0, one.find('|')) + ";";
            return words;
        };
        expect(eq(asked_of("2026.12.22.2", "0"), std::string("self update;update mcpp -y;"))) << s::text(r);
        expect(eq(asked_of("2026.12.22.2", "3"), std::string("self update;"))) << s::text(r);
        expect(eq(r.status, 3)) << s::text(r);
        expect(eq(asked_of("2026.12.23.1", "0"), std::string("update mcpp -y;"))) << s::text(r);
    };

    "self update names the channel that installed it and the way to xlings"_test[s::unix_shell] = [] {
        e2e::expect_diagnostic(R"(\[self-update-other-channel\])");
        const auto root = s::case_dir();
        const auto mcpp = copied_to(root / "brew/Cellar/mcpp/9.9.9");
        auto r = s::mcpp({"self", "update"}, root, as(mcpp, root / "mcpp-home", {{"PATH", "/usr/bin:/bin"}}));
        expect(fatal(eq(r.status, 2))) << s::text(r);
        expect(e2e::contains(s::text(r), "came through Homebrew, which updates it")) << s::text(r);
        expect(e2e::contains(s::text(r), "[self-update-other-channel]")) << s::text(r);
        expect(e2e::contains(s::text(r), "quick_install.sh | bash")) << s::text(r);
        expect(e2e::contains(s::text(r), "xlings install mcpp")) << s::text(r);
        expect(fatal(!fs::exists(root / "brew/Cellar/mcpp/9.9.9/bin/xlings"))) << "an xlings was placed";
    };

    "self update with no xlings gives this host's installer"_test[s::unix_shell] = [] {
        e2e::expect_diagnostic(R"(\[self-update-no-xlings\])");
        const auto root = s::case_dir();
        const auto xh = root / "xlings-home";
        const auto mcpp = copied_to(xh / "data/xpkgs/xim-x-mcpp/9.9.9");
        auto r = s::mcpp({"self", "update", "--format", "json"}, root, as(mcpp, root / "mcpp-home", {{"PATH", "/usr/bin:/bin"}}));
        expect(fatal(eq(r.status, 2))) << s::text(r);
        expect(e2e::contains(r.out, R"("reason": "self-update-no-xlings")")) << r.out;
        r = s::mcpp({"self", "update"}, root, as(mcpp, root / "mcpp-home", {{"PATH", "/usr/bin:/bin"}}));
        expect(fatal(eq(r.status, 2))) << s::text(r);
        expect(e2e::contains(s::text(r), "[self-update-no-xlings]")) << s::text(r);
        expect(e2e::contains(s::text(r), "curl -fsSL https://raw.githubusercontent.com/openxlings/xlings/main/tools/other/quick_install.sh | bash")) << s::text(r);
        expect(e2e::contains(s::text(r), "xlings install mcpp")) << s::text(r);
    };

    "the configuration says whether a newer mcpp is told"_test = [] {
        e2e::expect_diagnostic("--update-notice maybe: expected true or false");
        s::own_home(s::home::fresh);
        const auto dir = s::case_dir();
        auto r = s::mcpp({"self", "config", "--update-notice", "false"}, dir);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(e2e::contains(s::text(r), "notices.update = false")) << s::text(r);
        r = s::mcpp({"self", "config"}, dir);
        expect(s::has_line(s::text(r), R"(notices\.update +=? *false)")) << s::text(r);
        r = s::mcpp({"self", "config", "--update-notice", "maybe"}, dir);
        expect(eq(r.status, 2)) << s::text(r);
        expect(e2e::contains(s::text(r), "expected true or false")) << s::text(r);
    };

    "a refreshed index that offers a newer mcpp is told once on a terminal"_test[s::unix_shell] = [] {
        // The stand-in is the home's provider: its index refresh succeeds (mcpp's own index staged
        // as an empty tree), it places the tools a home bootstraps, and it resolves `xim:mcpp` to
        // 9999.1.1.1; the mcpp runs from that home's store, so xlings installed it.
        e2e::expect_diagnostic("init incomplete");
        const auto root = s::case_dir();
        const auto xh = root / "xlings-home";
        s::stand_in_xlings(xh, R"SH(here=$(cd "$(dirname "$0")/.." && pwd)
case "$1 $2" in
  "interface install_packages")
    target=$(printf '%s' "$4" | sed -n 's/.*"targets":\["\([^"]*\)".*/\1/p')
    name=${target#*:}; version=${name#*@}; name=${name%@*}
    d="$here/data/xpkgs/xim-x-$name/$version"
    mkdir -p "$d/bin"
    for f in "$d/$name" "$d/bin/$name"; do printf '#!/bin/sh\necho 1.13.2\n' > "$f"; chmod +x "$f"; done
    printf '%s\n' '{"kind":"result","exitCode":0}'; exit 0 ;;
  "interface sync_index")
    dest=$(printf '%s' "$4" | sed -n 's/.*"dest":"\([^"]*\)".*/\1/p')
    [ -z "$dest" ] || mkdir -p "$dest/pkgs"
    printf '%s\n' '{"kind":"result","exitCode":0}'; exit 0 ;;
  "interface payload_status")
    printf '%s\n' '{"kind":"data","dataKind":"payload_status","payload":{"targets":[{"request":"xim:mcpp","namespace":"xim","name":"mcpp","version":"9999.1.1.1","origin":"absent"}]}}' '{"kind":"result","exitCode":0}'
    exit 0 ;;
  "interface "*)
    printf '%s\n' '{"kind":"result","exitCode":0}'; exit 0 ;;
esac
exit 0
)SH");
        const auto mcpp = copied_to(xh / "data/xpkgs/xim-x-mcpp/9.9.9");
        const auto home = root / "mcpp-home";
        const env_list quiet{{"MCPP_OFFLINE", "1"}, s::reusing};
        auto r = s::mcpp({"self", "init", "--provider", "xlings", "--xlings-home", xh.string()}, root, as(mcpp, home, quiet));
        expect(fatal(e2e::contains(s::text(r), "the machine's xlings, home"))) << s::text(r);

        // Outside any project of xlings, whatever the runner's shell was in.
        const env_list term{s::reusing, {"CI", std::nullopt}, {"MCPP_UPDATE_NOTICE", std::nullopt},
                            {"XLINGS_PROJECT_DIR", std::nullopt}, {"TERM", "xterm-256color"}, {"NO_COLOR", "1"}};
        const auto said = [](const std::string& screen) { return e2e::contains(screen, "mcpp 9999.1.1.1 is available"); };
        auto screen = on_terminal({"index", "update"}, root, as(mcpp, home, term));
        expect(fatal(said(screen))) << "a refresh did not tell the newer mcpp: " << screen;
        expect(e2e::contains(screen, "`mcpp self update` installs it")) << screen;
        expect(fatal(fs::is_regular_file(home / "state/notices.json"))) << "nothing records what was said";
        screen = on_terminal({"index", "update"}, root, as(mcpp, home, term));
        expect(!said(screen)) << "the same version was told twice in a week: " << screen;

        // Each of these keeps it unsaid, the record removed before each.
        const auto again = [&](env_list extra) {
            fs::remove(home / "state/notices.json");
            auto env = term;
            env.insert(env.end(), extra.begin(), extra.end());
            return said(on_terminal({"index", "update"}, root, as(mcpp, home, env)));
        };
        expect(!again({{"CI", "true"}})) << "said under CI";
        expect(!again({{"MCPP_UPDATE_NOTICE", "0"}})) << "said with MCPP_UPDATE_NOTICE=0";
        r = s::mcpp({"self", "config", "--update-notice", "false"}, root, as(mcpp, home, {s::reusing}));
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        expect(!again({})) << "said with notices.update = false";
        expect(again({{"MCPP_UPDATE_NOTICE", "1"}})) << "MCPP_UPDATE_NOTICE=1 did not decide over the configuration";
        // Not to a pipe, and not where a project of xlings names its mcpp.
        fs::remove(home / "state/notices.json");
        r = s::mcpp({"index", "update"}, root, as(mcpp, home, {s::reusing, {"CI", std::nullopt}, {"MCPP_UPDATE_NOTICE", "1"},
                                                              {"XLINGS_PROJECT_DIR", std::nullopt}}));
        expect(!said(s::text(r))) << "said to a pipe: " << s::text(r);
        std::ofstream(root / "xlings.toml") << "[workspace]\nmcpp = \"9.9.9\"\n";
        expect(!again({{"MCPP_UPDATE_NOTICE", "1"}, {"XLINGS_PROJECT_DIR", root.string()}})) << "said to a project that names mcpp";
    };
}};

}  // namespace
