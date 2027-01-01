// mcpp.build.command_line — the spelling of a command that a shell reads: a
// ninja rule, a hook, a command printed for a person to paste.
//
// Provides shell-safe argument quoting for command construction:
//   POSIX:   single-quote wrapping  ('arg')
//   Windows: double-quote wrapping  ("arg")
//
// NOTE on Windows: do NOT use quote() for the FIRST token in a
// popen/system command string — cmd.exe strips a leading " pair.
// Use the raw path string as the first token; quote() is safe for
// arguments only.

export module mcpp.build.command_line;

import std;
import mcpplibs.os.platform;

export namespace mcpp::build::command_line {

// Platform-aware shell argument quoting.
std::string quote(std::string_view s);

// The length of a command line this host starts a program with, leaving room
// for the environment: what one batch of an archiver's members may take when
// the archiver reads no response file.
std::size_t host_line_limit();

// The two halves of `quote`, callable regardless of host. Exposed so the
// Windows command-line shape can be built and unit-tested from any platform
// — the cmd.exe quoting rules are the easiest thing in mcpp to get wrong and
// the hardest to notice, since a Linux/macOS run never executes that code.
std::string quote_windows(std::string_view s);
std::string quote_posix(std::string_view s);

// AN ARGUMENT A COMMAND INTERPRETER WOULD READ AS SYNTAX (design 2026-11-15
// R2, A3). A script the system starts through its interpreter (`.bat`,
// `.cmd`: the system table's `command-scripts`) receives its arguments
// through that interpreter's parser, which expands `%`, escapes with `^`,
// chains with `&` and `|`, redirects with `<` and `>`, and ends a quoted
// span at `"` -- whatever quoting the caller applied (the class of
// CVE-2024-24576). The first such argument, described for a refusal; empty
// when every argument passes as written.
std::string command_script_problem(std::span<const std::string> args);

// AN ARGUMENT OF A COMMAND PRINTED FOR A PERSON TO PASTE (mcpp#832). Left as
// it is when the shell would read it as one word anyway, so the common
// message reads as it always did; quoted by this host's shell rules when it
// would not -- a space, a quote, a glob or a shell metacharacter. Every
// suggested command that carries a path builds the argument with this.
std::string paste_arg(std::string_view s);

// An argument that must survive TWO parsers: cmd.exe's, and then the child
// program's own argv parsing.
//
// `quote_windows` answers only the second. Its `\"` escape belongs to the
// MSVCRT argv rules, and cmd.exe does not know it: to cmd every `"` simply
// toggles a quote state, so a payload carrying an EVEN number of them before a
// metacharacter leaves that character unquoted. Measured on windows-2022 with
// a JSON argument -- `{"targets":["xim:shaderc@>=2026.3"],"yes":true}` puts
// four quotes before the `>`, and cmd read it as a REDIRECTION, answering
//
//   The filename, directory name, or volume label syntax is incorrect.
//
// which arrived as a package-provisioning failure naming a package.
//
// The answer escapes exactly what needs it: quote for the child, then walk the
// result tracking the quote state CMD sees -- every `"` toggles it, because cmd
// does not know MSVCRT's `\"` -- and prefix `^` to any metacharacter that falls
// outside a quoted region. Inside one it is already inert, and `^` there is a
// literal character rather than an escape.
//
// ESCAPING EVERY METACHARACTER INCLUDING THE QUOTES WAS TRIED FIRST AND
// BROKE EVERY PAYLOAD. It is defensible on paper -- with no bare `"`, cmd never
// enters a quoted region and each metacharacter is escaped rather than quoted
// -- and Windows CI answered `exit 1` for every package fetch, including the
// ones whose JSON contains no metacharacter at all. So the rule here is the
// conservative one: a payload with nothing to escape comes out byte-identical
// to `quote_windows`, and only the character that is actually unprotected
// acquires a caret.
//
// `%` IS NOT ESCAPED AND CANNOT BE. Variable expansion happens before caret
// processing, and the batch-file escape (`%%`) is not available on a command
// line. Callers passing text that may contain `%` need a different mechanism;
// the JSON arguments this exists for do not.
std::string quote_windows_through_cmd(std::string_view s);

// Host-selecting: `quote_windows_through_cmd` on Windows, `quote_posix`
// elsewhere. Use this wherever an argument reaches a shell and may contain
// metacharacters -- notably JSON, and any version constraint spelled `>=`.
std::string quote_through_shell(std::string_view s);

// An argument vector as a person reads it in a message: an argument with
// nothing a shell would read specially stands as written, any other is quoted
// for the host's shell, so the text can be pasted to run the same program.
std::string display(const std::vector<std::string>& argv);

// The words of a command as a POSIX shell reads them: separated by white
// space, a part in single quotes taken as it is, a backslash taking the next
// character outside quotes and, inside double quotes, before `$`, a backquote,
// `"`, `\` or a newline.
std::vector<std::string> shell_words(std::string_view text);

// The words of a command started without a shell (a host that starts images itself, SPEC-013 §4.3): read as
// `shell_words` reads them, with no expansion; an operator outside quotes (`| & ; < > ( )` or a newline) and a
// quote left open are refused, naming the command.
std::expected<std::vector<std::string>, std::string> direct_words(std::string_view command);

// The words of a response file (`@<file>`) as GCC, Clang and their linkers
// read one: separated by white space, a part in single or double quotes taken
// as it is, and a backslash taking the next character, inside quotes or not.
std::vector<std::string> response_file_words(std::string_view text);

// The words of a response file as link.exe and lld-link read one, by the rules
// of CommandLineToArgvW: separated by white space outside double quotes, a
// backslash a character of the word unless backslashes precede a double quote
// (2n of them are n and the quote opens or closes; 2n+1 are n and a quote),
// and two double quotes inside quotes one of them. A native Windows path is a
// word as written (mcpp#931: the files a link's response file names).
std::vector<std::string> windows_response_file_words(std::string_view text);

// THE CONTENT OF A RESPONSE FILE CARRYING `args`, one argument per line.
//
// Every compiler driver mcpp supports reads `@file`, but not with one grammar:
// clang and GCC tokenize it the GNU way, where a backslash escapes the next
// character, and cl and clang-cl tokenize it the Windows way, where a backslash
// is literal. `gnuQuoting` picks between them -- single quotes, inside which
// nothing is special, or Windows quoting of whitespace and quotes.
//
// Exported because its quoting is the part worth testing, and the command it
// serves cannot be run on a host whose limit it does not cross. Its reader is
// `response_file_words`, or `windows_response_file_words`.
std::string response_file_body(std::span<const std::string> args, bool gnuQuoting);

// The error stream discarded, for a command a shell reads.
const std::string_view null_redirect = (mcpplibs::os::host() == mcpplibs::os::platform::windows) ? "2>nul" : "2>/dev/null";

// ─── The command interpreter of Windows (host-independent, for testing) ────
//
// A command that is one by nature (a `[hooks]` command, a toolchain's
// environment script) reaches cmd.exe as
//
//     cmd.exe /d /s /c "<command>"
//
// /s makes cmd's rule for the rest of the line unconditional (strip exactly
// the outer pair), so the command arrives verbatim however many quotes it
// contains; /d skips AutoRun so a user's registry-installed hook cannot alter
// it. The switches stay bare and the command is wrapped once: cmd reads the
// line by its own grammar, not by the argument rules of CreateProcess, so the
// arguments are given to it as one string (mcpplibs.os `one_string`).
// The arguments after `cmd.exe`, and the whole line they make.
std::vector<std::string> windows_shell_arguments(std::string_view command);
std::string windows_shell_command_line(std::string_view command);

// A command line given to CreateProcess, as ninja runs a rule's command on Windows: the program
// (the first word, which ends at its closing quote or, unquoted, at white space; a backslash is no
// escape in it) and the rest of the line as written, for the program's own argument rules. Empty
// for a line with no program or an unclosed quote.
std::vector<std::string> windows_program_line(std::string_view command);

// An `env LD_LIBRARY_PATH=<dirs> ` prefix for a ninja command on Linux: the
// toolchain's own runtime directories for a host process, without the
// inherited value (which may carry a target program's). "" elsewhere and for
// no directories.
std::string clean_ld_library_path_prefix(const std::vector<std::filesystem::path>& dirs);

} // namespace mcpp::build::command_line

module :private;

// mcpp.build.command_line — the implementation, apart from the interface so
// that its instantiations are not carried by every module that imports it.

namespace mcpp::build::command_line {

// CreateProcess and cmd.exe take 32 767 characters, the program's name included, and the rest is
// room for what the caller adds before the words; elsewhere one argument may hold 128 KiB
// (MAX_ARG_STRLEN on Linux) and the list as a whole far more. The host answers at run time, so an
// ok image takes the limit of the system it runs upon.
std::size_t host_line_limit() {
    return mcpplibs::os::host() == mcpplibs::os::platform::windows ? 30000 : 131072;
}

// THE ARGV RULES OF CommandLineToArgvW AND THE MSVC RUNTIME, NOT ONLY `\"`.
//
// Backslashes are literal unless a run of them precedes a `"`: then 2n
// backslashes stand for n and the quote ends (or begins) a quoted region,
// and 2n+1 stand for n and a literal quote. Escaping only the quote is wrong
// whenever backslashes precede it. The case that was met is an
// argument ENDING in a backslash: `"C:\Kits\10\"` closes nothing, because
// its last two characters are an escaped quote, and every following
// argument shifts. Measured 2026-10-05 in a Visual Studio developer
// environment, whose `WindowsSdkDir` ends in `\`: the LLVM row's std module
// precompile received `Files\Microsoft`, `Visual` and the rest of the
// command as separate inputs. Doubling such a run changes only arguments
// that were parsed wrongly before.
std::string quote_windows(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    std::size_t backslashes = 0;
    for (char c : s) {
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
    out.push_back('"');
    return out;
}

std::string paste_arg(std::string_view s) {
    const bool windows_host = (mcpplibs::os::host() == mcpplibs::os::platform::windows);
    const bool plain = !s.empty() && std::ranges::all_of(s, [windows_host](unsigned char c) {
        return std::isalnum(c) || c == '/' || c == '.' || c == '_' || c == '-' || c == ':'
            || c == '@' || c == '+' || c == '=' || c == ',' || c == '%' || c == '~'
            || (c == '\\' && windows_host) || c >= 0x80;
    });
    return plain ? std::string(s) : quote(s);
}

std::string quote_posix(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('\'');
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out.push_back('\'');
    return out;
}

std::string quote_windows_through_cmd(std::string_view s) {
    const std::string inner = quote_windows(s);
    std::string out;
    out.reserve(inner.size() + 8);
    // cmd's quote state, which is toggled by EVERY `"` -- it does not know
    // MSVCRT's `\"`. Inside a quoted region a metacharacter is already inert
    // and `^` is a literal character, so only the characters that fall OUTSIDE
    // one are escaped. That keeps the result byte-identical to `quote_windows`
    // for every payload with nothing to escape, which is nearly all of them.
    bool inQuotes = false;
    for (char c : inner) {
        if (c == '"') { inQuotes = !inQuotes; out.push_back(c); continue; }
        if (!inQuotes) {
            switch (c) {
                case '<': case '>': case '&': case '|':
                case '^': case '(': case ')':
                    out.push_back('^');
                    break;
                default:
                    break;
            }
        }
        out.push_back(c);
    }
    return out;
}

std::string quote(std::string_view s) {
    if (mcpplibs::os::host() == mcpplibs::os::platform::windows) return quote_windows(s);
    else return quote_posix(s);
}

std::string quote_through_shell(std::string_view s) {
    if (mcpplibs::os::host() == mcpplibs::os::platform::windows) return quote_windows_through_cmd(s);
    else return quote_posix(s);
}

namespace {

// `syntax`, where asked for: the first operator that stands outside quotes, or the quote left open.
std::vector<std::string> split(std::string_view text, bool responseFile, char* syntax = nullptr) {
    std::vector<std::string> words;
    std::string cur;
    bool any = false;
    char quote = 0;
    auto escapes = [&](char next) {
        if (responseFile || quote == 0) return true;
        return quote == '"' && (next == '$' || next == '`' || next == '"' || next == '\\' || next == '\n');
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\\' && i + 1 < text.size() && escapes(text[i + 1])) {
            // A shell removes a backslash and the newline after it.
            const char next = text[++i];
            if (responseFile || next != '\n') { cur.push_back(next); any = true; }
        } else if (quote) {
            if (c == quote) quote = 0;
            else cur.push_back(c);
        } else if (c == '\'' || c == '"') {
            quote = c;
            any = true;
        } else if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            if (syntax && !*syntax && c == '\n') *syntax = c;
            if (any) words.push_back(std::move(cur));
            cur.clear();
            any = false;
        } else {
            if (syntax && !*syntax && std::string_view("|&;<>()").contains(c)) *syntax = c;
            cur.push_back(c);
            any = true;
        }
    }
    if (syntax && !*syntax) *syntax = quote;
    if (any) words.push_back(std::move(cur));
    return words;
}

}  // namespace

std::vector<std::string> shell_words(std::string_view text) { return split(text, false); }
std::expected<std::vector<std::string>, std::string> direct_words(std::string_view command) {
    char syntax = 0;
    auto words = split(command, false, &syntax);
    if (!syntax) return words;
    const auto what = syntax == '\'' || syntax == '"' ? std::format("a {} left open", syntax)
                    : syntax == '\n' ? std::string("more than one line")
                    : std::format("the operator `{}`", syntax);
    return std::unexpected(std::format(
        "the command cannot be started without a shell: it holds {}.\n  command: {}", what, command));
}
std::string response_file_body(std::span<const std::string> args, bool gnuQuoting) {
    std::string body;
    for (auto const& a : args) {
        if (gnuQuoting) {
            // GNU TOKENIZATION TREATS A BACKSLASH AS AN ESCAPE, INCLUDING INSIDE
            // QUOTES -- which is where this differs from a POSIX shell, and where
            // the first attempt at this function was wrong. A Windows path
            // written plainly arrives with its separators eaten: clang read
            // `D:\a\mcpp-plugins\...` back as `D:amcpp-plugins...` and
            // reported `no such file or directory`, and single-quoting it changed
            // nothing. Measured with clang 22.1.8: a response file holding
            // `'-DX=a\b'` yields `X=ab`, and one holding `-DX=a\\b` yields
            // `X=a\b`. So every backslash is doubled and every quote escaped,
            // and whitespace is handled by quoting the whole argument.
            const bool quote = a.find_first_of(" \t") != std::string::npos;
            if (quote) body.push_back('"');
            for (char c : a) {
                if (c == '\\' || c == '"') body.push_back('\\');
                body.push_back(c);
            }
            if (quote) body.push_back('"');
            body.push_back('\n');
            continue;
        }
        // Windows tokenization (cl, clang-cl): a backslash is literal except
        // before a quote, so only whitespace and quotes need handling.
        if (a.find_first_of(" \t\"") == std::string::npos) {
            body += a;
            body.push_back('\n');
            continue;
        }
        body.push_back('"');
        std::size_t slashes = 0;
        for (char c : a) {
            if (c == '\\') { ++slashes; body.push_back(c); continue; }
            if (c == '"') { body.append(slashes, '\\'); body += "\\\""; }
            else body.push_back(c);
            slashes = 0;
        }
        // A run of backslashes that ends the argument would escape the closing
        // quote, so it is doubled.
        body.append(slashes, '\\');
        body += "\"\n";
    }
    return body;
}

std::vector<std::string> response_file_words(std::string_view text) { return split(text, true); }

std::vector<std::string> windows_response_file_words(std::string_view text) {
    std::vector<std::string> words;
    std::string cur;
    bool any = false, quoted = false;
    std::size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '\\') {
            std::size_t n = 0;
            while (i + n < text.size() && text[i + n] == '\\') ++n;
            const bool beforeQuote = i + n < text.size() && text[i + n] == '"';
            cur.append(beforeQuote ? n / 2 : n, '\\');
            any = true;
            i += n;
            if (beforeQuote && n % 2 == 1) { cur.push_back('"'); ++i; }
            continue;
        }
        if (c == '"') {
            if (quoted && i + 1 < text.size() && text[i + 1] == '"') { cur.push_back('"'); i += 2; continue; }
            quoted = !quoted;
            any = true;
            ++i;
            continue;
        }
        if (!quoted && (c == ' ' || c == '\t' || c == '\n' || c == '\r')) {
            if (any) words.push_back(std::move(cur));
            cur.clear();
            any = false;
            ++i;
            continue;
        }
        cur.push_back(c);
        any = true;
        ++i;
    }
    if (any) words.push_back(std::move(cur));
    return words;
}

std::string display(const std::vector<std::string>& argv) {
    std::string out;
    for (auto const& a : argv) {
        if (!out.empty()) out += ' ';
        const bool plain = !a.empty() && std::ranges::all_of(a, [](char c) {
            return std::isalnum(static_cast<unsigned char>(c))
                || std::string_view("_-./:=+@%,").contains(c)
                || ((mcpplibs::os::host() == mcpplibs::os::platform::windows) && c == '\\');
        });
        out += plain ? a : quote(a);
    }
    return out;
}

std::vector<std::string> windows_shell_arguments(std::string_view command) {
    return { "/d", "/s", "/c", "\"" + std::string(command) + "\"" };
}

std::string windows_shell_command_line(std::string_view command) {
    std::string line = "cmd.exe";
    for (auto const& a : windows_shell_arguments(command)) line += " " + a;
    return line;
}

std::vector<std::string> windows_program_line(std::string_view command) {
    constexpr std::string_view blank = " \t";
    const auto start = command.find_first_not_of(blank);
    if (start == std::string_view::npos) return {};
    command.remove_prefix(start);
    std::size_t end = 0;
    std::vector<std::string> out;
    if (command.front() == '"') {
        end = command.find('"', 1);
        if (end == std::string_view::npos || end == 1) return {};
        out.emplace_back(command.substr(1, end - 1));
        ++end;
    } else {
        end = std::min(command.find_first_of(blank), command.size());
        out.emplace_back(command.substr(0, end));
    }
    if (const auto rest = command.find_first_not_of(blank, end); rest != std::string_view::npos)
        out.emplace_back(command.substr(rest));
    return out;
}

std::string clean_ld_library_path_prefix(const std::vector<std::filesystem::path>& dirs) {
    if (mcpplibs::os::host() == mcpplibs::os::platform::linux) {
        if (dirs.empty()) return "";
        std::string joined;
        for (auto& d : dirs) {
            if (!joined.empty()) joined += ':';
            joined += d.string();
        }
        return std::format("env LD_LIBRARY_PATH={} ", quote(joined));
    } else {
        (void)dirs;
        return "";
    }
}

} // namespace mcpp::build::command_line

namespace mcpp::build::command_line {

std::string command_script_problem(std::span<const std::string> args) {
    constexpr std::string_view syntax = "%^&|<>\"\r\n";
    for (std::size_t i = 0; i < args.size(); ++i)
        if (auto at = args[i].find_first_of(syntax); at != std::string::npos) {
            const char c = args[i][at];
            const auto shown = c == '\r' ? std::string("a carriage return")
                             : c == '\n' ? std::string("a line feed")
                             : std::format("`{}`", c);
            return std::format("argument {} ('{}') holds {}, which the command interpreter reads as its "
                               "own syntax", i + 1, args[i], shown);
        }
    return {};
}

} // namespace mcpp::build::command_line
