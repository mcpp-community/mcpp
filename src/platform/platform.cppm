// mcpp.platform -- the engine's half of platforms (SPEC-013; design
// 2026-10-28-platforms-design.md §3-§9).
//
// The engine holds no knowledge of any one platform. It provides the
// mechanism: which platform a graph uses (selection), what the platform's
// statement is once every tier has spoken (merge), the flags it contributes to
// a target (evaluation of its cfg tables), how an artifact is named and sealed
// (patterns and argv templates), and how all of it is reported. The data comes
// from a platform package's `[platform]` section (mcpp.manifest.platform) and
// from the tables that override it; the prepare phases apply the result to the
// graph, the toolchain, the flags, the link, the runner and the pack.
//
// Everything here is a pure function of its arguments, and the unit tests
// state the rules as tables (tests/unit/test_platform_*.cpp). Whether a
// `[target.<selector>]` applies is asked of the caller (`Matches`), which
// holds the one evaluator of selectors (mcpp.build.prepare_inputs), so this
// module depends on the data model alone. (Importing prepare_inputs here also
// made GCC 16.1 crash importing mcpp.cli, mcpp#848.)

export module mcpp.platform;

import std;
import mcpp.manifest;
import mcpp.toolchain.triple;
import mcpp.toolchain.target_schema;
import mcpp.toolchain.target_select; // host_pair
import mcpp.toolchain.platform;

export namespace mcpp::platform {

// Whether a selector (`cfg(...)`, a triple, an alias) applies to the target
// of this graph.
using Matches = std::function<bool(std::string_view selector)>;

// ── Selection (§5.1, §6.1) ──────────────────────────────────────────────────

// Which platform one graph uses. `none` is the engine's own conventions for
// the target (a host target's, or nothing at all).
struct Selection {
    mcpp::manifest::platform::PackageRef ref;
    mcpp::manifest::platform::Origin     origin;
    bool           none = true;
    // A built-in provider chosen by name (`builtin:<name>`, SPEC-016 §4): no
    // platform package, and the selection takes that provider alone.
    std::string    builtin;
    // A host triple selected the platform: only its `[platform.hosted]` part
    // applies (§5.4).
    bool           hosted = false;
};

// The value a flag or an environment variable gives: `none`, a package
// reference `<name>@<version>`, or a directory (`path:<dir>`, or anything
// spelled as a path), relative to where mcpp was started.
std::expected<Selection, std::string> parse_choice(std::string_view value, mcpp::manifest::platform::Origin origin);

// The tables of `tables` whose selector the context meets, least specific
// first (SPEC-004 §3.1.1), so that applying them in order lets the most
// specific one decide.
std::vector<const mcpp::manifest::platform::Override*> matching(std::span<const mcpp::manifest::platform::Override> tables,
                                          const Matches& matches);

// Everything a selection reads, in precedence order.
struct ChoiceInputs {
    std::string_view              flag;      // MCPP_PLATFORM (`--platform`)
    std::string_view              env;       // MCPP_TARGET_<TRIPLE>_PLATFORM
    std::string                   envKey;
    std::span<const mcpp::manifest::platform::Override> project;   // the plan root's tables, the workspace layer's first
    std::span<const mcpp::manifest::platform::Override> config;    // config.toml's
    std::string_view              column;    // the target table's platform column
    bool                          columnFromIndex = false;   // the column's answer is the index's
    std::string                   flagKey = "--platform";   // or MCPP_PLATFORM, from the environment
};

// The target graph's platform: the flag, the environment, the project, this
// machine's configuration, the target table, in that order; the first to
// answer decides.
std::expected<Selection, std::string> select_target(const ChoiceInputs& in, const Matches& matches);

// The host graph's platform: `--host-platform` / MCPP_HOST_PLATFORM, the
// project's `[host]`, config.toml's `[host]`; otherwise the host conventions.
std::expected<Selection, std::string> select_host(std::string_view flagOrEnv, bool fromFlag,
                                                  const mcpp::manifest::platform::Override& project,
                                                  const mcpp::manifest::platform::Override& config);

// ── Merge (§4.5) ────────────────────────────────────────────────────────────

// `over` replaces `base` field by field, with two exceptions: flag lists
// concatenate (the platform's first, so a convention cannot be removed, only
// added to), and `link.inputs` and `link.seal` are replaced whole (they are
// one sequence each). Maps (`layers`, `tools`, `runners`, `versions`) are
// merged key by key.
void merge(mcpp::manifest::platform::Statement& base, const mcpp::manifest::platform::Statement& over);

// The part of a platform that applies when a host triple selects it: its
// `[platform.hosted]` toolchain and layers, and nothing else (§5.4).
mcpp::manifest::platform::Statement hosted_view(const mcpp::manifest::platform::Statement& platform);
// The statement that applies to `identity` (SPEC-016 §3): the platform's, with the
// fields of the `[[platform.provider]]` that serves it in place of the platform's
// own (its toolchain, layers and link), or the hosted view when that provider is
// hosted. The platform's own statement when no provider of it names the identity,
// without the tools only another row's provider names.
mcpp::manifest::platform::Statement provider_view(const mcpp::manifest::platform::Statement& platform,
                                                  std::string_view identity);
// The statement a build of `identity` reads, `hosted` as serves() answered: the
// hosted view where the platform hosts the identity and no provider names it,
// the provider view otherwise (a row of the platform's own conventions included).
mcpp::manifest::platform::Statement view_of(const mcpp::manifest::platform::Statement& platform,
                                            std::string_view identity, bool hosted);
// The program `interface` names is no tool of the statement, unless the link, the seal
// or a runner names it as well.
void drop_interface_program(mcpp::manifest::platform::Statement& statement);
// How the program of a `[platform.tools]` entry is had on a host (SPEC-013 §4.3): found by its name, built from its
// package, or taken from its published payload, which a host that starts images itself does and builds none.
enum class ToolRoute { found, built, published, absent };
ToolRoute tool_route(const mcpp::manifest::platform::PackageRef& ref, const mcpp::toolchain::triple::Triple& host);
// The `[[platform.provider]]` of a platform that serves `identity`; null when none.
const mcpp::manifest::platform::ProviderSpec* provider_of(const mcpp::manifest::platform::Statement& platform,
                                                          std::string_view identity);

// Whether the platform serves the triple, or refuses with the reason. A host
// triple is served by a platform with a `[platform.hosted]` table.
std::expected<bool /*hosted*/, std::string>
serves(const mcpp::manifest::platform::Statement& platform, std::string_view package,
       const mcpp::toolchain::triple::Triple& t);

// The four flag lists the platform gives every unit of a target: the
// unconditional ones, then each cfg table the context meets, in file order.
struct TargetFlags {
    std::vector<std::string> cflags, cxxflags, asmflags, ldflags;
};
TargetFlags evaluate_flags(const mcpp::manifest::platform::Statement& s, const Matches& matches);

// ── Artifacts (§4, §4.6) ────────────────────────────────────────────────────

// `"lib{name}.okso"` -> {"lib", ".okso"}. A pattern names `{name}` exactly once.
std::expected<std::pair<std::string, std::string>, std::string>
split_name_pattern(std::string_view pattern);

// One seal step for one artifact: `{}` is the artifact; an argument `{needed}`
// stands for the shared artifacts it needs, one argument each, and when the
// argument before it is an option that takes a value (`--with`: no `=`, no
// `{}`), that option is repeated before each of them (both are left out when
// it needs none).
std::vector<std::string> expand_step(const std::vector<std::string>& step,
                                     std::string_view artifact,
                                     std::span<const std::string> needed);

// ── The run (§10) ───────────────────────────────────────────────────────────

// Where the runner's program comes from when `mcpp run` and `mcpp test` start
// an artifact of `targetArch` on a machine of `hostArch`. A `same-arch` runner
// runs the artifact on a machine of its architecture: here when the two
// agree; on the execution host (`run_under`) otherwise, whose architecture is
// the artifact's, so the program is that architecture's; refused when no
// execution host is named. A machine the execution table states executes the
// artifact's architecture (`[[platform.executes]]`) is that execution host
// itself: the program is that architecture's, started here (design
// 2026-11-15 N23). `--no-runner` states the triple is native here.
// Every other runner reaches the artifact from this machine.
enum class RunnerReach { Here, TargetArchitecture, Refused };
RunnerReach runner_reach(const mcpp::manifest::platform::Runner& runner, std::string_view targetArch,
                         std::string_view hostArch, bool executionHostNamed, bool noRunner);

// ── What the build uses (§9) ────────────────────────────────────────────────

// The platform of one graph after every tier has spoken: what the flags, the
// link, the runner, the pack and the report read.
struct Resolved {
    bool                  active = false;   // a platform package is in use
    Selection             selection;
    std::string           package;          // "mcpplibs.openkal-platform"
    std::string           version;          // "0.17.1"
    std::filesystem::path root;             // its directory
    mcpp::manifest::platform::Statement         fields;           // merged
    TargetFlags           flags;            // evaluated for the target
    // Per layer the platform names: who provides it in this build, and
    // whether that is the platform's package or one the graph already had.
    struct Layer { std::string provider; mcpp::manifest::platform::Tier tier = mcpp::manifest::platform::Tier::Platform; };
    std::map<std::string, Layer> layers;
    // Per tool: the program the build runs.
    std::map<std::string, std::string> tools;

    // The platform's part of a configuration's identity: name, version and
    // source, so that another platform is another build directory (§8.3).
    std::string identity() const;
    // `openkal-platform 0.17.1`
    std::string display() const;
};

// The `source` column of the report and of JSON: `built-in`, `platform`,
// `config.toml`, `mcpp.toml`, `env`, `flag`, `graph`, `build-program`.
std::string origin_text(const mcpp::manifest::platform::Origin& o);

// THE DEFAULT IS A RELEASE, AND A NEWER ONE IS THE PROJECT'S CHOICE (design
// 2026-11-07 §4.10). The tip a failed build prints when the platform is the
// target table's default (`origin` is built-in) and the index holds a newer
// release: the release used, this mcpp's, the newer one and the line to write.
// None for a platform the project, the configuration or the command line chose,
// or when nothing newer is known.
std::optional<std::string> newer_release_tip(const mcpp::manifest::platform::Origin& origin,
                                             std::string_view name, std::string_view used,
                                             std::string_view newer, std::string_view mcppVersion);

// The lines `Platform …` and its fields, as the target report prints them.
std::vector<std::pair<std::string, std::string>> report_rows(const Resolved& r);

// The JSON object of the `plan` event's `platform` / `hostPlatform`.
std::string to_json(const Resolved& r);

} // namespace mcpp::platform

module :private;

import mcpp.toolchain.target_rows;   // the execution relations (N23)
import mcpp.invocation;
import mcpp.libs.json_fields;      // q(): a string in the plan event's JSON

// ── implementation ──────────────────────────────────────────────────────────

namespace mcpp::platform {

namespace {

namespace mp = mcpp::manifest::platform;

bool names_a_path(std::string_view v) {
    if (v.empty() || v.starts_with("git+")) return false;   // a repository (SPEC-016 §8)
    if (v.starts_with("path:")) return true;
    if (v.starts_with("/") || v.starts_with("./") || v.starts_with("../") || v.starts_with("~")
        || v == "." || v == "..")
        return true;
    if (v.size() > 2 && v[1] == ':' && (v[2] == '\\' || v[2] == '/')) return true;   // C:\…
    return v.find('@') == std::string_view::npos
        && (v.find('/') != std::string_view::npos || v.find('\\') != std::string_view::npos);
}

void append(std::vector<std::string>& to, const std::vector<std::string>& from) {
    to.insert(to.end(), from.begin(), from.end());
}

std::string q(std::string_view s) { return "\"" + mcpp::libs::json_fields::escaped(s) + "\""; }

// An option that takes the next argument as its value (`--with`, `-L`): no
// `=` and no `{}` of its own.
bool is_bare_option(std::string_view a) {
    return a.starts_with("-") && a.find('=') == std::string_view::npos
        && a.find("{}") == std::string_view::npos;
}

std::string argv_text(const std::vector<std::string>& v) {
    std::string out;
    for (auto const& a : v) {
        if (!out.empty()) out += ' ';
        out += a.find(' ') == std::string::npos ? a : "\"" + a + "\"";
    }
    return out;
}

} // namespace

std::expected<Selection, std::string> parse_choice(std::string_view value, mp::Origin origin) {
    Selection s;
    s.origin = std::move(origin);
    if (value == "none") return s;
    if (value.starts_with("builtin:")) {
        s.builtin = std::string(value.substr(8));
        if (s.builtin.empty())
            return std::unexpected(std::format("{}: `builtin:` names no provider; write builtin:<name> "
                                               "(`mcpp why target` lists them)", s.origin.key));
        return s;
    }
    if (names_a_path(value)) {
        std::string dir(value.starts_with("path:") ? value.substr(5) : value);
        if (dir.starts_with("~"))
            if (auto h = mcpp::invocation::get("HOME"); h && !h->empty()) dir = *h + dir.substr(1);
        std::error_code ec;
        auto p = std::filesystem::absolute(std::filesystem::path(dir), ec).lexically_normal();
        s.ref.spec.path = p.generic_string();
        s.none = false;
        return s;
    }
    auto r = mp::parse_ref_text(value);
    if (!r) return std::unexpected(std::format("{}: {}", s.origin.key, r.error()));
    s.ref = std::move(*r);
    s.none = false;
    return s;
}

std::vector<const mp::Override*> matching(std::span<const mp::Override> tables,
                                          const Matches& matches) {
    std::vector<const mp::Override*> out;
    for (auto const& t : tables)
        if (matches(t.selector)) out.push_back(&t);
    std::ranges::stable_sort(out, [](const mp::Override* a, const mp::Override* b) {
        return mcpp::manifest::cfg::specificity(a->selector)
             < mcpp::manifest::cfg::specificity(b->selector);
    });
    return out;
}

std::expected<Selection, std::string> select_target(const ChoiceInputs& in, const Matches& matches) {
    if (!in.flag.empty())
        return parse_choice(in.flag, mp::Origin{mp::Tier::Flag, {}, 0, in.flagKey});
    if (!in.env.empty())
        return parse_choice(in.env, mp::Origin{mp::Tier::Env, {}, 0, in.envKey});
    for (auto span : {in.project, in.config}) {
        const mp::Override* chosen = nullptr;
        for (auto const* o : matching(span, matches))
            if (o->platformSet) chosen = o;
        if (!chosen) continue;
        Selection s;
        s.origin = chosen->platformOrigin;
        if (s.origin.key.empty())
            s.origin.key = std::format("[target.{}].platform", chosen->selector);
        s.builtin = chosen->platformBuiltin;
        if (chosen->platformNone) return s;
        s.ref = chosen->platform;
        s.none = false;
        return s;
    }
    if (!in.column.empty()) {
        auto s = parse_choice(in.column, in.columnFromIndex
            ? mp::Origin{mp::Tier::Index, {}, 0, "the package index"}
            : mp::Origin{mp::Tier::BuiltIn, {}, 0, "the target table"});
        if (!s) return s;
        return s;
    }
    Selection none;
    none.origin = mp::Origin{mp::Tier::BuiltIn, {}, 0, "the target table"};
    return none;
}

std::expected<Selection, std::string> select_host(std::string_view flagOrEnv, bool fromFlag,
                                                  const mp::Override& project,
                                                  const mp::Override& config) {
    if (!flagOrEnv.empty())
        return parse_choice(flagOrEnv, mp::Origin{fromFlag ? mp::Tier::Flag : mp::Tier::Env, {}, 0,
                                                  fromFlag ? "--host-platform" : "MCPP_HOST_PLATFORM"});
    for (auto const* o : {&project, &config}) {
        if (!o->platformSet) continue;
        Selection s;
        s.origin = o->platformOrigin;
        if (s.origin.key.empty()) s.origin.key = "[host].platform";
        if (o->platformNone) return s;
        s.ref = o->platform;
        s.none = false;
        return s;
    }
    Selection none;
    none.origin = mp::Origin{mp::Tier::BuiltIn, {}, 0, "host conventions"};
    return none;
}

// ONE RUNNER OVER ANOTHER (SPEC-013 §10; R1, R2): `cmd`, `requires`, `test_env`,
// `not_run_exit` and `enabled` are one statement, replaced together; `host`, `hosts`,
// `exclusive`, `longlived` and `built-as` each stand until a nearer statement
// writes them. A table without `cmd` adjusts the runner below it.
void merge_runner(mp::Runner& b, const mp::Runner& o) {
    if (o.set) {
        b.cmd = o.cmd;
        b.requires_ = o.requires_;
        b.argv0 = o.argv0;
        b.package = o.package;
        b.floor = o.floor;
        b.testEnv = o.testEnv;
        b.notRunExit = o.notRunExit;
        b.origin = o.origin;
        b.set = true;
        b.enabled = o.enabledSet ? o.enabled : true;
        b.enabledSet = o.enabledSet;
    } else if (o.enabledSet) {
        b.enabled = o.enabled;
        b.enabledSet = true;
    }
    if (!o.set && !o.testEnv.empty()) b.testEnv = o.testEnv;
    if (!o.set && o.notRunExit != 0) b.notRunExit = o.notRunExit;
    if (!o.builtAs.empty()) b.builtAs = o.builtAs;
    if (!o.host.empty()) b.host = o.host;
    if (o.exclusiveSet) {
        b.exclusive = o.exclusive;
        b.exclusiveSet = true;
    }
    if (o.longlivedSet) {
        b.longlived = o.longlived;
        b.longlivedSet = true;
    }
    if (o.hostsSet) {
        b.hosts = o.hosts;
        b.hostsSet = true;
    }
}

void merge(mp::Statement& b, const mp::Statement& o) {
    auto text = [](mp::Text& to, const mp::Text& from) { if (from.set) to = from; };
    auto words = [](mp::Words& to, const mp::Words& from) { if (from.set) to = from; };
    words(b.targets, o.targets);
    text(b.toolchain, o.toolchain);
    if (o.sysroot.set) { b.sysroot = o.sysroot; b.sysrootProvides = o.sysrootProvides; }
    // Field by field: an argv-only statement keeps the platform's `host` and
    // `exclusive`; a table, or a program's `run-host`, states what it states.
    // `requires` are the packages of THAT command, so a statement that
    // replaces the command replaces them.
    merge_runner(b.runner, o.runner);
    for (auto const& [k, v] : o.runners) merge_runner(b.runners[k], v);
    if (!o.carriers.empty()) b.carriers = o.carriers;
    words(b.descriptorKeys, o.descriptorKeys);
    text(b.plugin, o.plugin);
    words(b.pluginPhases, o.pluginPhases);
    words(b.interfaceProgram, o.interfaceProgram);
    if (o.universal.set) b.universal = o.universal;
    for (auto const& [k, v] : o.layers) b.layers[k] = v;
    for (auto const& [k, v] : o.tools) b.tools[k] = v;
    append(b.build.cflags, o.build.cflags);
    append(b.build.cxxflags, o.build.cxxflags);
    append(b.build.asmflags, o.build.asmflags);
    append(b.build.ldflags, o.build.ldflags);
    for (auto const& c : o.buildCfg) b.buildCfg.push_back(c);
    text(b.link.driver, o.link.driver);
    if (o.link.flags.set) {
        append(b.link.flags.value, o.link.flags.value);
        if (!b.link.flags.set) b.link.flags.origin = o.link.flags.origin;
        b.link.flags.set = true;
    }
    text(b.link.start, o.link.start);
    text(b.link.script, o.link.script);
    if (o.link.inputsSet) {
        b.link.inputs = o.link.inputs;
        b.link.inputsOrigin = o.link.inputsOrigin;
        b.link.inputsSet = true;
    }
    text(b.link.exe, o.link.exe);
    text(b.link.shared, o.link.shared);
    if (o.link.sealSet) {
        b.link.seal = o.link.seal;
        b.link.sealOrigin = o.link.sealOrigin;
        b.link.sealSet = true;
    }
    for (auto const& [k, v] : o.versions) b.versions[k] = v;
    if (!o.versions.empty()) b.versionsOrigin = o.versionsOrigin;
    if (o.hosted.set) {
        text(b.hosted.toolchain, o.hosted.toolchain);
        for (auto const& [k, v] : o.hosted.layers) b.hosted.layers[k] = v;
        b.hosted.set = true;
    }
}

mp::Statement hosted_view(const mp::Statement& p) {
    mp::Statement s;
    s.targets = p.targets;
    s.toolchain = p.hosted.toolchain;
    s.layers = p.hosted.layers;
    s.versions = p.versions;
    s.versionsOrigin = p.versionsOrigin;
    return s;
}

const mp::ProviderSpec* provider_of(const mp::Statement& p, std::string_view identity) {
    for (auto const& pr : p.providers)
        for (auto const& s : pr.serves)
            if (mcpp::toolchain::target::serves_triple(s, identity)) return &pr;
    return nullptr;
}

// THE PROVIDER'S OWN FIELDS, OVER WHICHEVER BASE (2026-11-13). `link`, `sysroot`
// and `runner` are what a provider states for the identities it serves; with
// `base = "none"` they were dropped with the platform's, so a provider could not
// state the link of a row whose conventions are not the platform's own (the
// openkal platform's `x86_64-uefi` beside its ok images). The platform's top-level
// `runner` belongs to `[platform] targets`; a provider that states one runs its
// identities by it.
namespace {
void take_provider_fields(mp::Statement& s, const mp::ProviderSpec& pr) {
    if (!pr.sysroot.empty()) s.sysroot = mp::Text{ pr.sysroot, pr.origin, true };
    if (!pr.runner.cmd.empty()) s.runner = pr.runner;
    auto const& l = pr.link;
    auto text = [](mp::Text& to, const mp::Text& from) { if (from.set) to = from; };
    text(s.link.driver, l.driver);
    text(s.link.start, l.start);
    text(s.link.script, l.script);
    text(s.link.exe, l.exe);
    text(s.link.shared, l.shared);
    if (l.flags.set) s.link.flags = l.flags;
    if (l.inputsSet) { s.link.inputs = l.inputs; s.link.inputsOrigin = l.inputsOrigin; s.link.inputsSet = true; }
    if (l.sealSet) { s.link.seal = l.seal; s.link.sealOrigin = l.sealOrigin; s.link.sealSet = true; }
}

// THE PROGRAMS A STATEMENT'S CONVENTIONS RUN: its link's inputs, its seal's steps,
// its runner and its named runners, each by its first word.
std::set<std::string> named_programs(const mp::Link& l, const mp::Runner& runner,
                                     const std::map<std::string, mp::Runner>& runners) {
    std::set<std::string> out;
    for (auto const& in : l.inputs) if (!in.from.empty()) out.insert(in.from.front());
    for (auto const& step : l.seal) if (!step.empty()) out.insert(step.front());
    if (!runner.cmd.empty()) out.insert(runner.cmd.front());
    for (auto const& [_, w] : runners) if (!w.cmd.empty()) out.insert(w.cmd.front());
    return out;
}

// WHICH OF THE PLATFORM'S TOOLS A VIEW CARRIES (2026.11.13.1). `[platform.tools]`
// are programs for the building machine, and a build provisions each tool its view
// carries. A provider with `base = "none"` carries the tools its own conventions
// name (a row's seal, beside rows whose conventions are the platform's own); every
// other view carries every tool but those that only such providers name, so the
// programs of one row are not built for another.
void select_tools(mp::Statement& s, const mp::Statement& p, const mp::ProviderSpec* own) {
    if (own && own->base == "none") {
        const auto named = named_programs(s.link, s.runner, s.runners);
        s.tools.clear();
        for (auto const& [name, e] : p.tools)
            if (named.contains(name)) s.tools.emplace(name, e);
        return;
    }
    std::set<std::string> foreign;
    for (auto const& pr : p.providers)
        if (&pr != own && pr.base == "none")
            for (auto const& n : named_programs(pr.link, pr.runner, {})) foreign.insert(n);
    if (foreign.empty()) return;
    const auto named = named_programs(s.link, s.runner, s.runners);
    for (auto const& n : foreign)
        if (!named.contains(n)) s.tools.erase(n);
}
} // namespace

ToolRoute tool_route(const mp::PackageRef& ref, const mcpp::toolchain::triple::Triple& host) {
    if (!ref.program.empty()) return ToolRoute::found;
    if (!mcpp::toolchain::triple::starts_images_itself(host)) return ToolRoute::built;
    return ref.published.empty() ? ToolRoute::absent : ToolRoute::published;
}

void drop_interface_program(mp::Statement& s) {
    if (!s.interfaceProgram.set) return;
    auto const& program = s.interfaceProgram.value.front();
    if (!named_programs(s.link, s.runner, s.runners).contains(program)) s.tools.erase(program);
}

mp::Statement provider_view(const mp::Statement& p, std::string_view identity) {
    const auto* pr = provider_of(p, identity);
    if (!pr) {
        auto s = p;
        select_tools(s, p, nullptr);
        return s;
    }
    if (pr->base == "none") {
        auto s = hosted_view(p);
        s.cHosted = pr->hosted;
        if (!pr->toolchain.empty()) s.toolchain = mp::Text{ pr->toolchain, pr->origin, true };
        if (!pr->layers.empty()) s.layers = pr->layers;
        take_provider_fields(s, *pr);
        select_tools(s, p, pr);
        return s;
    }
    auto s = p;
    s.cHosted = pr->hosted;
    if (!pr->toolchain.empty()) s.toolchain = mp::Text{ pr->toolchain, pr->origin, true };
    if (!pr->layers.empty()) s.layers = pr->layers;
    take_provider_fields(s, *pr);
    select_tools(s, p, pr);
    return s;
}

mp::Statement view_of(const mp::Statement& p, std::string_view identity, bool hosted) {
    return hosted && !provider_of(p, identity) ? hosted_view(p) : provider_view(p, identity);
}

std::expected<bool, std::string>
serves(const mp::Statement& p, std::string_view package, const mcpp::toolchain::triple::Triple& t) {
    // A provider of the platform that names the identity (SPEC-016 §3).
    if (const auto* pr = provider_of(p, t.str())) return pr->base == "none";
    for (auto const& w : p.targets.value) {
        auto pt = mcpp::toolchain::triple::parse(w);
        if (pt ? pt->str() == t.str() : w == t.str()) return false;
    }
    // What it serves: its targets and the identities its providers name.
    std::string list, first;
    auto name = [&](std::string_view w) {
        if (first.empty()) first = std::string(w);
        if (!list.empty()) list += ", ";
        list += w;
    };
    for (auto const& w : p.targets.value) name(w);
    for (auto const& pr : p.providers)
        for (auto const& w : pr.serves) name(w);
    if (p.hosted.set) {
        if (!p.hosted.targets.set) return true;
        std::string hosts;
        for (auto const& w : p.hosted.targets.value) {
            // A HOSTED ENTRY NAMES A SYSTEM, AND THE C LIBRARY NAMES THE ENV
            // (SPEC-016 §2, I5): `x86_64-linux-gnu` in `hosted.targets` serves
            // the build of that architecture and system whose identity follows
            // the C library the hosted layers bring (`x86_64-linux-musl` for
            // openkal-musl), so a platform written before the identity followed
            // the C library keeps serving the same builds.
            auto pt = mcpp::toolchain::triple::parse(w);
            if (pt ? (pt->str() == t.str() || (pt->arch == t.arch && pt->os == t.os)) : w == t.str())
                return true;
            if (!hosts.empty()) hosts += ", ";
            hosts += w;
        }
        // The arrangement is for some host triples and not this one (a C
        // library of the graph on Windows needs the GNU ABI): name the row of
        // the same system and architecture it does serve.
        std::string near;
        for (auto const& w : p.hosted.targets.value)
            if (auto pt = mcpp::toolchain::triple::parse(w); pt && pt->arch == t.arch && pt->os == t.os)
                near = pt->str();
        return std::unexpected(std::format(
            "platform {} hosts {} and not {} ([platform.hosted] targets).{}",
            package, hosts, t.str(),
            near.empty() ? std::string()
                         : std::format("\n       Build for {} (--target {}, or [build] target = \"{}\")",
                                       near, near, near)));
    }
    return std::unexpected(std::format(
        "platform {} serves {} and not {}: it has no [platform.hosted] table, the part a host "
        "triple may take (SPEC-013 §5.4).\n"
        "       Build for one of its targets (--target {}), or select another platform for {}",
        package, list.empty() ? std::string("nothing") : list, t.str(),
        first.empty() ? std::string("<target>") : first, t.str()));
}

TargetFlags evaluate_flags(const mp::Statement& s, const Matches& matches) {
    TargetFlags f;
    append(f.cflags, s.build.cflags);
    append(f.cxxflags, s.build.cxxflags);
    append(f.asmflags, s.build.asmflags);
    append(f.ldflags, s.build.ldflags);
    for (auto const& t : s.buildCfg) {
        if (!matches(t.predicate)) continue;
        append(f.cflags, t.flags.cflags);
        append(f.cxxflags, t.flags.cxxflags);
        append(f.asmflags, t.flags.asmflags);
        append(f.ldflags, t.flags.ldflags);
    }
    return f;
}

std::expected<std::pair<std::string, std::string>, std::string>
split_name_pattern(std::string_view pattern) {
    constexpr std::string_view kName = "{name}";
    const auto at = pattern.find(kName);
    if (at == std::string_view::npos || pattern.find(kName, at + 1) != std::string_view::npos)
        return std::unexpected(std::format(
            "'{}' names the artifact as {{name}} exactly once, for example \"{{name}}.oke\"", pattern));
    auto prefix = std::string(pattern.substr(0, at));
    auto suffix = std::string(pattern.substr(at + kName.size()));
    if (prefix.find_first_of("/\\") != std::string::npos || suffix.find_first_of("/\\") != std::string::npos)
        return std::unexpected(std::format("'{}' is a file name pattern; it names no directory", pattern));
    return std::pair{ std::move(prefix), std::move(suffix) };
}

std::vector<std::string> expand_step(const std::vector<std::string>& step,
                                     std::string_view artifact,
                                     std::span<const std::string> needed) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < step.size(); ++i) {
        auto const& a = step[i];
        if (a == "{needed}") {
            // The option in front of it, if any, was held back below.
            const bool optioned = i > 0 && is_bare_option(step[i - 1]);
            for (auto const& n : needed) {
                if (optioned) out.push_back(step[i - 1]);
                out.push_back(n);
            }
            continue;
        }
        if (i + 1 < step.size() && step[i + 1] == "{needed}" && is_bare_option(a)) continue;
        if (a == "{}") { out.emplace_back(artifact); continue; }
        // `{}` inside an argument (`--image={}`) stands for the artifact too.
        std::string v = a;
        for (std::size_t p = v.find("{}"); p != std::string::npos; p = v.find("{}", p + artifact.size()))
            v.replace(p, 2, artifact);
        out.push_back(std::move(v));
    }
    return out;
}

RunnerReach runner_reach(const mp::Runner& runner, std::string_view targetArch,
                         std::string_view hostArch, bool executionHostNamed, bool noRunner) {
    if (noRunner || !runner.set || runner.host != "same-arch" || targetArch == hostArch)
        return RunnerReach::Here;
    // A MACHINE THAT EXECUTES THE ARTIFACT'S ARCHITECTURE besides its own is
    // its own execution host of that architecture (N23): the runner is the
    // platform's runner built for that architecture, started here, as it is
    // handed to a named execution host. An x86_64 Linux machine runs an i386
    // image through the i686 runner; its own runner refuses the image.
    // AND ONLY WHERE THE PLATFORM STATES THAT RUNNER (mcpp#1085): `hosts` lists
    // the pairs its program exists for. A Windows x86_64 machine executes i686
    // (WOW64), and a platform whose runner is stated for `linux-i686` and not
    // `windows-i686` has no program to start here: the artifact is built, not
    // run, as before the execution table.
    const auto pair = mcpp::toolchain::target::host_pair(mcpp::toolchain::triple::host_triple().os, targetArch);
    const bool stated = !runner.hostsSet || runner.hosts.empty() || std::ranges::contains(runner.hosts, pair);
    if (stated && mcpp::toolchain::target::executes(
            mcpp::toolchain::target::host_pair(mcpp::toolchain::triple::host_triple().os, hostArch), targetArch))
        return RunnerReach::TargetArchitecture;
    return executionHostNamed ? RunnerReach::TargetArchitecture : RunnerReach::Refused;
}

std::string Resolved::identity() const {
    if (!active) return {};
    std::string id = std::format("{}@{}", package, version);
    if (!selection.ref.spec.path.empty()) id += "|path:" + selection.ref.spec.path;
    if (!selection.ref.spec.git.empty())
        id += std::format("|git:{}#{}", selection.ref.spec.git, selection.ref.spec.gitRev);
    return id;
}

std::string Resolved::display() const {
    if (!active) return "host conventions";
    auto dot = package.find('.');
    return std::format("{} {}", dot == std::string::npos ? package : package.substr(dot + 1), version);
}

std::optional<std::string> newer_release_tip(const mp::Origin& origin, std::string_view name,
                                             std::string_view used, std::string_view newer,
                                             std::string_view mcppVersion) {
    if (origin.tier != mp::Tier::BuiltIn || used.empty() || newer.empty() || newer == used)
        return std::nullopt;
    return std::format("this build used {} {}, mcpp {}'s default; the index has {} {}. A project "
                       "selects a release in its mcpp.toml: [target.'cfg(os = \"openkal\")'] "
                       "platform = \"{}@{}\"",
                       name, used, mcppVersion, name, newer, name, newer);
}

std::string origin_text(const mp::Origin& o) {
    switch (o.tier) {
        case mp::Tier::Env:
        case mp::Tier::Flag:   return o.key;
        case mp::Tier::Config:
        case mp::Tier::Manifest: {
            std::string file = std::filesystem::path(o.file).filename().generic_string();
            if (file.empty()) file = std::string(mp::tier_name(o.tier));
            return o.line > 0 ? std::format("{}:{}", file, o.line) : file;
        }
        default: return std::string(mp::tier_name(o.tier));
    }
}

std::vector<std::pair<std::string, std::string>> report_rows(const Resolved& r) {
    std::vector<std::pair<std::string, std::string>> rows;
    if (!r.active) return rows;
    auto const& f = r.fields;
    for (auto const& [layer, l] : r.layers)
        rows.emplace_back(layer, std::format("{} ({})", l.provider, mp::tier_name(l.tier)));
    if (!f.tools.empty()) {
        // Tools grouped by the package that builds them.
        std::map<std::string, std::pair<std::vector<std::string>, std::string>> by;
        for (auto const& [name, t] : f.tools) {
            auto key = mp::display(t.ref);
            by[key].first.push_back(name);
            by[key].second = origin_text(t.origin);
        }
        for (auto const& [pkg, v] : by) {
            std::string names;
            for (auto const& n : v.first) { if (!names.empty()) names += ", "; names += n; }
            rows.emplace_back("tools", std::format("{} ({}, {})", names, pkg, v.second));
        }
    }
    if (f.runner.set)
        rows.emplace_back("runner", std::format("{} ({})", f.runner.cmd.empty() ? std::string() : f.runner.cmd.front(),
                                                origin_text(f.runner.origin)));
    for (auto const& [name, w] : f.runners)
        if (w.set)
            rows.emplace_back("runner " + name, std::format("{} ({})", argv_text(w.cmd), origin_text(w.origin)));
    if (f.link.driver.set && f.link.driver.value != "compiler")
        rows.emplace_back("link", std::format("{}{} ({})", f.link.driver.value,
                                              f.link.start.set ? ", start " + f.link.start.value : "",
                                              origin_text(f.link.driver.origin)));
    return rows;
}

std::string to_json(const Resolved& r) {
    if (!r.active) return "null";
    auto const& f = r.fields;
    std::string o = "{";
    o += "\"name\":" + q(r.package);
    o += ",\"version\":" + q(r.version);
    o += ",\"source\":" + q(origin_text(r.selection.origin));
    o += ",\"hosted\":" + std::string(r.selection.hosted ? "true" : "false");
    o += ",\"fields\":{";
    bool first = true;
    auto field = [&](std::string_view key, std::string value, const mp::Origin& origin) {
        if (!first) o += ",";
        first = false;
        o += q(key) + ":{\"value\":" + value + ",\"source\":" + q(origin_text(origin)) + "}";
    };
    auto arr = [](const std::vector<std::string>& v) {
        std::string s = "[";
        for (std::size_t i = 0; i < v.size(); ++i) { if (i) s += ","; s += q(v[i]); }
        return s + "]";
    };
    if (f.toolchain.set) field("toolchain", q(f.toolchain.value), f.toolchain.origin);
    if (f.runner.set) field("runner", arr(f.runner.cmd), f.runner.origin);
    for (auto const& [k, w] : f.runners) if (w.set) field("runners." + k, arr(w.cmd), w.origin);
    for (auto const& [layer, l] : r.layers) {
        mp::Origin origin{l.tier, {}, 0, {}};
        if (auto it = f.layers.find(layer); it != f.layers.end() && l.tier != mp::Tier::Graph)
            origin = it->second.origin;
        field("layers." + layer, q(l.provider), origin);
    }
    for (auto const& [name, t] : f.tools) {
        auto it = r.tools.find(name);
        field("tools." + name, it == r.tools.end() ? q(mp::display(t.ref)) : q(it->second), t.origin);
    }
    if (f.link.driver.set) field("link.driver", q(f.link.driver.value), f.link.driver.origin);
    if (f.link.start.set) field("link.start", q(f.link.start.value), f.link.start.origin);
    if (f.link.exe.set) field("link.exe", q(f.link.exe.value), f.link.exe.origin);
    if (f.link.shared.set) field("link.shared", q(f.link.shared.value), f.link.shared.origin);
    for (auto const& c : f.carriers)
        field(c.hosts.empty() ? std::string("carrier")
                              : std::format("carrier[{}]", [&] {
                                    std::string j;
                                    for (auto const& h : c.hosts) j += (j.empty() ? "" : ",") + h;
                                    return j;
                                }()),
              q(mp::display(c.package)), c.origin);
    o += "}}";
    return o;
}

} // namespace mcpp::platform
