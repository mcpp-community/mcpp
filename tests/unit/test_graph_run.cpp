import std;
import mcpplibs.mtest;
import mcpplibs.os.platform;
import mcpp.build.graph_run;

using namespace mcpplibs::mtest;
namespace graph_run = mcpp::build::graph_run;
namespace fs = std::filesystem;

// A build graph run by the ninja mcpp links (.agents/docs/2026-12-22-round-closing-and-ci-architecture-design.md
// §13.5): what is run and what is not, the words a failure is told in, and what an interrupted step leaves.

namespace {

struct Graph {
    fs::path dir = fs::temp_directory_path() / std::format("mcpp_graph_run_test_{}", std::random_device{}());
    std::vector<std::string> lines;
    std::size_t steps = 0;

    explicit Graph(std::string_view text) {
        fs::create_directories(dir);
        write("build.ninja", text);
    }
    ~Graph() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    void write(std::string_view name, std::string_view text) const { std::ofstream(dir / name, std::ios::binary) << text; }
    bool holds(std::string_view name) const { return fs::exists(dir / name); }
    graph_run::Graph of() const { return {.dir = dir, .program = ""}; }
    graph_run::Outcome run(graph_run::Options options = {}) {
        lines.clear();
        steps = 0;
        return graph_run::run(of(), options, {.step = [&](const auto&) { ++steps; },
                                              .line = [&](std::string_view line) { lines.emplace_back(line); }});
    }
    bool says(std::string_view text) const {
        return std::ranges::any_of(lines, [&](const std::string& line) { return line.contains(text); });
    }
};

// Commands of the system's interpreter, as text of a rule.
constexpr bool kWindows = mcpplibs::os::is_windows;
constexpr std::string_view kCopy  = kWindows ? "cmd /c copy /y $in $out" : "cp $in $out";
constexpr std::string_view kFail  = kWindows ? "cmd /c echo no such luck& exit 3" : "echo no such luck; exit 3";
constexpr std::string_view kBegin = kWindows ? "cmd /c echo begun> $out& ping -n 60 127.0.0.1" : "echo begun > $out; tail -f /dev/null";
constexpr std::string_view kNoted = kWindows ? "cmd /c echo made> $out& echo $out: a.txt b.txt> $out.d"
                                            : "echo made > $out; echo $out: a.txt b.txt > $out.d";

} // namespace

UTest runs_what_is_out_of_date{"GraphRun/RunsWhatIsOutOfDate", [] {
    Graph g(std::format("rule copy\n  command = {}\nbuild b.txt: copy a.txt\nbuild c.txt: copy b.txt\n", kCopy));
    g.write("a.txt", "a\n");
    expect(!graph_run::up_to_date(g.of(), {}));
    expect(eq(g.run({.goals = {"b.txt"}}).exit_code, 0)) << g.lines;
    expect(eq(g.steps, 1uz));
    expect(g.holds("b.txt") && !g.holds("c.txt"));
    expect(graph_run::up_to_date(g.of(), {"b.txt"}));
    expect(!graph_run::up_to_date(g.of(), {}));
    expect(eq(g.run().exit_code, 0)) << g.lines;
    expect(eq(g.steps, 1uz));
    expect(eq(g.run().exit_code, 0)) << g.lines;
    expect(eq(g.steps, 0uz));
    expect(g.says("ninja: no work to do.")) << g.lines;
}};

UTest a_failure_is_told_in_ninjas_words{"GraphRun/AFailureIsToldInNinjasWords", [] {
    Graph g(std::format("rule fail\n  command = {}\nbuild x: fail\nbuild y: fail\n", kFail));
    expect(eq(g.run({.jobs = 1}).exit_code, 3)) << g.lines;
    expect(eq(g.steps, 1uz));
    expect(g.says("FAILED: [code=3] x ")) << g.lines;
    expect(g.says("no such luck")) << g.lines;
    expect(g.says("ninja: build stopped: subcommand failed.")) << g.lines;
    expect(eq(g.run({.jobs = 1, .keep_going = true}).exit_code, 3)) << g.lines;
    expect(eq(g.steps, 2uz));
    expect(eq(g.run({.goals = {"z"}}).exit_code, 1));
    expect(g.says("ninja: error: unknown target 'z'")) << g.lines;
}};

UTest a_graph_that_is_none_is_refused{"GraphRun/AGraphThatIsNoneIsRefused", [] {
    Graph g("build a: nothing\n");
    expect(eq(g.run().exit_code, 1));
    expect(g.says("unknown build rule 'nothing'")) << g.lines;
    expect(!graph_run::up_to_date(g.of(), {}));
}};

// The step wrote its output and was ended: the output is no result, and the next run makes it again.
UTest what_an_interrupted_step_wrote_is_removed{"GraphRun/WhatAnInterruptedStepWroteIsRemoved", [] {
    Graph g(std::format("rule begin\n  command = {}\nbuild half.txt: begin\n", kBegin));
    bool begun = false;
    const auto out = g.run({.should_stop = [&] { return begun = begun || g.holds("half.txt"); }});
    expect(out.timed_out && out.exit_code != 0) << g.lines;
    expect(begun);
    expect(!g.holds("half.txt"));
    const auto bounded = g.run({.total = std::chrono::milliseconds(500)});
    expect(bounded.timed_out && !g.holds("half.txt")) << g.lines;
}};

UTest what_a_command_read_is_asked_of_the_log{"GraphRun/WhatACommandReadIsAskedOfTheLog", [] {
    Graph g(std::format("rule noted\n  command = {}\n  depfile = $out.d\n  deps = gcc\nbuild made.txt: noted\n", kNoted));
    g.write("a.txt", "a\n");
    g.write("b.txt", "b\n");
    expect(graph_run::recorded_inputs(g.of(), {"made.txt"}).empty());
    expect(eq(g.run().exit_code, 0)) << g.lines;
    const auto read = graph_run::recorded_inputs(g.of(), {"made.txt"});
    expect(fatal(eq(read.size(), 1uz)));
    expect(eq(read.at("made.txt"), std::vector<std::string>{"a.txt", "b.txt"}));
    expect(graph_run::up_to_date(g.of(), {}));
}};
