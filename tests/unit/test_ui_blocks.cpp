import std;
import mcpplibs.mtest;
import mcpplibs.cliui;
import mcpplibs.os.stdio;
import mcpp.ui;

using namespace mcpplibs::mtest;
namespace cliui = mcpplibs::cliui;

// How a command that does not build answers (SPEC-012 §3.1): what of mcpp's messages becomes which
// part of a block, and what a stream that is no terminal gets of it.

namespace {

struct Written { std::string out, err; };

template <class F>
Written written(F&& body) {
    auto out = mcpplibs::os::stdio::capture::begin(mcpplibs::os::stdio::stream::output).value();
    auto err = mcpplibs::os::stdio::capture::begin(mcpplibs::os::stdio::stream::error).value();
    mcpp::ui::disable_color();
    mcpp::ui::set_quiet(false);
    mcpp::ui::set_voice(mcpp::ui::Voice::Blocks);
    body();
    Written w;
    w.err = err.text();
    w.out = out.text();
    return w;
}

} // namespace

UTest advice_begins_with_its_command{"UiBlocks/AdviceBeginsWithItsCommand", [] {
    const auto one = mcpp::ui::advice("`mcpp index update` refreshes them");
    expect(fatal(eq(one.size(), 1u)));
    expect(eq(one[0].command, "mcpp index update"));
    expect(eq(one[0].purpose, "refreshes them"));
    const auto sentence = mcpp::ui::advice("name a target of the project");
    expect(fatal(eq(sentence.size(), 1u)));
    expect(eq(sentence[0].command, ""));
    expect(eq(sentence[0].purpose, "name a target of the project"));
    // Two commands are two rows, each with what it does.
    const auto two = mcpp::ui::advice("`mcpp info <name>` shows a package; `mcpp add <name>` adds it");
    expect(fatal(eq(two.size(), 2u)));
    expect(eq(two[0].purpose, "shows a package"));
    expect(eq(two[1].command, "mcpp add <name>"));
    expect(eq(two[1].purpose, "adds it"));
    // A backtick that is not closed is a character of the sentence.
    expect(eq(mcpp::ui::advice("`mcpp")[0].command, ""));
}};

UTest a_messages_help_lines_are_what_follows_from_it{"UiBlocks/AMessagesHelpLinesAreWhatFollowsFromIt", [] {
    const auto block = mcpp::ui::message_block(cliui::Mark::Failed,
        "no package 'x'\n"
        "    tried: (mcpplibs, x)\n"
        "      in the index\n"
        "  help: `mcpp index update` takes the index\n"
        "        as it is now\n"
        "  help: name another\n");
    expect(eq(block.summary, "no package 'x'\ntried: (mcpplibs, x)\n  in the index")) << block.summary;
    expect(fatal(eq(block.next.size(), std::size_t{2})));
    expect(eq(block.next[0].command, "mcpp index update"));
    expect(eq(block.next[0].purpose, "takes the index as it is now"));
    expect(eq(block.next[1].purpose, "name another"));
}};

UTest plain_text_of_an_answer{"UiBlocks/PlainTextOfAnAnswer", [] {
    const auto w = written([] {
        mcpp::ui::done("Added mcpplibs.cmdline@0.8.0 to [dependencies]", "now in mcpp.toml", {"a line under it"});
        mcpp::ui::concluded("Nothing stale", {}, cliui::Mark::None);
        mcpp::ui::section("toolchain");
        mcpp::ui::found("gcc 16.1.0");
        mcpp::ui::facts({{"Home", "/h"}});
        mcpp::ui::error("no such thing\n  help: `mcpp search` finds one");
    });
    expect(eq(w.out, "   Nothing stale\n")) << w.out;
    expect(eq(w.err, "✓  Added mcpplibs.cmdline@0.8.0 to [dependencies]   now in mcpp.toml\n"
                     "   a line under it\n"
                     "    Checking toolchain\n"
                     "          ok gcc 16.1.0\n"
                     "        Home /h\n"
                     "error: no such thing\n"
                     "  help: `mcpp search` finds one\n")) << w.err;
}};

UTest a_report_is_its_text_where_no_person_reads{"UiBlocks/AReportIsItsTextWhereNoPersonReads", [] {
    const auto w = written([] {
        {
            mcpp::ui::Report out;
            out.line("toolchain: {} {}", "gcc", "16.1.0");
            out.line("  triple={}", "x86_64-linux-gnu");
        }
        mcpp::ui::page("E0001: a title", "What it says.");
    });
    expect(eq(w.out, "toolchain: gcc 16.1.0\n  triple=x86_64-linux-gnu\nE0001: a title\n\nWhat it says.\n")) << w.out;
    expect(eq(w.err, ""));
}};

// Quiet leaves what a command came to, and the problems.
UTest quiet_leaves_the_result{"UiBlocks/QuietLeavesTheResult", [] {
    const auto w = written([] {
        mcpp::ui::set_quiet(true);
        mcpp::ui::done("Added a thing");
        mcpp::ui::section("home");
        mcpp::ui::found("consistent");
        mcpp::ui::concluded("Pruned 3 entries", "12 MiB");
        mcpp::ui::set_quiet(false);
    });
    expect(eq(w.out, "✓  Pruned 3 entries   12 MiB\n")) << w.out;
    expect(eq(w.err, "")) << w.err;
}};
