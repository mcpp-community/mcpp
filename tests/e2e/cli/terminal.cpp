// A build on a terminal: the status row names the action that runs, and `--play-game` restores the
// terminal however the build ends (formerly tests/e2e/843, 845).
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

bool matches(const std::string& text, std::string_view pattern) {
    return std::regex_search(text, std::regex{std::string(pattern)});
}

// A run of `n` braille cells (U+2800..U+28FF).
bool braille_run(std::string_view text, std::size_t n) {
    std::size_t run = 0;
    for (char32_t c : s::decode_utf8(text)) {
        run = (c >= 0x2800 && c <= 0x28ff) ? run + 1 : 0;
        if (run >= n) return true;
    }
    return false;
}

std::vector<std::string> split_rows(std::string_view text) {
    std::vector<std::string> out;
    std::string cur;
    for (char ch : text) {
        if (ch == '\r' || ch == '\n') {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(ch);
        }
    }
    out.push_back(cur);
    return out;
}

constexpr std::string_view slow_install = R"cpp(import mcpp;
#include <string>
int main() {
    const std::string prefix = std::string(mcpp::out_dir()) + "/tool";
    mcpp::action a;
    a.id   = "app:install";
    a.role = mcpp::roles::prepare;
    a.arg("python3").arg("-c")
     .arg("import os, sys, time; time.sleep(4); os.makedirs(sys.argv[1], exist_ok=True); open(os.path.join(sys.argv[1], \"ready\"), \"w\").close()")
     .arg(prefix.c_str())
     .output((prefix + ".stamp").c_str())
     .output_dir(prefix.c_str())
     .submit();
    return 0;
}
)cpp";

s::project app() {
    return s::project({{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n\n[targets.app]\nkind = \"bin\"\nmain = \"src/main.cpp\"\n"},
                       {"src/main.cpp", "int main() { return 0; }\n"},
                       {"build.mcpp", slow_install}});
}

// mcpp `args` in `p` on a terminal of 40 rows and 120 columns: its session's controlling
// terminal, all three standard streams (or standard input from /dev/null).
s::spawn on_terminal(const s::project& p, std::vector<std::string> args,
                     std::vector<std::pair<std::string, std::optional<std::string>>> env, bool stdin_null = false) {
    auto c = s::mcpp_command(std::move(args), p.dir());
    s::spawn sp{.argv = c.argv, .cwd = p.dir(), .env = c.env};
    sp.env.insert(sp.env.end(), env.begin(), env.end());
    sp.in = stdin_null ? s::stream::null : s::stream::terminal;
    sp.out = sp.err = s::stream::terminal;
    sp.session = true;
    return sp;
}

// The words of `stty -g` in `file`, the kernel's PENDIN (0x20000000 in a BSD `gfmt1` lflag) left
// out: macOS sets it whenever ICANON is turned back on and the next read clears it, so it is not
// a mode mcpp left behind. Empty when the file is absent.
std::string stty_mode(const fs::path& file) {
    if (!fs::is_regular_file(file)) return {};
    auto g = s::read_file(file);
    while (!g.empty() && (g.back() == '\n' || g.back() == '\r')) g.pop_back();
    if (!g.starts_with("gfmt1:")) return g;
    std::string out;
    for (auto part : std::views::split(std::string_view(g), ':')) {
        std::string f(part.begin(), part.end());
        if (f.starts_with("lflag="))
            f = std::format("lflag={:x}", std::stoul(f.substr(6), nullptr, 16) & ~0x20000000ul);
        out += (out.empty() ? "" : ":") + f;
    }
    return out;
}

// `--play-game=snake` in `p` through a shell in the terminal's session, which records the mode
// before and after mcpp (`stty -g`): on macOS the terminal is revoked for everyone else once the
// session leader exits, so the shell, still in the session, reads it. The shell traps SIGINT (a
// trap, not an ignore, so mcpp starts with the default action) and exits with mcpp's status.
struct played {
    int status = -1;
    std::string plain;
    std::optional<s::terminal_mode> during;
    std::string before, after;
};
played play(const s::project& p, bool interrupt) {
    fs::remove(p.at("before.txt"));
    fs::remove(p.at("after.txt"));
    auto sp = on_terminal(p, {"build", "--play-game=snake"}, {{"TERM", "xterm-256color"}, {"LANG", "C.UTF-8"}, {"NO_COLOR", std::nullopt}, {"LC_ALL", std::nullopt}});
    const auto mcpp = sp.argv;
    sp.argv = {"sh", "-c", "trap : INT; stty -g > before.txt; \"$0\" \"$@\"; code=$?; stty -g > after.txt; exit $code"};
    sp.argv.insert(sp.argv.end(), mcpp.begin(), mcpp.end());
    auto proc = s::process::start(sp);
    played out;
    // The keys go when the status row that carries the score first appears: the frame the
    // build drew, not a wall-clock delay, which sent them into the Programs phase whenever the
    // build program took that long. A build that never draws the row is a failure, not a hang.
    proc.wait_for(R"(Building .* · snake \d+)", std::chrono::seconds{60});
    out.during = proc.mode();
    for (std::string_view key : {"\x1b[B", "\x1b[C", "\x1b[A"}) {
        proc.send(key);
        std::this_thread::sleep_for(std::chrono::milliseconds{150});
    }
    if (interrupt) proc.send("\x03");
    out.status = proc.wait();
    out.plain = s::strip_escapes(proc.terminal());
    std::erase(out.plain, '\r');
    out.before = stty_mode(p.at("before.txt"));
    out.after = stty_mode(p.at("after.txt"));
    return out;
}

// The processes still running the prepare action of the project at `dir` (`ps`, on Linux and
// macOS): its command line names `time.sleep(4)` and a path under the project.
std::vector<std::string> prepare_actions_alive(const fs::path& dir) {
    auto r = e2e::run({.argv = {s::on_path("ps").value_or("/bin/ps").string(), "-axo", "pid=,command="}});
    std::vector<std::string> alive;
    for (auto& line : split_rows(r.out))
        if (line.contains("time.sleep(4)") && line.contains(dir.string())) alive.push_back(line);
    return alive;
}

E2E terminal{"terminal", s::home_fixture, [] {
    "843 a terminal names the action that runs"_test[s::python3][s::unix_shell] = [] {
        // T1 the status row names a running prepare action, its package and clock; T2 the
        // package once, a blank line before Finished; T3 no status row after Finished; T4 the
        // phase in 12 columns and a 24-cell screen; T5 the status row is the last row and no
        // blank row precedes it.
        auto p = app();
        auto proc = s::process::start(on_terminal(p, {"build"}, {{"TERM", "xterm-256color"}, {"LANG", "C.UTF-8"}, {"MCPP_PROGRESS", "snake"},
                                                                 {"NO_COLOR", std::nullopt}, {"LC_ALL", std::nullopt}}));
        const int status = proc.wait();
        const auto& text = proc.terminal();
        const auto plain = s::strip_escapes(text);
        const auto screen = s::screen_of(text);
        expect(fatal(status == 0)) << "the build failed\n" << plain;
        expect(fatal(matches(plain, R"(app: app:install \d+:\d\d)"))) << "T1: no status line named the running action\n" << plain;
        std::optional<std::size_t> at;
        for (std::size_t i = 0; i < screen.size(); ++i)
            if (screen[i].contains("Finished")) at = i;
        expect(fatal(at && *at > 0 && screen[*at - 1].empty())) << "T2: no blank line precedes Finished" << screen;
        expect(fatal(std::ranges::count(screen, std::string("   Compiling app v0.1.0 (.)")) == 1)) << "T2: the package is not named exactly once" << screen;
        for (std::size_t i = *at; i < screen.size(); ++i)
            expect(fatal(!screen[i].contains("Building") && !screen[i].contains("Checking"))) << "T3: the status line was drawn after Finished" << screen;
        std::vector<std::string> rows;
        for (auto& r : split_rows(plain))
            if (matches(r, "^ *(Planning|Running|Building|Checking) ")) rows.push_back(r);
        expect(fatal(!rows.empty())) << "T4: no status row was drawn";
        expect(fatal(std::ranges::all_of(rows, [](const std::string& r) { return matches(r, "^( {4}(Planning|Building|Checking) | {5}Running )"); })))
            << "T4: a status row is not aligned with the verbs" << rows;
        expect(fatal(std::ranges::any_of(rows, [](const std::string& r) { return braille_run(r, 24); }))) << "T4: no status row carries the 24-cell screen" << rows;
        int checked = 0;
        for (std::size_t pos = text.find("\x1b[?7h"); pos != std::string::npos; pos = text.find("\x1b[?7h", pos + 1)) {
            auto now = s::screen_of(std::string_view(text).substr(0, pos + 5));
            while (!now.empty() && now.back().empty()) now.pop_back();
            expect(fatal(!now.empty() && matches(now.back(), "^ *(Planning|Running|Building|Stopping|Checking) ")))
                << "T5: the last row after a frame is not the status row" << now;
            if (now.size() > 1)
                expect(fatal(!now[now.size() - 2].empty())) << "T5: a blank row precedes the status row" << now;
            ++checked;
        }
        expect(fatal(checked >= 3)) << "T5: only " << checked << " frames were drawn";
    };
    "845 play game restores the terminal"_test[s::python3][s::unix_shell] = [] {
        // Build output design 2026-09-30 (revision 3) §5.14, through a pseudo-terminal, with a
        // prepare action that takes four seconds. G1 while the game plays the terminal reads keys
        // without echo and without a line end, and the status row carries the score; G2 after
        // the build the terminal's mode is the mode it had, and a line after Finished states the
        // best round; G3 a Ctrl-C during the game ends mcpp by SIGINT, restores the mode, and
        // the prepare action does not outlive mcpp; G4 with standard input not a terminal the
        // game is off, a line says why, and the build succeeds.
        auto p = app();
        auto g = play(p, false);
        expect(fatal(g.during.has_value())) << "the build ended before the game could be observed\n" << g.plain;
        expect(fatal(!g.during->echo)) << "G1: echo stayed on during the game\n" << g.plain;
        expect(fatal(!g.during->canonical)) << "G1: the terminal still waited for a line end\n" << g.plain;
        expect(fatal(matches(g.plain, R"(Building .* · snake \d+)"))) << "G1: no status row carries the score\n" << g.plain;
        expect(fatal(!g.before.empty() && g.after == g.before)) << "G2: the terminal's mode was not restored: " << g.before << " -> " << g.after;
        expect(fatal(g.status == 0)) << "G2: the build failed (" << g.status << ")\n" << g.plain;
        const auto rows = split_rows(g.plain);
        std::optional<std::size_t> finished, best;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (!finished && rows[i].contains("Finished")) finished = i;
            if (!best && matches(rows[i], R"(^ +Played snake · best \d+$)")) best = i;
        }
        expect(fatal(best.has_value())) << "G2: no line states the best round\n" << g.plain;
        expect(fatal(finished && *best > *finished)) << "G2: the best round is not stated after Finished\n" << g.plain;

        fs::remove_all(p.at("target"));
        g = play(p, true);
        expect(fatal(!g.before.empty() && g.after == g.before)) << "G3: the terminal's mode was not restored: " << g.before << " -> " << g.after;
        expect(fatal(g.status == 130)) << "G3: mcpp did not end by SIGINT (the shell reports " << g.status << ")\n" << g.plain;
        std::this_thread::sleep_for(std::chrono::milliseconds{500});
        const auto alive = prepare_actions_alive(p.dir());
        expect(fatal(alive.empty())) << "G3: the prepare action outlived mcpp" << alive;

        fs::remove_all(p.at("target"));
        auto r = p.mcpp({"build", "--play-game"}, {.input = ""});
        expect(fatal(e2e::succeeded(r))) << "G4: the build failed: " << s::text(r);
        auto proc = s::process::start(on_terminal(p, {"build", "--play-game"}, {{"LANG", "C.UTF-8"}, {"LC_ALL", std::nullopt}}, true));
        const int status = proc.wait();
        const auto plain = s::strip_escapes(proc.terminal());
        expect(fatal(status == 0)) << "G4: the build failed\n" << plain;
        expect(fatal(plain.contains("standard input is not a terminal"))) << "G4: no line says why the game is off\n" << plain;
        expect(fatal(!plain.contains("Played"))) << "G4: a game was played without keys\n" << plain;
    };
}};

}  // namespace
