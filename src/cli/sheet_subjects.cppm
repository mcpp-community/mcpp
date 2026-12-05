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
    }};
}

void install_sheets(mcpplibs::cmdline::App& app, std::vector<std::string> rootCommands) {
    mcpplibs::cmdline::agent_skills::install_default(app, mcpp::skills::sheets,
        {.help = "Print how to use the command, for agents",
         .root_commands = std::move(rootCommands),
         .subjects = sheet_subjects(),
         .level = mcpplibs::cmdline::Level::more});
}

} // namespace mcpp::cli
