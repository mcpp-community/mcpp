// mcpp.wire — the machine-readable output contract, in one place.
//
// Every JSON that leaves mcpp for a program rather than a person goes through
// here. That is the whole point: `xlings interface` declares 20 capabilities
// whose `outputSchema` is, for all 20, only `{"exitCode": integer}` — a schema
// that says nothing while looking like a contract. A client reads
// `schemaVersion` and assumes there is one. So this module owns the envelope
// AND the rules that keep it honest.
//
// Design: .agents/docs/2026-08-08-machine-readable-output-protocol-design.md
//
// ── Two decisions worth knowing before reading the code ────────────────────
//
// 1. THE ENVELOPE IS SELF-IDENTIFYING, and clients are told to detect it by
//    PARSING, never by exit code.
//
//    `mcpp --protocol-version` cannot solve the bootstrap problem it looks
//    like it solves: on every mcpp that predates it, that command IS the
//    "spawn something that might fail" case, and its failure is
//    indistinguishable from success by channel. Measured, before the fix in
//    this same series: it printed `Error: unknown option` to STDOUT with rc=1
//    and an empty stderr. Changing the spelling to `--json` changes nothing —
//    both hit the same unknown-option path.
//
//    So the only rule that works against versions that predate the protocol
//    is positive detection: read stdout, try to parse it, and require
//    `schemaVersion` + `kind` to be there. `--protocol-version` remains
//    useful on versions that have it (one fewer spawn), but it is an
//    optimisation, not the foundation.
//
// 2. EFFECTS, NOT A `destructive` BOOLEAN.
//
//    A boolean cannot separate "creates mcpp's own home on first run" from
//    "executes code out of the workspace", and an IDE's untrusted-workspace
//    gate cares only about the second. Measured on a fresh MCPP_HOME:
//    `xpkg parse --json` and `cache list --json` create NOTHING, while
//    `self env` creates six entries — so the field does carry information,
//    but only if the effect is NAMED. `init-mcpp-home` is something a client
//    can reasonably ignore; `exec-build-script` is not.
//
//    Effects are also reported in `--protocol-version` as a static table,
//    because a gate has to decide BEFORE running — by the time an envelope
//    arrives, whatever it describes has already happened.
export module mcpp.wire;

import std;
import nlohmann.json;

export namespace mcpp::wire {

// The envelope's own version. Bumped only when the envelope SHAPE changes —
// never for a change inside one command's `data`, which carries its own
// version in `kinds` below. A single global number would couple unrelated
// kinds: a field added to `mcpp.env` would push the version a client reads
// for `mcpp.xpkg`, and the client could not tell which one actually moved.
inline constexpr int kEnvelopeVersion = 1;

// Each kind's `data` version, and the list of kinds this build knows.
//
// Reported by `--protocol-version` so a client can ask "do you speak
// mcpp.env, and at what version" without spawning the command and guessing
// from what comes back.
struct KindVersion { std::string_view kind; int version; };

inline constexpr std::array<KindVersion, 20> kKinds{{
    {"mcpp.env",             1},
    // `mcpp self config --format json`: mcpp's keys of the home and the
    // provider they choose, as mcpp resolved them (docs/50 §8).
    {"mcpp.config",          1},
    {"mcpp.xpkg",            1},
    {"mcpp.cache",           1},
    // `mcpp cache stats --format json` (mcpp#1153): the entries by kind, what they
    // hold and occupy, and the limits of `[cache]`.
    {"mcpp.cache.stats",     1},
    // `mcpp why toolchain --format json`: what a build for one (target,
    // toolchain) pair WOULD resolve to, without building it — the five layers,
    // the driver, the triple, the C-library model, and either `ok` or a refusal
    // whose `reason` is a token from mcpp.build.refusal.
    {"mcpp.why.toolchain",   1},
    // `mcpp why sources|tool|payload --format json` (mcpp#755): the decision
    // record of a prepare -- where the toolchain, each payload and each plugin
    // tool came from, its class and origin -- filtered to the topic.
    {"mcpp.why.sources",     1},
    // `mcpp why build-programs --format json` (mcpp#797): the build programs'
    // graphs of the project, each program's member, libraries, identity and
    // binary.
    {"mcpp.why.build-programs", 1},
    // `mcpp why compat --format json` (mcpp#797): every use of a deprecated
    // reading, with its row of the deprecation registry.
    {"mcpp.why.compat",      1},
    // `mcpp why features --format json` (mcpp#992): each package of the
    // resolved graph, the features it declares and those the build activates.
    {"mcpp.why.features",    1},
    // `mcpp toolchain list --format json`: which toolchains are installed and
    // which target rows this host serves, with their status.
    {"mcpp.toolchain.list",  1},
    // `mcpp emit build-database --format json`: the plan as an S1 build
    // database (`data.database`), the inputs whose change changes it
    // (`data.watch`) and their digest (`data.inputs-fingerprint`). Written
    // into nothing; see docs/specs/build-database.md.
    {"mcpp.build-database",  1},
    // `mcpp pack --message-format json`: what the pack produced -- each
    // artifact with its absolute path, whether it is a file or a directory,
    // the format and the triples of its legs -- and the staged tree it was
    // made from (`data.stage`). `--format` names the package format on that
    // command, hence the `test`-style spelling (docs/50 §3).
    {"mcpp.pack",            1},
    // `mcpp build --message-format json` (design 2026-10-26 §5.1): the result
    // record of the build (`data`), after the NDJSON `mcpp.event` lines.
    {"mcpp.build",           1},
    // `mcpp run --print-launch --format json` (§5.3): how `mcpp run` would
    // start the program -- argv, the environment it injects, cwd, the runner.
    {"mcpp.launch",          1},
    // `mcpp search --format json` and `mcpp index list --format json` (§5.6).
    {"mcpp.search",          1},
    {"mcpp.index",           1},
    // `mcpp pack --list-formats --format json` (§5.6).
    {"mcpp.pack.formats",    1},
    // A usage error under `--message-format json` or `--format json`
    // (design 2026-11-27 §3.9.2): no `data` of a command, the command the
    // words reached (`data.command`) and one diagnostic, `MCPP_USAGE_*`, whose
    // `suggestions` are the declared names closest to an unknown one.
    {"mcpp.usage",           1},
    // `mcpp self update --format json` (design 2026-12-18 §5.15): the channel, the xlings it ran,
    // the command and its status, or the refusal's reason.
    {"mcpp.self.update",     1},
}};

// What running a command does, beyond writing to stdout.
//
// Named rather than boolean. The scope is deliberately part of the name:
// `write-project` and `init-mcpp-home` are both "writes files", and only one
// of them is a reason for an IDE to refuse.
enum class Effect {
    InitMcppHome,     // creates $MCPP_HOME on first use. Outside the project.
    ReadProject,      // reads the manifest / sources
    WriteProject,     // writes into the project tree (target/, CDB, …)
    WriteGlobalCache, // writes the shared build cache
    Network,          // may fetch
    ExecBuildScript,  // runs code FROM THE WORKSPACE (build.mcpp). The one an
                      // untrusted-workspace gate exists for.
};

constexpr std::string_view effect_name(Effect e) {
    switch (e) {
        case Effect::InitMcppHome:     return "init-mcpp-home";
        case Effect::ReadProject:      return "read-project";
        case Effect::WriteProject:     return "write-project";
        case Effect::WriteGlobalCache: return "write-global-cache";
        case Effect::Network:          return "network";
        case Effect::ExecBuildScript:  return "exec-build-script";
    }
    return "unknown";
}

// ── Diagnostics ────────────────────────────────────────────────────────────
//
// A position is 1-based, matching every compiler and every editor. `column`
// counts UTF-8 bytes, not code points: it is what a client needs to index the
// same file mcpp read.
struct Position { int line = 0; int column = 0; };
struct Range    { Position start; Position end; };

enum class Severity { Error, Warning, Note };

constexpr std::string_view severity_name(Severity s) {
    switch (s) {
        case Severity::Error:   return "error";
        case Severity::Warning: return "warning";
        case Severity::Note:    return "note";
    }
    return "note";
}

// `code` is required, and deliberately so. `MCPP_IDE_CONFIGURE_FAILED` --
// one code covering every failure, with the docs forbidding clients from
// parsing the human message -- is structured in name only. A new failure
// branch either gets its own code, or is declared indivisible on purpose.
struct Diagnostic {
    std::string code;
    Severity    severity = Severity::Error;
    std::string message;
    std::string path;                    // optional
    std::optional<Range> range;          // optional
    // false: the terminal was not shown it (a `once` notice already said to this project, a note
    // under --quiet). Written only when false, so an envelope that has none is unchanged.
    bool        shown = true;
    // The declared names closest to an unknown one, closest first (a usage
    // error, `mcpp.usage`). Written only when there are any.
    std::vector<std::string> suggestions;
};

// ── The envelope ───────────────────────────────────────────────────────────

struct Envelope {
    std::string_view kind;
    std::vector<Effect> effects;
    // A null `data` is omitted from the envelope. That is how a command whose
    // failure leaves nothing to describe says so: its envelope carries only
    // diagnostics (docs/50 §2).
    nlohmann::json data = nlohmann::json::object();
    std::vector<Diagnostic> diagnostics;
};

int kind_version(std::string_view kind);

// The source location a message begins with: `<path>:<line>:<col>: `,
// `<path>:<line>: ` or `<path>: error: ` -- the form every located message of
// mcpp's is written in (a manifest's rejections, a compiler's lines). A
// Windows drive letter's colon belongs to the path.
struct Located { std::string path; int line = 0; int column = 0; };
std::optional<Located> message_location(std::string_view msg);

// A diagnostic without a range whose message begins with a location carries
// that location as `path` and `range` (docs/50 §2): a caller that already
// named the file keeps its spelling of it, and gains the line.
nlohmann::json to_json(const Diagnostic& in);

// THE FEATURES A CLIENT GATES ON (docs/50 §4, design 2026-10-30 part 2 §4.3).
// `kinds` say which schemas the output follows and `commands` which commands
// exist and what they do; a feature is a meaning inside commands that already
// exist, which a client turns something on or off by. A name is added when a
// client gates on it, is never renamed and never removed; docs/50 names the
// release that added it and the client that reads it.
inline constexpr std::array<std::string_view, 17> kFeatures{{
    "target-sets",       // SPEC-015 §1: `--target openkal` is the set's legs (an IDE's target picker)
    "pkg-format-list",   // SPEC-014 §5.4: `--pkg-format tar,okb` writes each container (an IDE's pack form)
    "test-launch",       // docs/50 §6: `mcpp test <name> --print-launch` (an IDE debugging a test)
    "launch-stream",     // docs/50 §6: `mcpp run --print-launch --message-format json` (an IDE's Run)
    "test-protocol",     // docs/08 "Cases": a test program's cases, listed, selected and reported (an IDE's test tree)
    "test-parts",        // docs/50 §8: a program run as parts names them (`parts`, `part_of`; an IDE's test tree)
    "test-case-stream",  // docs/50 §8: `case` records as cases begin and end (an IDE's live results)
    "test-metrics",      // docs/50 §8, mtest P6/P12: metrics, bounds, kind, tags, usage (an IDE's metrics and trends)
    "test-launch-records", // SPEC-017 B5: `--no-run` records carry each program's `launch` (a test session)
    "test-frameworks",   // SPEC-017 B6: `--guide` names each framework's capabilities and session (an IDE's choice of runner)
    "test-checks",       // SPEC-017 O3: a failure's `source` and `fatal`, a case's `checks` (an IDE's check list)
    "test-output",       // SPEC-017 O8: a case's own output, `output` (an IDE's case output)
    "test-steps",        // SPEC-017 P5.6, B4: a case's steps and the surface it used, the run's builds (a run's report)
    "test-budget",       // SPEC-017 O11: the run states a budget its programs' compilers take slots of (mtest run)
    "test-jitter",       // SPEC-017 O12: the jitter a run is told to inject (the jitter workflow)
    "test-fixtures",     // SPEC-017 O6: run fixtures served for the cases that use them (a framework's shared home)
    "package-features",  // docs/50: a package's features in `mcpp search` and `mcpp why features` (an IDE's completion)
}};

// The same list as JSON: `--protocol-version` and every envelope's `mcpp` field
// carry it, so a client's one `self env` learns the version and the features
// together (design 2026-10-30 part 2 §4.3).
nlohmann::json features_json();

nlohmann::json to_json(const Envelope& e);

// THE TEXT OF A DOCUMENT THAT CARRIES WHAT A PROGRAM WROTE (design 2026-11-19
// §20 T3). JSON is UTF-8 (RFC 8259 §8.1), and no program's bytes may end mcpp
// with an internal error, as a compiler's GBK diagnostic did when it reached
// `result.json` (mcpp#970): a sequence that is not UTF-8 is written as U+FFFD.
// A program's text is decoded where mcpp reads it (T2), so what this replaces
// is a byte a program wrote as UTF-8 and was not -- a GCC diagnostic quoting a
// Latin-1 source line; the terminal and the logs keep it as written.
template <class Json>
inline std::string text(const Json& document, int indent = -1) {
    return document.dump(indent, ' ', false, Json::error_handler_t::replace);
}

// Serialise and write to stdout. Two spaces, trailing newline: a client reads
// it with a JSON parser either way, and a person reading a bug report should
// not have to reformat it first.
void emit(const Envelope& e);

// ── Negotiation ────────────────────────────────────────────────────────────
//
// `mcpp --protocol-version`. Answers three things a client would otherwise
// have to discover by spawning commands and interpreting failures: which
// envelope versions, which kinds at which versions, and what each command
// does before it prints anything.
// The caller supplies the table. This module deliberately does NOT know which
// commands exist: the effects of `self env` are a fact about `self env`, and
// belong next to where it is declared. Keeping the list here would mean adding
// a command in one file and remembering to describe it in another.
struct CommandEffects { std::string_view command; std::vector<Effect> effects; };

nlohmann::json protocol_document(
        const std::vector<CommandEffects>& commands);

// ── Output format selection ────────────────────────────────────────────────
//
// One spelling in the core (`--format <value>`), with `--json` accepted for
// ever at the entry points. Same shape as `toolchain/compat.cppm`: the only
// place that knows the old spelling is the boundary, and no deprecation
// warning is ever printed — clients already parse this output, and a warning
// would land in the middle of it.
//
// IMPORTANT, and the reason `--json` is not merely an alias: the two are not
// the same OUTPUT. `cache list --json` has shipped with `{root, entries}` at
// the top level and this repository's own e2e asserts those keys. Wrapping
// that in an envelope is a breaking change. So `--json` keeps the legacy
// payload for ever, and `--format json` is the enveloped one. Spelling
// compatibility is not payload compatibility, and treating them as the same
// thing is how a published contract gets broken quietly.
enum class Format { Human, LegacyJson, Json };

// Unknown values are NOT decided here — the caller reports them, because only
// the caller knows the command name for the message. See `unsupported_format`.
std::optional<Format> parse_format(std::string_view v);

// The message for an unsupported `--format`. Goes to stderr with exit 2 (the
// caller does that): a request that does not yet know what it will be given
// must not write into the channel the protocol owns, and a client that finds
// no JSON on stdout has its answer.
std::string unsupported_format(std::string_view got);

} // namespace mcpp::wire

module :private;

import mcpp.version;
import mcpp.effects;
import mcpp.ui;   // an envelope leaves through the one writer of a whole result

namespace mcpp::wire {

int kind_version(std::string_view kind) {
    for (auto const& k : kKinds) if (k.kind == kind) return k.version;
    return 0;
}

std::optional<Located> message_location(std::string_view msg) {
    auto number = [](std::string_view s, int& v) {
        return !s.empty() && std::from_chars(s.data(), s.data() + s.size(), v).ec == std::errc{}
            && v > 0;
    };
    const auto end = msg.find(": ");
    if (end == std::string_view::npos || end == 0) return std::nullopt;
    auto loc = msg.substr(0, end);
    if (loc.find(' ') != std::string_view::npos && loc.find('/') == std::string_view::npos
        && loc.find('\\') == std::string_view::npos)
        return std::nullopt;
    Located l;
    int a = 0, b = 0;
    auto c2 = loc.rfind(':');
    if (c2 != std::string_view::npos && c2 > 1 && number(loc.substr(c2 + 1), a)) {
        auto head = loc.substr(0, c2);
        auto c1 = head.rfind(':');
        if (c1 != std::string_view::npos && c1 > 1 && number(head.substr(c1 + 1), b)) {
            l.path = std::string(head.substr(0, c1)); l.line = b; l.column = a;
        } else {
            l.path = std::string(head); l.line = a;
        }
        return l;
    }
    if (msg.substr(end + 2).starts_with("error: ") || msg.substr(end + 2).starts_with("warning: ")) {
        l.path = std::string(loc);
        return l;
    }
    return std::nullopt;
}

nlohmann::json to_json(const Diagnostic& in) {
    Diagnostic d = in;
    if (!d.range) {
        if (auto l = message_location(d.message);
            l && (d.path.empty() || std::filesystem::path(l->path).filename()
                                        == std::filesystem::path(d.path).filename())) {
            if (d.path.empty()) d.path = l->path;
            if (l->line > 0) {
                const int col = std::max(l->column, 1);
                d.range = Range{{l->line, col}, {l->line, col}};
            }
        }
    }
    nlohmann::json j{
        {"code",     d.code},
        {"severity", std::string(severity_name(d.severity))},
        {"source",   "mcpp"},
        {"message",  d.message},
    };
    if (!d.path.empty()) j["path"] = d.path;
    if (!d.shown) j["shown"] = false;
    if (!d.suggestions.empty()) j["suggestions"] = d.suggestions;
    if (d.range) {
        j["range"] = {
            {"start", {{"line", d.range->start.line}, {"column", d.range->start.column}}},
            {"end",   {{"line", d.range->end.line},   {"column", d.range->end.column}}},
        };
    }
    return j;
}

nlohmann::json features_json() {
    nlohmann::json f = nlohmann::json::array();
    for (auto n : kFeatures) f.push_back(std::string(n));
    return f;
}

nlohmann::json to_json(const Envelope& e) {
    nlohmann::json effects = nlohmann::json::array();
    for (auto f : e.effects) effects.push_back(std::string(effect_name(f)));
    // `effects` states what running the command did (docs/50 section 2). Network
    // access is observed where it happens rather than declared by each command,
    // so every enveloped command reports it the same way.
    if (mcpp::effects::network_accessed()
        && std::ranges::find(e.effects, Effect::Network) == e.effects.end())
        effects.push_back(std::string(effect_name(Effect::Network)));

    nlohmann::json diags = nlohmann::json::array();
    for (auto const& d : e.diagnostics) diags.push_back(to_json(d));

    nlohmann::json out{
        {"schemaVersion", kEnvelopeVersion},
        {"kind",          std::string(e.kind)},
        {"kindVersion",   kind_version(e.kind)},
        {"effects",       std::move(effects)},
        {"mcpp", {
            {"version", std::string(mcpp::MCPP_VERSION)},
            {"protocol", {{"min", kEnvelopeVersion}, {"max", kEnvelopeVersion}}},
            {"features", features_json()},
        }},
    };
    if (!e.data.is_null()) out["data"] = e.data;
    out["diagnostics"] = std::move(diags);
    return out;
}

void emit(const Envelope& e) {
    mcpp::ui::document(text(to_json(e), 2) + "\n");
}

nlohmann::json protocol_document(
        const std::vector<CommandEffects>& commands) {
    nlohmann::json kinds = nlohmann::json::object();
    for (auto const& k : kKinds) kinds[std::string(k.kind)] = k.version;

    nlohmann::json cmds = nlohmann::json::object();
    for (auto const& c : commands) {
        nlohmann::json fx = nlohmann::json::array();
        for (auto f : c.effects) fx.push_back(std::string(effect_name(f)));
        cmds[std::string(c.command)] = nlohmann::json{{"effects", std::move(fx)}};
    }

    return nlohmann::json{
        {"schemaVersion", kEnvelopeVersion},
        {"kind",          "mcpp.protocol"},
        {"mcpp",          {{"version", std::string(mcpp::MCPP_VERSION)}}},
        {"envelope",      {{"min", kEnvelopeVersion}, {"max", kEnvelopeVersion}}},
        {"kinds",         std::move(kinds)},
        {"commands",      std::move(cmds)},
        {"features",      features_json()},
    };
}

std::optional<Format> parse_format(std::string_view v) {
    if (v == "json") return Format::Json;
    return std::nullopt;
}

std::string unsupported_format(std::string_view got) {
    return std::format("unsupported --format '{}'; expected: json", got);
}

} // namespace mcpp::wire

