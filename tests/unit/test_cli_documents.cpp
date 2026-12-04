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
    const auto problems = mcpplibs::cmdline::agent_skills::check(
        app, mcpp::skills::sheets, {.ascii_only = true, .max_lines = 100});
    for (const auto& problem : problems) expect(false) << problem;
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
