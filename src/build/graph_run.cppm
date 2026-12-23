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

struct Options {
    std::vector<std::string>  goals;            // none: the graph's defaults
    int                       jobs = 0;         // 0: as many as ninja takes on this machine
    bool                      keep_going = false;
    bool                      verbose = false;  // a step's text is its command
    mcpp::run::Env            env;              // what its commands are given besides
    std::chrono::milliseconds total{0};         // zero: no bound
    std::function<bool()>     should_stop;
};

struct Listener {
    std::function<void(const progress::StatusLine&)> step;   // a step ended; none: nobody counts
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
import mcpplibs.os.platform;
import mcpp.effects;
import mcpp.invocation;

namespace mcpp::build::graph_run {

namespace {

// ─── The ninja mcpp carries ──────────────────────────────────────────────

// Starts the graph's commands and waits for them, each on a thread of its own.
class Commands final : public ninja::CommandRunner {
public:
    // `timedOut` is set when `total` or `should_stop` ends the run; the run gives its commands back to ninja.
    Commands(const Options& options, const std::filesystem::path& dir, int jobs, bool& timedOut)
        : options_(options), dir_(dir.string()), jobs_(static_cast<std::size_t>(std::max(jobs, 1))),
          deadline_(options.total.count() > 0 ? std::optional(Clock::now() + options.total) : std::nullopt),
          timedOut_(timedOut) {}
    ~Commands() override { Abort(); }

    std::size_t CanRunMore() const override {
        return running_.size() < jobs_ ? jobs_ - running_.size() : 0;
    }

    bool StartCommand(ninja::Edge* edge) override {
        running_.emplace(edge, std::jthread([this, edge, command = edge->EvaluateCommand()] {
            const auto words = mcpp::run::rule_command(command);
            auto r = mcpp::run::execute(words.argv, {.env = options_.env, .cwd = dir_,
                                                     .should_stop = [this] { return stop_.load(); },
                                                     .one_string = words.one_string});
            Result result;
            result.edge = edge;
            result.status = static_cast<ninja::ExitStatus>(r.exit_code);
            result.output = std::move(r.output);
            {
                std::lock_guard hold(mutex_);
                ended_.push_back(std::move(result));
            }
            arrived_.notify_one();
        }));
        return true;
    }

    // False once the run is to end: ninja then removes what the commands it ends had begun to write.
    bool WaitForCommand(Result* result) override {
        std::unique_lock hold(mutex_);
        for (;;) {
            if (must_end()) {
                result->status = ninja::ExitInterrupted;
                return false;
            }
            if (!ended_.empty()) break;
            arrived_.wait_for(hold, std::chrono::milliseconds(100));
        }
        *result = std::move(ended_.front());
        ended_.pop_front();
        hold.unlock();
        running_.erase(result->edge);   // joins
        return true;
    }

    std::vector<ninja::Edge*> GetActiveEdges() override {
        return std::ranges::to<std::vector>(running_ | std::views::keys);
    }

    // A request that ends mcpp has asked each program to end, and ends the ones that do not (mcpp.run); else they are
    // ended here.
    void Abort() override {
        stop_ = !mcpp::run::ending();
        running_.clear();   // joins
        ended_.clear();
        stop_ = false;
    }

private:
    using Clock = std::chrono::steady_clock;

    bool must_end() {
        if (mcpp::run::ending()) return true;
        timedOut_ = (deadline_ && Clock::now() >= *deadline_) || (options_.should_stop && options_.should_stop());
        return timedOut_;
    }

    const Options&                       options_;
    std::string                          dir_;
    std::size_t                          jobs_;
    std::optional<Clock::time_point>     deadline_;
    std::map<ninja::Edge*, std::jthread> running_;
    std::mutex                           mutex_;
    std::condition_variable              arrived_;
    std::deque<Result>                   ended_;
    std::atomic<bool>                    stop_{false};
    bool&                                timedOut_;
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
        if (listener_.step) {
            auto text = edge->GetBinding("description");
            if (text.empty() || verbose_) text = edge->GetBinding("command");
            listener_.step({.finished = finished_, .total = total_, .endMs = end, .unstarted = total_ - started_, .text = text});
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

// As many commands at once as ninja's program takes where nobody states a number.
int usual_jobs() {
    const int processors = ninja::GetProcessorCount();
    return processors <= 1 ? 2 : processors == 2 ? 3 : processors + 2;
}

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
    config.parallelism = options.jobs > 0 ? options.jobs : usual_jobs();
    if (options.keep_going) config.failures_allowed = std::numeric_limits<int>::max();
    bool timedOut = false;
    const auto outcome = (*dir)->Build(options.goals, config, teller,
                                       std::make_unique<Commands>(options, graph.dir, config.parallelism, timedOut));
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
    if (options.jobs > 0) argv.push_back(std::format("-j{}", options.jobs));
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
    return graph.program.empty() ? run_carried(graph, options, listener) : run_program(graph, options, listener);
}

bool up_to_date(const Graph& graph, const std::vector<std::string>& goals) {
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
