// mcpp.build.graph_run --- a build graph run: the goals of a `build.ninja` brought up to date, and what its logs say.
//
// ninja is a library mcpp links (mcpplibs.ninja, `import ninja;`): the graph is read, scheduled and logged in this
// process, and each command is started by mcpp.run, as every program mcpp starts, in a unit of its own that ends with
// mcpp. Where the machine's ninja is allowed (`[build] allow_host_tools = ["ninja"]`), that program runs the graph in
// its place. The two write the same logs, so a directory goes on under either.
//
// Nothing here writes to a terminal. A step that ended and each line of text go to the caller's `Listener`, in the
// words of ninja's own program (`FAILED: ...`, `ninja: error: ...`), which the reports of a failed build are read from.
export module mcpp.build.graph_run;

import std;
import mcpp.run;
import mcpp.build.progress;

export namespace mcpp::build::graph_run {

// The machine's ninja where it is allowed to run graphs; empty: the one mcpp carries does.
std::string program();
// The word for the one mcpp carries where a build's record names the ninja that ran it.
inline constexpr std::string_view kCarried = "ninja";

struct Graph {
    std::filesystem::path dir;                  // the paths of the graph are beneath it, and its commands run in it
    std::string           file = "build.ninja";
    std::string           program = graph_run::program();
};

// A step of the graph that this process does itself, as a question asked until it is answered: one that waits for
// what was started before is no program, and holds no place among the jobs.
struct Ended {
    int         status = 0;
    std::string output;
};
using Step = std::function<std::optional<Ended>()>;

// What a step says of itself.
struct Edge {
    std::string_view                                  rule;
    std::string                                       output;    // its first
    std::function<std::string(const std::string& key)> value;     // of a variable it states
};

struct Options {
    std::vector<std::string>  goals;            // none: the graph's defaults
    int                       jobs = 0;         // 0: `capacity::usual_jobs`
    // The steps this process does itself; empty for one that is a program. The machine's ninja runs every step as a
    // program, so there a waiting one holds a place: `places` of them stand for a job.
    std::function<Step(const Edge&)> own;
    int                       places = 1;
    bool                      keep_going = false;
    bool                      verbose = false;  // a step's text is its command
    mcpp::run::Env            env;              // what its commands are given besides
    std::chrono::milliseconds total{0};         // zero: no bound
    std::function<bool()>     should_stop;
};

struct Listener {
    std::function<void(const progress::StatusLine&)> step;   // a step ended; none: a line of a verbose run
    std::function<void(std::string_view line)>       line;
};

struct Outcome {
    int  exit_code = 0;
    bool timed_out = false;                     // `total` or `should_stop` ended it
};

Outcome run(const Graph& graph, const Options& options, const Listener& listener);

// Whether a run of `goals` would run nothing. A graph that cannot be read is not.
bool up_to_date(const Graph& graph, const std::vector<std::string>& goals);

// What the commands of `outputs` said they had read (the graph's deps log), by the output as it is named.
std::map<std::string, std::vector<std::string>> recorded_inputs(const Graph& graph,
                                                                const std::vector<std::string>& outputs);

}  // namespace mcpp::build::graph_run

module :private;

import ninja;
import mcpplibs.os.fs;
import mcpplibs.os.platform;
import mcpp.build.capacity;
import mcpp.effects;
import mcpp.invocation;

namespace mcpp::build::graph_run {

namespace {

// ─── The ninja mcpp carries ──────────────────────────────────────────────

// Starts the graph's commands and waits for them.
class Commands final : public ninja::CommandRunner {
public:
    // `timedOut` is set when `total` or `should_stop` ends the run; the run gives its commands back to ninja.
    Commands(const Options& options, const std::filesystem::path& dir, bool& timedOut)
        : options_(options), jobs_(static_cast<std::size_t>(std::max(options.jobs, 0))),
          deadline_(options.total.count() > 0 ? std::optional(Clock::now() + options.total) : std::nullopt),
          timedOut_(timedOut), programs_({.env = options.env, .cwd = dir.string()}) {}

    // The machine is asked when there is a command to run, which most builds have not. `jobs` bounds the programs;
    // ninja asks again after each start, and which step it starts next is not known here: while a place is free, any
    // number may come.
    std::size_t CanRunMore() const override {
        if (jobs_ == 0) jobs_ = static_cast<std::size_t>(mcpp::build::capacity::usual_jobs());
        return active_.size() - own_.size() < jobs_ ? std::numeric_limits<std::size_t>::max() : 0;
    }

    bool StartCommand(ninja::Edge* edge) override {
        active_.insert(edge);
        if (options_.own) {
            const Edge said{.rule = edge->rule().name(), .output = edge->outputs_.front()->path(),
                            .value = [edge](const std::string& key) { return edge->GetBinding(key); }};
            if (auto step = options_.own(said)) {
                own_.emplace_back(edge, std::move(step));
                return true;
            }
        }
        programs_.start(mcpp::run::rule_command(edge->EvaluateCommand()), [this, edge](mcpp::run::RunResult r) {
            Result result;
            result.edge = edge;
            result.status = static_cast<ninja::ExitStatus>(r.exit_code);
            result.output = std::move(r.output);
            ended_.push_back(std::move(result));
        });
        return true;
    }

    // False once the run is to end: ninja then removes what the commands it ends had begun to write.
    bool WaitForCommand(Result* result) override {
        for (;;) {
            if (must_end()) {
                result->status = ninja::ExitInterrupted;
                return false;
            }
            ask_own();
            if (!ended_.empty()) break;
            // A step of this process's own is asked as often as a program that waits would look.
            programs_.wait(std::chrono::milliseconds(own_.empty() ? 100 : 5));
        }
        *result = std::move(ended_.front());
        ended_.pop_front();
        active_.erase(result->edge);
        return true;
    }

    std::vector<ninja::Edge*> GetActiveEdges() override { return std::ranges::to<std::vector>(active_); }

    void Abort() override {
        programs_.end();
        active_.clear();
        own_.clear();
        ended_.clear();
    }

private:
    using Clock = std::chrono::steady_clock;

    void ask_own() {
        std::erase_if(own_, [this](auto& one) {
            auto& [edge, step] = one;
            auto answer = step();
            if (!answer) return false;
            Result result;
            result.edge = edge;
            result.status = static_cast<ninja::ExitStatus>(answer->status);
            result.output = std::move(answer->output);
            ended_.push_back(std::move(result));
            return true;
        });
    }

    bool must_end() {
        if (mcpp::run::ending()) return true;
        timedOut_ = (deadline_ && Clock::now() >= *deadline_) || (options_.should_stop && options_.should_stop());
        return timedOut_;
    }

    const Options&                   options_;
    mutable std::size_t              jobs_;     // 0: not asked yet
    std::optional<Clock::time_point> deadline_;
    bool&                            timedOut_;
    std::set<ninja::Edge*>           active_;   // `own_` among them
    std::list<std::pair<ninja::Edge*, Step>> own_;
    std::deque<Result>               ended_;
    mcpp::run::Programs              programs_;
};

// Tells the listener what ninja's program prints, and counts the steps as its status line does.
class Teller final : public ninja::Reporter {
public:
    Teller(const Listener& listener, bool verbose) : listener_(listener), verbose_(verbose) {}

    bool building() const { return building_; }

    void lines(std::string_view text) const {
        while (!text.empty()) {
            const auto end = std::min(text.find('\n'), text.size());
            auto line = text.substr(0, end);
            while (line.ends_with('\r')) line.remove_suffix(1);
            if (listener_.line) listener_.line(line);
            text.remove_prefix(std::min(end + 1, text.size()));
        }
    }

    void Say(Level level, std::string_view text) override {
        lines(std::format("ninja: {}{}", level == Level::kError ? "error: " : level == Level::kWarning ? "warning: " : "",
                          text));
    }
    void EdgeAddedToPlan(const ninja::Edge*) override { ++total_; }
    void EdgeRemovedFromPlan(const ninja::Edge*) override { --total_; }
    void SetExplanations(ninja::Explanations* explanations) override { explanations_ = explanations; }
    void BuildStarted() override {
        building_ = true;
        started_ = finished_ = 0;
    }
    void BuildEdgeStarted(const ninja::Edge*, std::int64_t) override { ++started_; }
    void BuildEdgeFinished(ninja::Edge* edge, std::int64_t, std::int64_t end, ninja::ExitStatus status,
                           const std::string& output) override {
        ++finished_;
        explain(*edge);
        if (listener_.step || verbose_) {
            auto text = edge->GetBinding("description");
            if (text.empty() || verbose_) text = edge->GetBinding("command");
            if (!listener_.step) lines(std::format("[{}/{}] {}", finished_, total_, text));
            else listener_.step({.finished = finished_, .total = total_, .endMs = end, .unstarted = total_ - started_, .text = text});
        }
        if (status != ninja::ExitSuccess) {
            std::string outputs;
            for (const auto* o : edge->outputs_) outputs += o->path() + " ";
            lines(std::format("FAILED: [code={}] {}", static_cast<int>(status), outputs));
            lines(edge->EvaluateCommand());
        }
        lines(output.contains('\x1b') ? ninja::StripAnsiEscapeCodes(output) : output);
    }

private:
    void explain(const ninja::Edge& edge) const {
        if (!explanations_) return;
        std::vector<std::string> why;
        for (const auto* o : edge.outputs_) explanations_->LookupAndAppend(o, &why);
        for (const auto& w : why) lines("ninja explain: " + w);
    }

    const Listener&      listener_;
    bool                 verbose_;
    ninja::Explanations* explanations_ = nullptr;
    bool                 building_ = false;
    std::size_t          total_ = 0, started_ = 0, finished_ = 0;
};

// MCPP_NINJA_DEBUG: ninja's own `-d` topics.
void take_debug_topics() {
    static const bool taken = [] {
        const auto topics = mcpp::invocation::get("MCPP_NINJA_DEBUG").value_or("");
        ninja::g_explaining = topics.contains("explain");
        ninja::g_keep_rsp = topics.contains("keeprsp");
        ninja::g_keep_depfile = topics.contains("keepdepfile");
        return true;
    }();
    (void)taken;
}

// While a request ends mcpp, the run it interrupts removes what its commands had begun to write; mcpp waits for it.
class EndsBeforeMcpp {
public:
    EndsBeforeMcpp() : handle_(mcpp::run::add_cleanup([over = over_] {
        for (int i = 0; i < 200 && !over->load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    })) {}
    ~EndsBeforeMcpp() {
        over_->store(true);
        mcpp::run::remove_cleanup(handle_);
    }
    EndsBeforeMcpp(const EndsBeforeMcpp&) = delete;
    EndsBeforeMcpp& operator=(const EndsBeforeMcpp&) = delete;

private:
    std::shared_ptr<std::atomic<bool>> over_ = std::make_shared<std::atomic<bool>>(false);
    int                                handle_;
};

// ─── Graphs that share a directory ───────────────────────────────────────

constexpr std::string_view kLog = ".ninja_log";

// The logs of a graph lie in its `builddir`, which mcpp states before the first rule, else beside the graph.
std::filesystem::path logs_of(const Graph& graph) {
    std::ifstream in(graph.dir / graph.file, std::ios::binary);
    for (std::string line; std::getline(in, line) && !line.starts_with("rule ") && !line.starts_with("build ");)
        if (constexpr std::string_view key = "builddir = "; line.starts_with(key)) {
            while (line.ends_with('\r')) line.pop_back();
            return graph.dir / line.substr(key.size());
        }
    return graph.dir;
}

// The other graphs' logs, each by its place, its size and its time: a line for each.
std::vector<std::pair<std::filesystem::path, std::string>> logs_beside(const Graph& graph, const std::filesystem::path& own) {
    std::vector<std::pair<std::filesystem::path, std::string>> logs;
    const auto add = [&](const std::filesystem::path& dir) {
        if (dir == own) return;
        const auto file = dir / kLog;
        if (const auto stamp = mcpplibs::os::fs::stamp_of(file)) logs.emplace_back(file, std::format("{} {} {}\n", dir.filename().generic_string(), stamp->size, stamp->modified_ns));
    };
    add(graph.dir);
    std::error_code ec;
    for (std::filesystem::directory_iterator it(graph.dir / "plans", ec), end; !ec && it != end; it.increment(ec)) add(it->path());
    std::ranges::sort(logs);
    return logs;
}

// The log's text without the entries of `outputs` (its fourth column).
std::string without(std::string_view log, const std::set<std::string, std::less<>>& outputs) {
    std::string kept;
    for (const auto part : std::views::split(log, '\n')) {
        const std::string_view line(part);
        std::size_t from = 0;
        for (int column = 0; column < 3 && from != std::string_view::npos; ++column)
            if (from = line.find('\t', from); from != std::string_view::npos) ++from;
        if (from != std::string_view::npos && outputs.contains(line.substr(from, line.find('\t', from) - from))) continue;
        if (!line.empty()) kept.append(line) += '\n';
    }
    return kept;
}

// THE FILES ARE ONE, THE LOGS ARE NOT. Each plan of a configuration has a graph and logs of its own and writes the same
// objects, interfaces and libraries (SPEC-011 §2). Ninja takes a file for made when the log of the graph it runs has the
// command, whoever wrote the file since. One plan staged a dependency's interface, another plan staged that of another
// revision over it, and the first found its own command in its log and a file newer than its input: it built with the
// other revision and said nothing. What another graph wrote after this one, with another command, is taken out of this
// one's log before ninja reads it, and is made again.
//
// An entry's time is that of the file where the command wrote it, and that of the command's start where it left an equal
// file alone: a file older than the entry is still this graph's. A file placed by a link (mcpp.build.stage, a shared
// library) is the exception: its time is its source's and says nothing of when it was placed, so it is placed again.
void forget_rewritten(const Graph& graph) {
    const auto own = logs_of(graph);
    const auto logs = logs_beside(graph, own);
    const auto mine = mcpplibs::os::fs::read(own / kLog);
    if (logs.empty() || !mine) return;
    // What was compared before is not read again: most builds follow one of their own plan.
    const auto note = own / ".ninja_log.beside";
    const auto before = mcpplibs::os::fs::read(note).value_or("");
    const auto now = logs | std::views::values | std::views::join | std::ranges::to<std::string>();
    if (before == now) return;
    std::string why;
    ninja::BuildLog log;
    if (log.Load((own / kLog).string(), &why) != ninja::LOAD_SUCCESS) return;   // ninja says it
    const ninja::RootedDisk disk(graph.dir.string());
    std::set<std::string, std::less<>> rewritten;
    const auto compare = [&](const ninja::BuildLog::LogEntry& theirs) {
        const auto* ours = log.LookupByOutput(theirs.output);
        if (!ours || ours->command_hash == theirs.command_hash || ours->mtime >= theirs.mtime) return;
        std::error_code ec;
        const auto names = std::filesystem::hard_link_count(graph.dir / theirs.output, ec);
        if (disk.Stat(theirs.output, &why) >= theirs.mtime || (!ec && names > 1)) rewritten.insert(theirs.output);
    };
    for (const auto& [file, stated] : logs) {
        if (before.contains(stated)) continue;
        ninja::BuildLog other;
        if (other.Load(file.string(), &why) != ninja::LOAD_SUCCESS) continue;
        for (const auto& [output, entry] : other.entries()) compare(*entry);
    }
    if (!rewritten.empty() && !mcpplibs::os::fs::write_atomic(own / kLog, without(*mine, rewritten))) return;
    (void)mcpplibs::os::fs::write_atomic(note, now);
}

Outcome run_carried(const Graph& graph, const Options& options, const Listener& listener) {
    take_debug_topics();
    const EndsBeforeMcpp ends;
    Teller teller(listener, options.verbose);
    auto dir = ninja::BuildDir::Open(graph.dir.string(), {.graph = graph.file});
    if (!dir) {
        teller.Say(ninja::Reporter::Level::kError, dir.error());
        return {1, false};
    }
    ninja::BuildConfig config;
    if (options.keep_going) config.failures_allowed = std::numeric_limits<int>::max();
    bool timedOut = false;
    const auto outcome = (*dir)->Build(options.goals, config, teller,
                                       std::make_unique<Commands>(options, graph.dir, timedOut));
    if (outcome.up_to_date) teller.Say(ninja::Reporter::Level::kInfo, "no work to do.");
    else if (!outcome.why.empty() && teller.building())
        teller.Say(ninja::Reporter::Level::kInfo, std::format("build stopped: {}.", outcome.why));
    else if (!outcome.why.empty()) teller.Say(ninja::Reporter::Level::kError, outcome.why);
    return {static_cast<int>(outcome.status), timedOut};
}

// ─── The machine's ninja ─────────────────────────────────────────────────

std::vector<std::string> command_line(const Graph& graph, std::initializer_list<std::string> words = {}) {
    std::vector<std::string> argv{graph.program, "-C", graph.dir.string(), "-f", graph.file};
    argv.insert(argv.end(), words);
    return argv;
}

Outcome run_program(const Graph& graph, const Options& options, const Listener& listener) {
    auto argv = command_line(graph);
    if (!listener.step && !options.verbose) argv.push_back("--quiet");
    if (options.verbose) argv.push_back("-v");
    if (options.jobs > 0) argv.push_back(std::format("-j{}", options.jobs * options.places));
    if (options.keep_going) argv.insert(argv.end(), {"-k", "0"});
    if (auto topics = mcpp::invocation::get("MCPP_NINJA_DEBUG")) argv.insert(argv.end(), {"-d", *topics});
    argv.insert(argv.end(), options.goals.begin(), options.goals.end());
    auto env = options.env;
    if (listener.step) env.append_range(progress::status_environment());
    const auto r = mcpp::run::execute(argv, {.env = std::move(env), .total = options.total,
                                             .on_line = [&](std::string_view line) {
        if (auto step = listener.step ? progress::parse_status(line) : std::nullopt) listener.step(*step);
        else if (listener.line) listener.line(line);
    }, .should_stop = options.should_stop});
    return {r.exit_code, r.timed_out};
}

}  // namespace

std::string program() {
    if (mcpp::effects::host_tool_allowed("ninja"))
        if (auto host = mcpp::invocation::which("ninja" + std::string(mcpplibs::os::conventions().exe_suffix)))
            return host->string();
    return {};
}

Outcome run(const Graph& graph, const Options& options, const Listener& listener) {
    forget_rewritten(graph);
    return graph.program.empty() ? run_carried(graph, options, listener) : run_program(graph, options, listener);
}

bool up_to_date(const Graph& graph, const std::vector<std::string>& goals) {
    forget_rewritten(graph);
    if (graph.program.empty()) {
        auto dir = ninja::BuildDir::Open(graph.dir.string(), {.graph = graph.file, .read_only = true});
        return dir && (*dir)->UpToDate(goals).value_or(false);
    }
    auto argv = command_line(graph, {"-n"});
    argv.insert(argv.end(), goals.begin(), goals.end());
    const auto r = mcpp::run::execute(argv);
    return r.exit_code == 0 && r.output.contains("no work to do");
}

std::map<std::string, std::vector<std::string>> recorded_inputs(const Graph& graph,
                                                                const std::vector<std::string>& outputs) {
    std::map<std::string, std::vector<std::string>> out;
    if (outputs.empty()) return out;
    if (graph.program.empty()) {
        auto dir = ninja::BuildDir::Open(graph.dir.string(), {.graph = graph.file, .read_only = true});
        if (!dir) return out;
        for (auto& d : (*dir)->DependenciesOf(outputs).value_or({})) out[d.output] = std::move(d.inputs);
        return out;
    }
    auto argv = command_line(graph, {"-t", "deps"});
    argv.insert(argv.end(), outputs.begin(), outputs.end());
    const auto r = mcpp::run::capture_stdout(argv);
    if (r.exit_code != 0) return out;
    // `<target>: #deps N, deps mtime T (VALID)` and then the inputs, indented.
    std::vector<std::string>* at = nullptr;
    for (auto const part : std::views::split(std::string_view(r.output), '\n')) {
        std::string_view line(part);
        if (!line.starts_with(' ')) {
            const auto colon = line.find(": #deps");
            at = colon == std::string_view::npos ? nullptr : &out[std::string(line.substr(0, colon))];
        } else if (at) {
            at->emplace_back(line.substr(line.find_first_not_of(' ')));
        }
    }
    return out;
}

}  // namespace mcpp::build::graph_run
