// mcpp.cli.sheet_subjects -- `--agent-skill-doc` at every level of the tree (design 2026-11-27
// §3.9.2, 2026-12-06 §4.6.2): the sheets the build rendered into the binary (docs/mcpp-skills;
// build.mcpp), answered with no file read and nothing asked of the home or the network; and the
// subjects answered at run time -- `mcpp info <package> --agent-skill-doc` is the package's
// sheet, written by its author, read from the home and fetched when the home does not hold it.
// A module of its own, so the command tree and the test that checks each subject's form in its
// command's sheet read one list.
export module mcpp.cli.sheet_subjects;

import std;
import mcpplibs.cmdline;
import mcpplibs.cmdline.agent_skills;

export namespace mcpp::cli {

std::vector<mcpplibs::cmdline::agent_skills::subject> sheet_subjects();

// The sheets that are about no command (design 2026-12-28 §5.2), asked as
// `mcpp --agent-skill-doc <topic>`: docs/mcpp-skills/mcpp-<topic>.
inline constexpr std::array<std::string_view, 3> kTopics{"project", "plugins", "openkal"};
// Whether `mcpp --agent-skill-doc <word>` answers a word that is no command: a
// topic, or a package by its identity, which has a dot or a colon.
bool answers_word(std::string_view word);

// The flag on `app`, its root index listing `rootCommands` in the order the help does.
void install_sheets(mcpplibs::cmdline::App& app, std::vector<std::string> rootCommands);

} // namespace mcpp::cli

// The installation instantiates the library's templates with closures that hold the subjects;
// in the private fragment they stay out of the interface every importer reads (GCC 16 crashed
// reading them through `import mcpp.cli`).
module :private;

import mcpp.skills;   // the sheets build.mcpp rendered from docs/mcpp-skills
import mcpp.pm.package_info;

namespace mcpp::cli {

std::vector<mcpplibs::cmdline::agent_skills::subject> sheet_subjects() {
    return {{
        .command = "info",
        .form    = "mcpp info <package> --agent-skill-doc",
        .what    = "the package's own sheet, written by its author",
        .answer  = [](const mcpplibs::cmdline::ParsedArgs& p) -> std::optional<int> {
            if (p.positional(0).empty()) return std::nullopt;
            return mcpp::pm::package_sheet(p.positional(0), p.value("lines"));
        },
    }, {
        .command = "",
        .form    = "mcpp --agent-skill-doc <package>",
        .what    = "the same sheet, asked at the root",
        .answer  = [](const mcpplibs::cmdline::ParsedArgs& p) -> std::optional<int> {
            if (!answers_word(p.positional(0))) return std::nullopt;
            return mcpp::pm::package_sheet(p.positional(0), std::nullopt);
        },
    }};
}

bool answers_word(std::string_view word) {
    return std::ranges::contains(kTopics, word) || word.find_first_of(".:") != std::string_view::npos;
}

void install_sheets(mcpplibs::cmdline::App& app, std::vector<std::string> rootCommands) {
    mcpplibs::cmdline::agent_skills::install_default(app, mcpp::skills::sheets,
        {.help = "Print how to use the command, for agents",
         .root_commands = std::move(rootCommands),
         .subjects = sheet_subjects(),
         .topics = {kTopics.begin(), kTopics.end()},
         .level = mcpplibs::cmdline::Level::more});
}

} // namespace mcpp::cli
