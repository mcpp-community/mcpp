// The command line as its own guide (design 2026-11-27 §3.9): the root's help is the command tree,
// in its groups, with the line that points agents at --agent-skill-doc; `mcpp help <command>` is
// `<command> --help`; --agent-skill-doc answers at the root and below without a project, a home or
// the network; a usage error is one line and its `help:` lines, and a `mcpp.usage` envelope when
// JSON was asked for; a command run outside a project names the next step; `mcpp explain` answers
// the three kinds of code, and the closest codes to one it does not hold.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

// The commands the root help lists, in its order (design 2026-12-06 §4.2.1: five sections by what a
// command acts on), those `--help --all` adds, and some hidden ones.
constexpr std::array kVisible{"new", "build", "run", "test", "clean", "search", "info", "add", "remove", "update",
                              "fetch", "index", "why", "resolve", "explain", "pack", "publish", "emit", "xpkg",
                              "toolchain", "cache", "self"};
constexpr std::array kMore{"version", "stage", "write"};
constexpr std::array kHidden{"dyndep", "link-output", "platform-step", "place-dlls", "coff-def", "carried-files", "bmi-compile"};

std::size_t lines(std::string_view text) { return static_cast<std::size_t>(std::ranges::count(text, '\n')); }

// An empty directory of the case, with no manifest above it.
fs::path empty_dir(std::string_view name) {
    const auto dir = s::case_dir() / name;
    fs::create_directories(dir);
    return dir;
}

E2E usage{"usage", [] {
    "the root help is the command tree and points agents at the sheets"_test = [] {
        const auto here = empty_dir("help");
        const auto r = s::mcpp({"--help"}, here);
        expect(fatal(e2e::succeeded(r))) << s::text(r);
        for (const std::string_view heading : {"\nProject\n", "\nPackages\n", "\nInspect\n", "\nDistribute\n", "\nMachine\n"})
            expect(e2e::contains(r.out, heading)) << "--help has no section " << heading;
        // The sentence about mcpp above the sections begins with the name of a command.
        const auto sections = r.out.find("\nProject\n");
        std::size_t last = 0;
        for (const std::string_view command : kVisible) {
            const auto at = r.out.find(std::format("\n   {} ", command), sections);
            expect(at != std::string::npos) << "--help does not list '" << command << "'";
            if (at != std::string::npos) {
                expect(at > last) << "'" << command << "' is listed out of the tree's order";
                last = at;
            }
        }
        for (const std::string_view command : kMore)
            expect(!e2e::contains(r.out, std::format("\n   {} ", command))) << "--help lists '" << command << "', which --all adds";
        for (const std::string_view command : kHidden)
            expect(!e2e::contains(r.out, std::format("\n   {} ", command))) << "--help lists the internal '" << command << "'";
        expect(e2e::contains(r.out, "how an agent uses mcpp; every command takes it")) << r.out;
        expect(e2e::contains(r.out, "3 more commands, 8 more options")) << r.out;
        // A pipe reads the help without escapes, and no line is wrapped for a terminal it does not have.
        expect(!e2e::contains(r.out, "\x1b[")) << "the help in a pipe carries escapes";
        const auto all = s::mcpp({"--help", "--all"}, here);
        expect(fatal(e2e::succeeded(all)));
        for (const std::string_view command : kMore)
            expect(e2e::contains(all.out, std::format("\n   {} ", command))) << "--help --all does not list '" << command << "'";
        // FORCE_COLOR styles the same text: the escapes removed, the bytes are the plain help's.
        const s::options forced{.env = {{"FORCE_COLOR", "1"}}};
        const auto styled = s::mcpp({"--help"}, here, forced);
        expect(e2e::contains(styled.out, "\x1b[")) << "FORCE_COLOR left the help plain";
        expect(std::regex_replace(styled.out, std::regex("\x1b\\[[0-9;]*m"), "") == r.out)
            << "the styled help is not the plain help with escapes";
        expect(s::mcpp({}, here).out == r.out) << "a bare `mcpp` prints another help";
        expect(s::mcpp({"help"}, here).out == r.out) << "`mcpp help` prints another help";
        const auto build = s::mcpp({"build", "--help"}, here);
        expect(fatal(e2e::succeeded(build)));
        expect(s::mcpp({"help", "build"}, here).out == build.out) << "`mcpp help build` is not `mcpp build --help`";
        const auto pack = s::mcpp({"help", "pack"}, here).out;
        expect(e2e::contains(pack, "Usage\n   mcpp pack")) << "`mcpp help pack` is not pack's help\n" << pack;
        expect(e2e::contains(build.out, "\nExamples\n") && e2e::contains(build.out, "▸  mcpp run ")
               && e2e::contains(build.out, "▸  mcpp build --agent-skill-doc ")) << build.out;
    };

    "--agent-skill-doc answers without a project, a home or the network"_test = [] {
        const auto here = empty_dir("skills");
        const auto unused = s::case_dir() / "unused-home";
        const s::options noHome{.env = {{"MCPP_HOME", unused.string()}}};
        const auto root = s::mcpp({"--agent-skill-doc"}, here, noHome);
        expect(fatal(e2e::succeeded(root))) << s::text(root);
        expect(root.out.starts_with("# mcpp\n")) << root.out.substr(0, 80);
        expect(e2e::contains(root.out, "| `mcpp build --agent-skill-doc` | mcpp-build |")) << "the root has no index of the sheets";
        const auto build = s::mcpp({"build", "--agent-skill-doc"}, here, noHome);
        expect(e2e::succeeded(build) && build.out.starts_with("# mcpp build\n")) << s::text(build);
        // A subcommand with no sheet of its own answers with its nearest ancestor's.
        // Design 2026-12-28 §5.2: a topic is asked by its word, a word that is none is refused with
        // the closest, and one typed as a command is told where its sheet is.
        expect(e2e::contains(root.out, "| `mcpp --agent-skill-doc project` |")) << "the index has no topics";
        for (const auto& [topic, title] : std::vector<std::pair<std::string, std::string>>{
                 {"project", "# The layout and the style of a project\n"}, {"plugins", "# Build programs and plugins\n"},
                 {"openkal", "# Building for other systems\n"}}) {
            const auto sheet = s::mcpp({"--agent-skill-doc", topic}, here, noHome);
            expect(e2e::succeeded(sheet) && sheet.out.starts_with(title)) << s::text(sheet);
        }
        const auto same = s::mcpp({"--agent-skill-doc", "build"}, here, noHome);
        expect(e2e::succeeded(same) && same.out == s::mcpp({"build", "--agent-skill-doc"}, here, noHome).out) << s::text(same);
        const auto none = s::mcpp({"--agent-skill-doc", "projekt"}, here, noHome);
        expect(e2e::exited(none, 2) && e2e::contains(s::text(none), "mcpp --agent-skill-doc project")) << s::text(none);
        e2e::expect_diagnostic("unknown command");
        const auto command = s::mcpp({"openkal"}, here, noHome);
        expect(!e2e::succeeded(command) && e2e::contains(s::text(command), "`mcpp --agent-skill-doc openkal` prints how to use it")) << s::text(command);
        const auto env = s::mcpp({"self", "env", "--agent-skill-doc"}, here, noHome);
        expect(e2e::succeeded(env) && env.out.starts_with("# mcpp self\n")) << s::text(env);
        expect(!fs::exists(unused)) << "answering a sheet made the home";
    };

    "a usage error is one line and its help lines"_test = [] {
        const auto here = empty_dir("usage");
        e2e::expect_diagnostic("unknown command 'buidl'");
        const auto command = s::mcpp({"buidl"}, here);
        expect(e2e::exited(command, 127)) << s::text(command);
        expect(command.out.empty()) << command.out;
        expect(e2e::contains(command.err, "help: the closest command: `build`")) << command.err;
        expect(e2e::contains(command.err, "help: `mcpp --help` lists its commands")) << command.err;
        expect(lines(command.err) == 3) << "a usage error printed more than its line and two help lines:\n" << command.err;

        e2e::expect_diagnostic("unknown option: --jbos");
        const auto option = s::mcpp({"build", "--jbos", "3"}, here);
        expect(e2e::exited(option, 2)) << s::text(option);
        expect(e2e::contains(option.err, "help: the closest option: `--jobs`")) << option.err;
        expect(e2e::contains(option.err, "help: `mcpp build --help` lists its options")) << option.err;

        e2e::expect_diagnostic("unknown command 'lst'");
        const auto nested = s::mcpp({"cache", "lst"}, here);
        expect(e2e::exited(nested, 2)) << s::text(nested);
        expect(e2e::contains(nested.err, "`list`")) << nested.err;
        expect(e2e::contains(nested.err, "`mcpp cache --help`")) << nested.err;

        const auto json = s::mcpp({"build", "--jbos", "3", "--message-format", "json"}, here);
        expect(fatal(e2e::exited(json, 2))) << s::text(json);
        const auto doc = s::json(json.out);
        expect(fatal(doc.is_object())) << json.out;
        expect(doc.value("kind", "") == "mcpp.usage") << json.out;
        expect(doc["data"].value("command", "") == "mcpp build") << json.out;
        const auto& d = doc["diagnostics"].at(0);
        expect(d.value("code", "") == "MCPP_USAGE_UNKNOWN_OPTION") << json.out;
        expect(d["suggestions"].is_array() && d["suggestions"].at(0) == "--jobs") << json.out;
    };

    "a command run outside a project names the next step"_test = [] {
        const auto here = empty_dir("no-project");
        e2e::expect_diagnostic("no mcpp.toml in the current directory or any parent");
        for (const std::vector<std::string> args : {std::vector<std::string>{"build"}, std::vector<std::string>{"add", "gtest@1.15.2"}}) {
            const auto r = s::mcpp(args, here);
            expect(e2e::exited(r, 2) || e2e::exited(r, 1)) << s::text(r);
            expect(e2e::contains(r.err, "no mcpp.toml in the current directory or any parent")) << r.err;
            expect(e2e::contains(r.err, "help: run it in a project, or create one: mcpp new <name>")) << r.err;
        }
    };

    "explain answers the three kinds of code and the closest to an unknown one"_test = [] {
        const auto here = empty_dir("explain");
        for (const std::string_view code : {"E0003", "MCPP_USAGE_UNKNOWN_OPTION", "layer-cycle", "lock-wait-exceeded"}) {
            const auto r = s::mcpp({"explain", std::string(code)}, here);
            expect(e2e::succeeded(r) && r.out.starts_with(std::format("{}: ", code))) << s::text(r);
        }
        e2e::expect_diagnostic("unknown code 'layer-cycel'");
        const auto unknown = s::mcpp({"explain", "layer-cycel"}, here);
        expect(e2e::exited(unknown, 2)) << s::text(unknown);
        expect(e2e::contains(unknown.err, "`layer-cycle`")) << unknown.err;
    };
}};

} // namespace
