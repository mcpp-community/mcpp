// The documents the binary carries agree with the binary (design 2026-11-27 §3.9.2 points 4 and 6):
// every `mcpp ...` example of a sheet under docs/mcpp-skills parses by the command tree and every
// visible top-level command has a sheet; every reason token a refusal can carry, and every code a
// usage error can carry, has an entry `mcpp explain` answers from; docs/50 states each reason
// token's title as the registry does.
import std;
import mcpplibs.mtest;
import mcpplibs.cmdline;
import mcpplibs.cmdline.agent_skills;
import mcpp.cli;
import mcpp.cli.sheet_subjects;
import mcpp.skills;
import mcpp.explain;
import mcpp.build.refusal;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;

namespace {

fs::path repository() { return fs::path(__FILE__).parent_path().parent_path().parent_path(); }

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

UTest sheets_agree_with_the_tree{"CliDocuments/SheetsAgreeWithTheCommandTree", [] {
    const std::vector<std::string> passthrough;
    const mcpplibs::cmdline::App* self = nullptr;
    const auto app = mcpp::cli::command_tree(passthrough, self);
    // The help's examples are in the sheets' `## Examples`, its related commands in their
    // `## Related`, and each subject's form in its command's sheet (design 2026-12-06 §4.2.2).
    const auto problems = mcpplibs::cmdline::agent_skills::check(
        app, mcpp::skills::sheets, {.ascii_only = true, .max_lines = 100, .subjects = mcpp::cli::sheet_subjects(),
                                     .topics = {mcpp::cli::kTopics.begin(), mcpp::cli::kTopics.end()}});
    for (const auto& problem : problems) expect(false) << problem;
}};

UTest help_lines_are_short{"CliDocuments/HelpLinesAreShortAndAscii", [] {
    // A command's line in its parent's help is at most 40 characters, an option's help at most
    // 60, both ASCII (design 2026-12-06 §4.2.1): the help is an index, the sheets the content.
    const std::vector<std::string> passthrough;
    const mcpplibs::cmdline::App* self = nullptr;
    const auto app = mcpp::cli::command_tree(passthrough, self);
    for (const auto& problem : mcpplibs::cmdline::lint(app, {.max_description = 40, .max_option_help = 60,
                                                             .ascii_only = true}))
        expect(false) << problem;
}};

UTest help_is_ascii_and_its_style_is_escapes_only{"CliDocuments/HelpStyleIsEscapesOnly", [] {
    // The style adds escapes and nothing else (design 2026-12-06 principle 2): every help, styled
    // and stripped of its escapes, is the plain help byte for byte; and the plain help is ASCII.
    const std::vector<std::string> passthrough;
    const mcpplibs::cmdline::App* self = nullptr;
    const auto plain = [&] {
        auto app = mcpp::cli::command_tree(passthrough, self);
        (void)app.help_options({.groups_as_sections = true, .help_command = true,
                                .layout = mcpplibs::cmdline::HelpLayout::compact, .width = 80});
        return app;
    }();
    auto styled = plain;
    (void)styled.help_options({.groups_as_sections = true, .help_command = true,
                               .layout = mcpplibs::cmdline::HelpLayout::compact,
                               .style = [](mcpplibs::cmdline::HelpRole role, std::string_view text) {
                                   return std::format("\x1b[{}m{}\x1b[0m", static_cast<int>(role) + 1, text);
                               },
                               .width = 80});
    const auto unescaped = [](std::string_view text) {
        std::string out;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] != '\x1b') { out += text[i]; continue; }
            while (i < text.size() && text[i] != 'm') ++i;
        }
        return out;
    };
    const auto ascii = [](std::string_view text) {
        return std::ranges::all_of(text, [](unsigned char c) { return c == '\n' || (c >= 0x20 && c <= 0x7e); });
    };
    // Every visible command at every depth, at both ends of the levels.
    std::vector<std::string> paths{""};
    const auto walk = [&](this const auto& self, const mcpplibs::cmdline::completions::Command& c,
                          const std::string& path) -> void {
        for (const auto& sub : c.subcommands) {
            if (sub.generated) continue;
            const auto key = path.empty() ? sub.name : path + "." + sub.name;
            paths.push_back(key);
            self(sub, key);
        }
    };
    walk(mcpplibs::cmdline::snapshot(plain), "");
    expect(paths.size() > 40u) << paths.size();
    for (const auto& path : paths)
        for (const auto level : {mcpplibs::cmdline::Level::common, mcpplibs::cmdline::Level::expert}) {
            const auto a = plain.help_text_at(path, level), b = styled.help_text_at(path, level);
            expect(fatal(a.has_value() && b.has_value())) << path;
            expect(*b != *a) << "'" << path << "': the styled help has no escape";
            expect(unescaped(*b) == *a) << "'" << path << "': the styled help differs from the plain one";
            expect(ascii(*a)) << "'" << path << "': the help holds a byte outside printable ASCII";
        }
}};

UTest root_sheet_tasks_are_the_help_sections{"CliDocuments/RootSheetTasksAreTheHelpSections", [] {
    // The root sheet's table of tasks lists, per section of `mcpp -h`, the commands the tree groups
    // there (design 2026-12-06 §4.2.1): the sheet and the help cannot disagree.
    const std::vector<std::string> passthrough;
    const mcpplibs::cmdline::App* self = nullptr;
    const auto app = mcpp::cli::command_tree(passthrough, self);
    std::map<std::string, std::vector<std::string>> sections;
    for (const auto& c : mcpplibs::cmdline::snapshot(app).subcommands)
        if (!c.generated && c.level == mcpplibs::cmdline::Level::common) sections[c.group].push_back(c.name);
    std::string root;
    for (const auto& sheet : mcpp::skills::sheets)
        if (std::string_view(sheet.key) == "root") root.assign(reinterpret_cast<const char*>(sheet.data), sheet.size);
    expect(fatal(!root.empty())) << "no root sheet";
    static const std::regex row{R"(^\| ([A-Z][a-z]+) \| ([^|]+) \|)"};
    static const std::regex command{R"(`([a-z-]+)`)"};
    std::map<std::string, std::vector<std::string>> stated;
    std::istringstream in(root);
    for (std::string line; std::getline(in, line);) {
        std::smatch m;
        if (!std::regex_search(line, m, row)) continue;
        const std::string cells = m[2];
        auto& names = stated[m[1]];
        for (auto it = std::sregex_iterator(cells.begin(), cells.end(), command); it != std::sregex_iterator(); ++it)
            names.push_back((*it)[1]);
    }
    expect(stated == sections) << "the root sheet's sections differ from the help's";
}};

UTest sheets_end_with_related_commands{"CliDocuments/SheetsEndWithRelatedCommands", [] {
    // A command's sheet ends with `## Related`, which names the commands an agent reads on with,
    // each a visible command: the sheets are a network, the root sheet its entry.
    const std::vector<std::string> passthrough;
    const mcpplibs::cmdline::App* self = nullptr;
    const auto app = mcpp::cli::command_tree(passthrough, self);
    std::set<std::string, std::less<>> commands;
    for (const auto& command : mcpplibs::cmdline::snapshot(app).subcommands) commands.insert(command.name);
    static const std::regex named{R"(`mcpp ([a-z][a-z-]*))"};
    for (const auto& sheet : mcpp::skills::sheets) {
        const std::string key(sheet.key);
        if (key == "root") continue;
        const std::string text(reinterpret_cast<const char*>(sheet.data), sheet.size);
        const auto at = text.find("\n## Related\n");
        expect(at != std::string::npos) << "sheet '" << key << "' has no `## Related` section";
        if (at == std::string::npos) continue;
        const std::string related = text.substr(at + 1);
        expect(related.find("\n## ") == std::string::npos) << "sheet '" << key << "' has a section after `## Related`";
        std::size_t links = 0;
        for (auto it = std::sregex_iterator(related.begin(), related.end(), named); it != std::sregex_iterator(); ++it) {
            ++links;
            expect(commands.contains((*it)[1].str()))
                << "sheet '" << key << "' relates `mcpp " << (*it)[1].str() << "`, which is no visible command";
        }
        expect(links > 0) << "sheet '" << key << "' relates no command";
    }
}};

UTest every_reason_token_is_explained{"CliDocuments/EveryReasonTokenIsExplained", [] {
    namespace refusal = mcpp::build::refusal;
    std::set<std::string_view> tokens;
    for (const auto code : refusal::codes()) {
        const auto token = refusal::name(code);
        tokens.insert(token);
        const auto* entry = mcpp::explain::find(token);
        expect(entry != nullptr && entry->kind == mcpp::explain::Kind::Reason)
            << "reason token '" << token << "' has no entry in mcpp.explain";
    }
    for (const auto& entry : mcpp::explain::entries())
        if (entry.kind == mcpp::explain::Kind::Reason)
            expect(tokens.contains(entry.code)) << "mcpp.explain explains '" << entry.code << "', which no refusal carries";
}};

UTest every_usage_code_is_explained{"CliDocuments/EveryUsageCodeIsExplained", [] {
    // The codes mcpplibs.cmdline gives a usage error that a command line can reach, as
    // `MCPP_USAGE_*` (src/cli.cppm usage_error).
    for (const std::string_view code : {"UNKNOWN_COMMAND", "UNKNOWN_OPTION", "MISSING_VALUE", "INVALID_VALUE",
                                        "MISSING_ARGUMENT", "INVALID_ARGUMENT"})
        expect(mcpp::explain::find(std::format("MCPP_USAGE_{}", code)) != nullptr)
            << "MCPP_USAGE_" << code << " has no entry in mcpp.explain";
}};

UTest docs_state_the_registry_titles{"CliDocuments/Docs50StatesTheRegistryTitles", [] {
    // docs/50's reason table, a row per token: the description without its `*(version+)*`
    // annotations is the registry's title.
    const auto text = read(repository() / "docs" / "50-machine-output.md");
    expect(fatal(!text.empty())) << "docs/50-machine-output.md is missing";
    static const std::regex row{R"(^\| `([a-z][a-z0-9-]*)` \| (.+) \|\s*$)"};
    static const std::regex annotation{R"(\s*\*\([^)]*\)\*)"};
    std::map<std::string, std::string> documented;
    std::istringstream in(text);
    bool inTable = false;
    for (std::string line; std::getline(in, line);) {
        // The table's header has an empty second column; other tables have a row named `reason`.
        if (line.starts_with("| `reason` | |")) { inTable = true; continue; }
        if (!inTable) continue;
        if (!line.starts_with("|")) break;
        std::smatch m;
        if (std::regex_match(line, m, row)) documented[m[1]] = std::regex_replace(std::string(m[2]), annotation, "");
    }
    expect(fatal(!documented.empty())) << "docs/50 has no reason table";
    for (const auto& entry : mcpp::explain::entries()) {
        if (entry.kind != mcpp::explain::Kind::Reason) continue;
        const auto it = documented.find(std::string(entry.code));
        expect(it != documented.end()) << "docs/50 has no row for '" << entry.code << "'";
        if (it != documented.end())
            expect(it->second == entry.title) << "docs/50 row '" << entry.code << "' states \"" << it->second
                                              << "\"; mcpp.explain states \"" << entry.title << "\"";
    }
}};

bool printable_ascii(std::string_view text) {
    return std::ranges::all_of(text, [](unsigned char c) { return c == '\n' || (c >= 0x20 && c <= 0x7e); });
}

UTest explain_text_is_ascii{"CliDocuments/ExplainTextIsAscii", [] {
    // An entry is printed to any console code page.
    for (const auto& entry : mcpp::explain::entries())
        expect(printable_ascii(entry.title) && printable_ascii(entry.body))
            << "mcpp.explain entry '" << entry.code << "' holds a byte outside printable ASCII";
}};

} // namespace
