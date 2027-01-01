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
    graph_run::Outcome run(graph_run::Options options = {}, std::string file = "build.ninja") {
        lines.clear();
        steps = 0;
        auto graph = of();
        graph.file = std::move(file);
        return graph_run::run(graph, options, {.step = [&](const auto&) { ++steps; },
                                              .line = [&](std::string_view line) { lines.emplace_back(line); }});
    }
    bool says(std::string_view text) const {
        return std::ranges::any_of(lines, [&](const std::string& line) { return line.contains(text); });
    }
};

// Commands of the system's interpreter, as text of a rule.
constexpr bool kWindows = mcpplibs::os::is_windows;
constexpr std::string_view kCopy  = kWindows ? "cmd /c copy /y $in $out" : "cp $in $out";
// Writes the file anew: `copy` of Windows gives it the time of its source, which no compiler does.
constexpr std::string_view kWrite = kWindows ? "cmd /c type $in > $out" : "cat $in > $out";
// Places the file as another name of its source, whose time it then has (mcpp.build.stage, a shared library).
constexpr std::string_view kLink  = kWindows ? "cmd /c (if exist $out del $out) & mklink /H $out $in > nul" : "ln -f $in $out";
// Leaves a file that is there as it is.
constexpr std::string_view kKeep  = kWindows ? "cmd /c if not exist $out echo kept> $out" : "test -e $out || echo kept > $out";
constexpr std::string_view kFail  = kWindows ? "cmd /c echo no such luck& exit 3" : "echo no such luck; exit 3";
constexpr std::string_view kBegin = kWindows ? "cmd /c echo begun> $out& ping -n 60 127.0.0.1" : "echo begun > $out; tail -f /dev/null";
// Something left running that holds the command's output open.
constexpr std::string_view kLeaves = kWindows ? "cmd /c start /b ping -n 300 127.0.0.1& echo said> $out& echo said"
                                             : "tail -f /dev/null & echo said > $out; echo said";
// A helper one command leaves running, which holds that command's output open (on Windows it inherits
// the handle, whatever its own output is) and answers the command after it.
constexpr std::string_view kServe = kWindows ? "cmd /c start /b cmd /c serve.cmd > nul 2>&1& echo begun> $out"
                                            : "mkfifo ask answer; (cat ask; echo served > answer) & echo begun > $out";
constexpr std::string_view kAsk   = kWindows ? "cmd /c ask.cmd $out" : "echo hello > ask; cat answer > $out";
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

// Where nobody counts the steps, a verbose run tells each as ninja's program prints it.
UTest a_verbose_run_tells_its_commands{"GraphRun/AVerboseRunTellsItsCommands", [] {
    Graph g(std::format("rule copy\n  command = {}\n  description = COPY $out\nbuild b.txt: copy a.txt\n", kCopy));
    g.write("a.txt", "a\n");
    std::vector<std::string> lines;
    const auto out = graph_run::run(g.of(), {.verbose = true}, {.line = [&](std::string_view l) { lines.emplace_back(l); }});
    expect(eq(out.exit_code, 0)) << lines;
    expect(std::ranges::any_of(lines, [](const std::string& l) {
        return l.starts_with("[1/1] ") && l.contains("a.txt") && !l.contains("COPY");
    })) << lines;
}};

UTest commands_run_side_by_side{"GraphRun/CommandsRunSideBySide", [] {
    std::string text = kWindows ? "rule say\n  command = cmd /c echo $out said& echo $out wrote> $out\n"
                                : "rule say\n  command = echo $out said; echo $out wrote > $out\n";
    for (int i = 0; i < 60; ++i) text += std::format("build s{}.txt: say\n", i);
    Graph g(text);
    expect(eq(g.run({.jobs = 12}).exit_code, 0)) << g.lines;
    expect(eq(g.steps, 60uz));
    for (int i = 0; i < 60; ++i)
        expect(eq(std::ranges::count_if(g.lines, [&](const std::string& l) {
            return l.starts_with(std::format("s{}.txt said", i));
        }), 1)) << i;
}};

UTest what_a_command_left_does_not_hold_the_run{"GraphRun/WhatACommandLeftDoesNotHoldTheRun", [] {
    Graph g(std::format("rule leave\n  command = {}\nbuild said.txt: leave\n", kLeaves));
    const auto out = g.run({.total = std::chrono::seconds(60)});
    expect(!out.timed_out && out.exit_code == 0) << g.lines;
    expect(g.says("said")) << g.lines;
}};

// A linker starts a server that the linkers beside it use (`mspdbsrv.exe`): what a command leaves running lives as
// long as the run, also where the system would end it with the command (Windows).
UTest a_helper_one_command_left_serves_the_next{"GraphRun/AHelperOneCommandLeftServesTheNext", [] {
    Graph g(std::format("rule serve\n  command = {}\nrule ask\n  command = {}\n"
                        "build begun.txt: serve\nbuild answered.txt: ask | begun.txt\n", kServe, kAsk));
    g.write("serve.cmd", "@echo off\r\n:again\r\nif not exist ask (ping -n 2 127.0.0.1 > nul & goto again)\r\n"
                         "echo served> answer.part\r\nren answer.part answer\r\n");
    g.write("ask.cmd", "@echo off\r\necho hello> ask\r\n:again\r\nif not exist answer (ping -n 2 127.0.0.1 > nul & goto again)\r\n"
                       "copy /y answer %1 > nul\r\n");
    const auto out = g.run({.total = std::chrono::seconds(60)});
    expect(!out.timed_out && out.exit_code == 0) << g.lines;
    std::string answer;
    std::getline(std::ifstream(g.dir / "answered.txt"), answer);
    expect(answer.starts_with("served")) << answer;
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

// Two plans of one configuration: a graph and logs each, and files both write. `out.txt` is made by `rule` from the
// plan's own `<plan>.txt`; `same.txt` is left alone once it is there.
struct TwoPlans {
    Graph g{""};

    explicit TwoPlans(std::string_view rule) {
        for (const std::string_view plan : {"a", "b"}) {
            fs::create_directories(g.dir / "plans" / plan);
            g.write(std::format("{}.txt", plan), plan);
            g.write(std::format("plans/{}/build.ninja", plan),
                    std::format("builddir = plans/{0}\nrule make\n  command = {1}\n  restat = 1\nrule keep\n  command = {2}\n"
                                "  restat = 1\nbuild out.txt: make {0}.txt\nbuild same.txt: keep {0}.txt\n", plan, rule, kKeep));
        }
    }
    // Runs the plan, whose own text the file then holds; the steps it took.
    std::size_t run(std::string_view plan) {
        const auto r = g.run({}, std::format("plans/{}/build.ninja", plan));
        expect(eq(r.exit_code, 0)) << g.lines;
        std::ifstream in(g.dir / "out.txt");
        std::string text;
        std::getline(in, text);
        expect(eq(text, std::string(plan))) << g.lines;
        return g.steps;
    }
};

UTest what_another_graph_wrote_is_made_again{"GraphRun/WhatAnotherGraphWroteIsMadeAgain", [] {
    TwoPlans plans(kWrite);
    expect(eq(plans.run("a"), 2uz));
    expect(eq(plans.run("a"), 0uz));
    expect(eq(plans.run("b"), 2uz));
    // Only the file the other one wrote: `same.txt` was left alone by it.
    expect(eq(plans.run("a"), 1uz)) << plans.g.lines;
    expect(eq(plans.run("a"), 0uz)) << plans.g.lines;
    expect(eq(plans.run("b"), 1uz)) << plans.g.lines;
    // Asked without running, the answer is the same.
    auto a = plans.g.of();
    a.file = "plans/a/build.ninja";
    expect(!graph_run::up_to_date(a, {}));
    expect(graph_run::up_to_date(a, {"same.txt"}));
}};

// The time of a file placed by a link is its source's, older than any step that placed it.
UTest what_another_graph_linked_is_linked_again{"GraphRun/WhatAnotherGraphLinkedIsLinkedAgain", [] {
    TwoPlans plans(kLink);
    expect(eq(plans.run("a"), 2uz));
    expect(eq(plans.run("b"), 2uz));
    expect(eq(plans.run("a"), 1uz)) << plans.g.lines;
    expect(eq(plans.run("a"), 0uz)) << plans.g.lines;
    expect(eq(plans.run("b"), 1uz)) << plans.g.lines;
}};

// A step this process does itself is no program and holds no place among the jobs (mcpp#1184): with one job, what a
// waiting step waits for is run beside it, its text and its status are the step's, and a run that ends leaves it.
UTest a_step_of_its_own_holds_no_place{"GraphRun/AStepOfItsOwnHoldsNoPlace", [] {
    Graph g(std::format("rule copy\n  command = {}\nrule wait\n  command = {}\n  restat = 1\n"
                        "build w1: wait\n  of = b.txt\nbuild w2: wait\n  of = b.txt\nbuild b.txt: copy a.txt\n"
                        "build all: phony w1 w2 b.txt\ndefault all\n", kCopy, kFail));
    g.write("a.txt", "a\n");
    std::size_t asked = 0;
    const auto own = [&](int status) {
        return [&, status](const graph_run::Edge& edge) -> graph_run::Step {
            if (edge.rule != "wait") return {};
            return [&, status, output = edge.output, of = edge.value("of")]() -> std::optional<graph_run::Ended> {
                ++asked;
                if (!g.holds(of)) return std::nullopt;
                if (status == 0) g.write(output, "");
                return graph_run::Ended{status, std::format("{} waited\n", output)};
            };
        };
    };
    expect(eq(g.run({.jobs = 1, .own = own(0), .total = std::chrono::seconds{60}}).exit_code, 0)) << g.lines;
    expect(g.says("w1 waited") && g.says("w2 waited")) << g.lines;
    expect(eq(g.steps, 3uz));
    expect(gt(asked, 0uz));

    fs::remove(g.dir / "w1");
    const auto r = g.run({.goals = {"w1"}, .jobs = 1, .own = own(7)});
    expect(ne(r.exit_code, 0));
    expect(g.says("FAILED") && g.says("w1 waited")) << g.lines;

    // Without the one who answers, the step is the program its rule names.
    expect(ne(g.run({.goals = {"w1"}}).exit_code, 0));
    expect(g.says("no such luck")) << g.lines;
}};
