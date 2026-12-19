
import std;
import mcpplibs.mtest;
import mcpp.build.command_line;

using namespace mcpplibs::mtest;

// The cmd.exe quoting rules are the easiest thing in mcpp to get wrong and
// the hardest to notice: on Linux and macOS the Windows branch is not even
// compiled, so nothing here is exercised by an ordinary local run. These
// tests drive the host-independent shapers directly, so a regression fails
// on every platform instead of only on a Windows runner.

// The command as `/s` hands it to cmd's own grammar: wrapped once.
static std::string wrapped_once(std::string_view command) {
    return "\"" + std::string(command) + "\"";
}

UTest embedded_quotes_are_escaped{"WindowsCommandLine/EmbeddedQuotesAreEscaped", [] {
    auto q = mcpp::build::command_line::quote_windows("a\"b");
    expect(eq(q, "\"a\\\"b\""));
}};

// ─── A user-authored shell command (project `[hooks]`, #496) ─────────────
//
// What cmd.exe does with `/c <tail>` when /S is given: strip the first
// character and the last quote character, run the rest. Modelling it here is
// the whole point — the assertion is "the author's command arrives verbatim",
// not "the string looks plausible".
static std::string cmd_c_tail_under_slash_s(std::string_view line) {
    constexpr std::string_view kPrefix = "cmd.exe /d /s /c ";
    expect(line.starts_with(kPrefix)) << line;
    std::string tail(line.substr(kPrefix.size()));
    if (tail.empty() || tail.front() != '"') return tail;   // rule does not fire
    tail.erase(0, 1);
    tail.erase(tail.rfind('"'), 1);
    return tail;
}

// The switches must arrive BARE. Quoted (`"cmd.exe" "/d" "/s" "/c" "..."`,
// which is what quoting each argument by the CreateProcess rules gives) they
// are no longer switches, and the command tail keeps a quote pair cmd never
// consumes — the CI failure this shape exists to prevent.
UTest shell_command_keeps_cmd_switches_bare{"WindowsCommandLine/ShellCommandKeepsCmdSwitchesBare", [] {
    auto line = mcpp::build::command_line::windows_shell_command_line("echo hi");
    expect(line.starts_with("cmd.exe /d /s /c ")) << line;
    expect(eq(line.find("\"/c\""), std::string::npos)) << line;
}};

// A redirect is the ordinary case for a hook that appends to a log, and it is
// also the case argv quoting destroys: `>` inside a quoted argument is a
// literal, not a redirect.
UTest shell_command_delivers_a_redirect_verbatim{"WindowsCommandLine/ShellCommandDeliversARedirectVerbatim", [] {
    constexpr std::string_view command = "echo start>>hooks.log";
    expect(eq(cmd_c_tail_under_slash_s(mcpp::build::command_line::windows_shell_command_line(command)), command));
}};

// More than one interior quote pair is exactly where the /C rule bites, and
// where the "wrap once" shape earns its keep: whatever the author wrote comes
// back byte for byte.
UTest shell_command_delivers_quoted_paths_verbatim{"WindowsCommandLine/ShellCommandDeliversQuotedPathsVerbatim", [] {
    constexpr std::string_view command =
        R"("C:\Program Files\notify\notify.exe" --title "build done")";
    expect(eq(cmd_c_tail_under_slash_s(mcpp::build::command_line::windows_shell_command_line(command)), command));
}};

// A rule's command reaches CreateProcess as ninja gives it, with no interpreter and its 8191
// characters between: the program is the first word, quoted or not, and the rest of the line is the
// program's to read, byte for byte; a line with no program, or an unclosed quote, has none.
UTest program_line_is_the_program_and_the_rest_as_written{"WindowsCommandLine/ProgramLineIsTheProgramAndTheRestAsWritten", [] {
    using mcpp::build::command_line::windows_program_line;
    const auto quoted = windows_program_line(R"(  "C:\Program Files\gcc\bin\g++.exe" "-IC:/a b" -c x.cpp)");
    expect(fatal(eq(quoted.size(), 2u)));
    expect(eq(quoted[0], std::string(R"(C:\Program Files\gcc\bin\g++.exe)")));
    expect(eq(quoted[1], std::string(R"("-IC:/a b" -c x.cpp)")));
    const auto bare = windows_program_line("C:/gcc/bin/g++.exe\t-c x.cpp");
    expect(fatal(eq(bare.size(), 2u)));
    expect(eq(bare[0], std::string("C:/gcc/bin/g++.exe")));
    expect(eq(bare[1], std::string("-c x.cpp")));
    const auto alone = windows_program_line("g++.exe ");
    expect(fatal(eq(alone.size(), 1u)));
    expect(eq(alone[0], std::string("g++.exe")));
    const std::string longLine = "g++.exe " + std::string(9000, 'I');
    expect(eq(windows_program_line(longLine).at(1).size(), 9000u));
    expect(windows_program_line("   ").empty());
    expect(windows_program_line(R"("C:\gcc\g++.exe -c x.cpp)").empty());
}};

// The POSIX half must keep its own convention — a shared helper that
// silently applied Windows quoting on Linux would break every sh command.
UTest posix_quoting_is_unaffected{"WindowsCommandLine/PosixQuotingIsUnaffected", [] {
    expect(eq(mcpp::build::command_line::quote_posix("/home/my dir"), "'/home/my dir'"));
    expect(eq(mcpp::build::command_line::quote_posix("it's"), "'it'\\''s'"));
}};


// ── An argument that must survive cmd.exe AND the child's argv parser ───────
//
// THE DEFECT. mcpp hands xlings its provisioning request as a JSON argument on
// a shell command line. `shell::quote` answers the CHILD's parser -- MSVCRT,
// whose escape for an embedded quote is `\"` -- and cmd.exe does not know that
// escape: to cmd every `"` toggles a quote state. A JSON payload therefore
// arrives at a `>` with an EVEN number of quotes behind it, cmd reads the `>`
// as a redirection, and the redirection target is the rest of the JSON:
//
//   Provisioning [xlings.workspace] entries declared by dependencies
//       (xim:shaderc@>=2026.3)
//   The filename, directory name, or volume label syntax is incorrect.
//
// Measured on windows-2022. The `>=` shape is what every rule package uses to
// state a floor, and no declaration reachable on Windows had ever carried one,
// so the whole shape was unexercised on that host.
//
// The two simulators below are the criterion. Neither asserts on the SPELLING
// of the escape -- they replay what each parser does and compare the argument
// the child would receive against the one that was meant.
namespace {

// cmd.exe, from `/d /s /c "<line>"` to what CreateProcess receives.
// Returns the command line, and reports whether any redirection or piping
// metacharacter survived unquoted -- which is what actually broke.
struct CmdParse {
    std::string passedOn;
    bool sawActiveMetacharacter = false;
};

CmdParse simulate_cmd_c(std::string_view wrapped) {
    // `/s`: strip the first character and the last quote character.
    std::string line{wrapped};
    if (!line.empty() && line.front() == '"') line.erase(0, 1);
    if (auto last = line.rfind('"'); last != std::string::npos) line.erase(last, 1);

    CmdParse out;
    bool inQuotes = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        // `^` escapes the next character OUTSIDE a quoted region; inside one
        // it is an ordinary character. Modelling only the first half would let
        // this simulator accept a shape cmd does not.
        if (c == '^' && !inQuotes) {
            if (i + 1 < line.size()) out.passedOn.push_back(line[++i]);
            continue;
        }
        if (c == '"') { inQuotes = !inQuotes; out.passedOn.push_back(c); continue; }
        if (!inQuotes && (c == '<' || c == '>' || c == '&' || c == '|'))
            out.sawActiveMetacharacter = true;
        out.passedOn.push_back(c);
    }
    return out;
}

// The MSVCRT argv rules, over the command line cmd passed on.
std::vector<std::string> msvcrt_argv(std::string_view line) {
    std::vector<std::string> argv;
    std::string cur;
    bool inQuotes = false, any = false;
    std::size_t i = 0;
    auto flush = [&] { if (any) { argv.push_back(cur); cur.clear(); any = false; } };
    while (i < line.size()) {
        char c = line[i];
        if (c == '\\') {
            std::size_t n = 0;
            while (i < line.size() && line[i] == '\\') { ++n; ++i; }
            if (i < line.size() && line[i] == '"') {
                cur.append(n / 2, '\\');
                if (n % 2 == 0) inQuotes = !inQuotes;
                else            cur.push_back('"');
                any = true;
                ++i;
            } else {
                cur.append(n, '\\');
                any = any || n > 0;
            }
            continue;
        }
        if (c == '"') { inQuotes = !inQuotes; any = true; ++i; continue; }
        if (!inQuotes && (c == ' ' || c == '\t')) { flush(); ++i; continue; }
        cur.push_back(c);
        any = true;
        ++i;
    }
    flush();
    return argv;
}

constexpr std::string_view kJsonWithAFloor =
    R"({"targets":["xim:shaderc@>=2026.3"],"yes":true})";

} // namespace

UTest plain_quoting_lets_cmd_see_a_redirection{"WindowsCommandLine/PlainQuotingLetsCmdSeeARedirection", [] {
    // The state before the fix, stated so the fix below is not asserting
    // against nothing. This is `shell::quote_windows`, which is correct for
    // the child and incomplete for cmd.
    auto line = "xlings.exe interface install_packages --args "
              + mcpp::build::command_line::quote_windows(kJsonWithAFloor);
    auto parsed = simulate_cmd_c(wrapped_once(line));
    expect(bool(parsed.sawActiveMetacharacter))
        << "if this ever becomes false the simulator stopped modelling cmd, "
           "and the test below proves nothing";
}};

UTest metacharacter_quoting_survives_both_parsers{"WindowsCommandLine/MetacharacterQuotingSurvivesBothParsers", [] {
    auto line = "xlings.exe interface install_packages --args "
              + mcpp::build::command_line::quote_windows_through_cmd(kJsonWithAFloor);
    auto parsed = simulate_cmd_c(wrapped_once(line));

    expect(!parsed.sawActiveMetacharacter)
        << "cmd would still read the `>` in the version floor as a redirection";

    // xlings.exe / interface / install_packages / --args / <json>
    auto argv = msvcrt_argv(parsed.passedOn);
    expect(fatal(eq(argv.size(), 5u))) << parsed.passedOn;
    expect(eq(argv[4], kJsonWithAFloor))
        << "the child received something other than the JSON that was meant";
}};

UTest nothing_to_escape_means_byte_identical_to_plain_quoting{"WindowsCommandLine/NothingToEscapeMeansByteIdenticalToPlainQuoting", [] {
    // The conservative half of the rule, and it is the half that was measured
    // the hard way: an earlier version escaped every metacharacter INCLUDING
    // the quotes, which is defensible on paper and broke every package fetch on
    // Windows -- including the ones whose JSON contains no metacharacter. A
    // payload with nothing to escape must come out exactly as before.
    for (std::string_view plain : {
             R"({"targets":["mcpplibs:tpl-demo@1.0.0"],"yes":true})",
             R"({"targets":["compat:widget@1.38.1"],"yes":true})",
             R"(a plain path C:\Program Files\x)" }) {
        expect(eq(mcpp::build::command_line::quote_windows_through_cmd(plain), mcpp::build::command_line::quote_windows(plain)))
            << "a payload with no metacharacter acquired an escape: " << plain;
    }
}};

UTest metacharacter_quoting_is_unchanged_for_plain_text{"WindowsCommandLine/MetacharacterQuotingIsUnchangedForPlainText", [] {
    // A payload with nothing to escape must not acquire carets, so the common
    // case stays legible in a log.
    constexpr std::string_view plain = R"({"targets":["xim:shaderc@2026.3"]})";
    auto quoted = mcpp::build::command_line::quote_windows_through_cmd(plain);
    auto parsed = simulate_cmd_c(wrapped_once("prog.exe --args " + quoted));
    auto argv = msvcrt_argv(parsed.passedOn);
    expect(fatal(eq(argv.size(), 3u))) << parsed.passedOn;
    expect(eq(argv[2], plain));
}};

// ─── The argv rules of CommandLineToArgvW (2026.10.5.2) ──────────────────
//
// A parser of the rules, so that every quoted argument is checked by what a
// Windows program reads back rather than by the string it looks like.
static std::vector<std::string> argv_of(std::string_view line) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (i >= line.size()) break;
        std::string arg;
        bool quoted = false;
        while (i < line.size() && (quoted || (line[i] != ' ' && line[i] != '\t'))) {
            std::size_t backslashes = 0;
            while (i < line.size() && line[i] == '\\') { ++backslashes; ++i; }
            if (i < line.size() && line[i] == '"') {
                arg.append(backslashes / 2, '\\');
                if (backslashes % 2) arg.push_back('"');
                else quoted = !quoted;
                ++i;
            } else {
                arg.append(backslashes, '\\');
                if (i < line.size() && (quoted || (line[i] != ' ' && line[i] != '\t')))
                    arg.push_back(line[i++]);
            }
        }
        out.push_back(std::move(arg));
    }
    return out;
}

UTest every_argument_round_trips_through_the_argv_rules{"WindowsCommandLine/EveryArgumentRoundTripsThroughTheArgvRules", [] {
    const std::vector<std::string> args = {
        "plain",
        "C:\\Program Files (x86)\\Windows Kits\\10\\",   // vcvars' WindowsSdkDir
        "trailing\\\\",
        "a\\\"b",
        "a\\\\\"b",
        "say \"hi\"",
        "",
        "C:\\dir with space\\file.cpp",
    };
    std::string line;
    for (auto const& a : args) line += mcpp::build::command_line::quote_windows(a) + " ";
    expect(eq(argv_of(line), args)) << line;
}};

UTest an_argument_ending_in_a_backslash_does_not_swallow_the_next{"WindowsCommandLine/AnArgumentEndingInABackslashDoesNotSwallowTheNext", [] {
    const auto line = mcpp::build::command_line::quote_windows("C:\\Kits\\10\\") + " "
                    + mcpp::build::command_line::quote_windows("-o");
    expect(eq(argv_of(line), (std::vector<std::string>{"C:\\Kits\\10\\", "-o"}))) << line;
}};

UTest a_script_argument_with_interpreter_syntax_is_named{"WindowsCommandLine/AScriptArgumentWithInterpreterSyntaxIsNamed", [] {
    // R2, A3: an argument a command interpreter would read as syntax is named, the first one;
    // ordinary paths, spaces, `=` and `!` pass.
    namespace cl = mcpp::build::command_line;
    const std::vector<std::string> plain{"C:\\Program Files\\app.exe", "--level=3", "hello world!", "a,b;c"};
    expect(eq(cl::command_script_problem(plain), std::string()));
    for (std::string_view bad : {"100%", "a^b", "x&calc", "a|b", "<in", ">out", "say \"hi\"", "line\nfeed"}) {
        const std::vector<std::string> args{"ok", std::string(bad)};
        const auto why = cl::command_script_problem(args);
        expect(ne(why.find("argument 2"), std::string::npos)) << bad << " => " << why;
    }
}};

