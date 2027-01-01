// What a person sees of the common commands on terminals of 40 to 120 columns: no row is wider than the window,
// and a list has a row for each item, a narrow window being without the columns that identify nothing (SPEC-012
// §3.1). How a block is drawn is mcpplibs.cliui's to test.
import std;
import mcpplibs.mtest;
import mcpp.test.support;

using namespace mcpplibs::mtest;
namespace s = mcpp::test::support;
namespace fs = std::filesystem;

namespace {

constexpr std::array<unsigned short, 5> widths{40, 60, 80, 100, 120};

// The rows on a terminal of `columns` after `args`, without the blank ones.
std::vector<std::string> shown(const fs::path& cwd, std::vector<std::string> args, unsigned short columns) {
    auto c = s::mcpp_command(std::move(args), cwd);
    s::spawn sp{.argv = c.argv, .cwd = cwd, .env = c.env, .out = s::stream::terminal, .err = s::stream::terminal, .session = true, .cols = columns};
    // A coding agent that started this test is not who reads: it would be given the plain text.
    for (auto name : {"NO_COLOR", "LC_ALL", "MCPP_PROGRESS", "AI_AGENT", "CLAUDE_CODE_CHILD_SESSION", "CODEX_SANDBOX_NETWORK_DISABLED", "CURSOR_AGENT", "GEMINI_CLI"})
        sp.env.push_back({name, std::nullopt});
    sp.env.push_back({"TERM", "xterm-256color"});
    sp.env.push_back({"LANG", "C.UTF-8"});
    auto proc = s::process::start(sp);
    (void)proc.wait();
    auto rows = s::screen_of(proc.terminal());
    std::erase_if(rows, [](const std::string& row) { return row.empty(); });
    return rows;
}

std::size_t width_of(std::string_view row) { return s::decode_utf8(row).size(); }

// A path and a command stay whole, so that they can be copied: such a row may be wider.
bool stays_whole(std::string_view row) {
    static const std::regex whole{R"(^[^A-Za-z/~]*(mcpp( [^ ]+)*|[^ ]+)$)"};
    return std::regex_match(row.begin(), row.end(), whole);
}

void fits(const std::vector<std::string>& rows, std::string_view command, std::size_t columns) {
    const auto wider = std::ranges::find_if(rows, [&](const std::string& row) { return width_of(row) > columns && !stays_whole(row); });
    expect(wider == rows.end()) << "`mcpp " << command << "` at " << columns << " columns: " << (wider == rows.end() ? std::string() : *wider);
}

std::size_t naming(const std::vector<std::string>& rows, std::string_view what) {
    return static_cast<std::size_t>(std::ranges::count_if(rows, [&](const std::string& row) { return row.contains(what); }));
}

E2E layout{"layout", s::home_fixture, [] {
    "no row of a common command is wider than the window"_test[s::unix_shell] = [] {
        const auto root = s::case_dir();
        const auto demo = root / "demo";
        for (const auto columns : widths) {
            fs::remove_all(demo);
            const std::vector<std::pair<fs::path, std::vector<std::string>>> commands{
                {root, {"new", "demo"}},       {demo, {"build"}},          {demo, {"build"}},           {demo, {"clean", "--report"}}, {demo, {"remove", "nosuch"}},
                {root, {"--help"}},            {root, {"build", "--help"}}, {root, {"toolchain", "--help"}}, {root, {"--version"}},     {root, {"bulid"}},
                {root, {"toolchain", "list"}}, {root, {"index", "list"}},  {root, {"index", "status"}}, {root, {"cache", "list"}},      {root, {"cache"}},
                {root, {"self", "env"}},       {root, {"self", "config"}}};
            for (const auto& [cwd, args] : commands) {
                const auto rows = shown(cwd, args, columns);
                const auto command = std::ranges::to<std::string>(args | std::views::join_with(' '));
                expect(!rows.empty()) << "`mcpp " << command << "` wrote nothing";
                fits(rows, command, columns);
            }
        }
    };
    "a list has a row for each item at every width"_test[s::unix_shell] = [] {
        s::project p({{"mcpp.toml", "[package]\nname = \"app\"\nversion = \"0.1.0\"\n"}, {"src/main.cpp", "int main() { return 0; }\n"}});
        const auto built = p.mcpp({"build"});
        expect(fatal(e2e::succeeded(built))) << s::text(built);
        const auto wide = shown(p.dir(), {"clean", "--report"}, 120), indices = shown(p.dir(), {"index", "status"}, 120);
        for (const auto columns : widths) {
            const auto report = shown(p.dir(), {"clean", "--report"}, columns);
            expect(report.size() == wide.size()) << columns << " columns" << report;
            expect(naming(report, ".build-mcpp/host") == 1) << columns << " columns" << report;
            // The sentence after the table is not of it: in a window of a phone's size its command has a row of its own.
            const auto status = shown(p.dir(), {"index", "status"}, columns);
            for (const auto* index : {"    xim ", "    mcpplibs "})
                expect(std::ranges::count_if(status, [&](const std::string& row) { return row.starts_with(index); }) == 1) << columns << " columns" << status;
        }
        // The narrow window is without what identifies nothing; the wide one has it.
        const auto narrow = shown(p.dir(), {"clean", "--report"}, 40);
        expect(narrow.front().contains("total") && !narrow.front().contains("bmi")) << narrow;
        expect(wide.front().contains("total") && wide.front().contains("bmi")) << wide;
        expect(naming(shown(p.dir(), {"index", "status"}, 40), "path") == 0);
        expect(naming(indices, "path") == 1) << indices;
    };
}};

}  // namespace
