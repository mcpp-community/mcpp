// mcpp.buildopt.registry — the register of what mcpp does beyond the standard
// build (SPEC-019).
//
// ONE TABLE. An entry states what it is, the seam of the pipeline it acts at,
// its level, whether it is on by default and what states otherwise. Nothing
// mcpp does to a build beyond the compiler's and ninja's own behaviour is
// outside this table; `mcpp explain` and the package's README list it.
//
// THE LEVEL DECIDES THE DEFAULT, NOT THE ENTRY:
//
//   Exact        the products are the bytes the standard build gives. On, and
//                it has no switch of its own: there is nothing to choose.
//   Conditional  the program is the same; something beside it may differ (the
//                lines an importer names). On, under the guards the entry
//                states, with a switch.
//   Shape        the graph or its processes take another shape; the products
//                are the same, the ways to fail are new. Off until it has run
//                on every host, with a switch.
//   Source       a source is built as other units than it is written as. With
//                a switch; on where the entry falls back to the source as
//                written whenever the units do not build.
//
// ONE STATEMENT TURNS ALL OF IT OFF: `MCPP_BUILDOPT=off` gives the standard
// build, which is how a product is compared with what any entry made of it.

export module mcpp.buildopt.registry;

import std;

export namespace mcpp::buildopt::registry {

enum class Level { Exact, Conditional, Shape, Source };
// Fetch: how dependencies reach the home. Run: how two commands share a
// configuration. Neither shapes a graph, so neither is part of its identity.
enum class Seam  { Source, Graph, Edge, Fetch, Run };

constexpr std::string_view to_string(Level l) {
    switch (l) {
        case Level::Exact:       return "exact";
        case Level::Conditional: return "conditional";
        case Level::Shape:       return "shape";
        case Level::Source:      return "source";
    }
    return "exact";
}
constexpr std::string_view to_string(Seam s) {
    switch (s) {
        case Seam::Source: return "source";
        case Seam::Graph:  return "graph";
        case Seam::Edge:   return "edge";
        case Seam::Fetch:  return "fetch";
        case Seam::Run:    return "run";
    }
    return "edge";
}

struct Entry {
    std::string_view id;
    std::string_view what;      // one sentence
    Seam             seam;
    Level            level;
    bool             byDefault;
    std::string_view key;       // the manifest key that states otherwise; empty: none
    std::string_view env;       // the same for one invocation
    std::string_view values;    // the key's values, the default first
    // The value that checks the entry: stated for one invocation, it turns this
    // entry off and no other, so a failure that is the entry's goes with it.
    // Empty: the entry has no value of its own to check with, and
    // `MCPP_BUILDOPT=off` is the one statement (the failure advice reads it).
    std::string_view check;
    // The same on a compiler where `check` is not available: GCC cannot build a
    // private module fragment as written, so the check there is the rule before
    // the entry's narrowing (`conservative`). Empty: `check` holds everywhere.
    std::string_view checkGcc;
};

inline constexpr std::string_view kKeepBmi         = "keep-bmi";
inline constexpr std::string_view kKeepObject      = "keep-object";
inline constexpr std::string_view kGcmStamps       = "gcm-stamps";
inline constexpr std::string_view kGcmLocations    = "gcm-locations";
inline constexpr std::string_view kScanPass        = "scan-pass";
inline constexpr std::string_view kSplitSchedule   = "split-schedule";
inline constexpr std::string_view kPrivateFragment = "private-fragment";
inline constexpr std::string_view kBatchFetch      = "batch-fetch";
inline constexpr std::string_view kPlanLocks       = "plan-locks";

inline constexpr std::array<Entry, 9> kEntries{{
    {kKeepBmi, "a BMI compiled to the bytes it had is kept, and its importers are not compiled",
     Seam::Edge, Level::Exact, true, {}, {}, {}},
    {kKeepObject, "an object compiled to the bytes it had is kept, and nothing is archived or linked for it",
     Seam::Edge, Level::Exact, true, {}, {}, {}},
    {kGcmStamps, "the two wall-clock stamps of a GCC BMI are not a difference",
     Seam::Edge, Level::Exact, true, {}, {}, {}},
    {kGcmLocations, "a GCC BMI whose line maps alone moved is kept; its importers name the earlier lines",
     Seam::Edge, Level::Conditional, true, "[profile.<name>] bmi_cutoff", "MCPP_BMI_CUTOFF",
     "ignore-locations | exact", "exact"},
    {kScanPass, "the scans of a graph run as a pass of their own before its compiles",
     Seam::Graph, Level::Exact, true, {}, {}, {}},
    {kSplitSchedule, "importers start when a BMI exists, not when its compiler exits (two-phase, detached code generation)",
     Seam::Graph, Level::Shape, false, "[build] bmi_schedule", "MCPP_BMI_SCHEDULE", "auto | on | off"},
    {kPrivateFragment, "a private module fragment is built as a unit of its own, so an edit of it reaches no importer",
     Seam::Source, Level::Source, true, "[build] private_fragment", "MCPP_PRIVATE_FRAGMENT",
     "unit | conservative | as-written", "as-written", "conservative"},
    // Design 2026-11-27 §3.11.2, point 9: the payloads are the same, fetched
    // in fewer starts of the provider and connections.
    {kBatchFetch, "the dependencies one step of the walk knows are fetched by one call of the provider per environment",
     Seam::Fetch, Level::Conditional, true, "[build] batch_fetch", "MCPP_BATCH_FETCH", "waves | each", "each"},
    // Design 2026-11-27 §3.7.1: a plan's lock is its selection's and the
    // configuration's is shared, so commands that select different members
    // build at once. It ran on every host before its default (SPEC-019 §2 item 2).
    {kPlanLocks, "commands that select different members of a configuration build at once; a unit is protected by its publication",
     Seam::Run, Level::Shape, true, "[build] plan_locks", "MCPP_PLAN_LOCKS", "selection | configuration", "configuration"},
}};

constexpr const Entry* find(std::string_view id) {
    for (auto const& e : kEntries)
        if (e.id == id) return &e;
    return nullptr;
}

// The statement that turns every entry off for one invocation.
inline constexpr std::string_view kStandardEnv = "MCPP_BUILDOPT";

// Whether this invocation asks for the standard build (`MCPP_BUILDOPT=off`).
// The one impure function here: the statement is read in one place.
bool standard_only();

// What this invocation states of the entries that are decided when the graph
// is written: a source built as other units, a graph of another shape, and the
// standard build. Empty when it states none. A graph names it (`request_tag`),
// so one written under a statement is not replayed without it. An edge entry
// acts at run time and is read there.
std::string stated_shape();

// The table as `mcpp explain` and the README print it: one row an entry.
std::string table();

// Whether an entry with a switch of two values is on: `MCPP_BUILDOPT=off`, or
// its environment variable, or `stated` (its manifest key) naming the entry's
// `check` value turns it off; any other value keeps the default. `onInvalid`
// hears a value the entry does not have.
bool on(std::string_view id, std::string_view stated,
        const std::function<void(std::string_view)>& onInvalid = {});

} // namespace mcpp::buildopt::registry

module :private;

import mcpp.invocation;

namespace mcpp::buildopt::registry {

bool standard_only() {
    const auto stated = mcpp::invocation::get(kStandardEnv);
    return stated && *stated == "off";
}

bool on(std::string_view id, std::string_view stated,
        const std::function<void(std::string_view)>& onInvalid) {
    const Entry* e = find(id);
    if (!e) return false;
    if (standard_only()) return false;
    std::string v(stated);
    if (auto env = mcpp::invocation::get(e->env)) v = *env;
    if (v.empty()) return e->byDefault;
    if (v == e->check) return false;
    if (v == e->values.substr(0, e->values.find(' '))) return true;
    if (onInvalid) onInvalid(v);
    return e->byDefault;
}

std::string stated_shape() {
    std::string shape;
    for (auto const& e : kEntries)
        if ((e.seam == Seam::Source || e.seam == Seam::Graph) && !e.env.empty())
            if (auto v = mcpp::invocation::get(e.env)) shape += std::format("{}={};", e.env, *v);
    if (auto v = mcpp::invocation::get(kStandardEnv)) shape += std::format("{}={};", kStandardEnv, *v);
    return shape;
}

std::string table() {
    std::string out = "| Entry | Seam | Level | Default | Stated otherwise by | What |\n|---|---|---|---|---|---|\n";
    for (auto const& e : kEntries) {
        std::string by;
        if (!e.key.empty()) by = std::format("`{}`, `{}` (`{}`)", e.key, e.env, e.values);
        else by = std::format("`{}=off` alone", kStandardEnv);
        out += std::format("| `{}` | {} | {} | {} | {} | {} |\n", e.id, to_string(e.seam), to_string(e.level),
                           e.byDefault ? "on" : "off", by, e.what);
    }
    return out;
}

} // namespace mcpp::buildopt::registry
