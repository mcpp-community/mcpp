// mcpp.config — global config + paths + xlings binary acquisition.
//
// Layout:
//   $MCPP_HOME/                 default ~/.mcpp/
//     bin/mcpp                  mcpp binary (self-contained mode)
//     registry/                 XLINGS_HOME for mcpp's xlings
//       bin/xlings              vendored xlings binary (= <XLINGS_HOME>/bin/xlings)
//       .xlings.json            seeded with index_repos = [mcpplibs]
//     build-cache/v1/           cross-project build cache (pkg/ + std/)
//     bmi/                      pre-v1 build cache; unused, `cache clean --legacy`
//     cache/                    metadata caches
//     config.toml               this module's input
//
// Initialization is silent and idempotent: every Config::load() ensures
// the directory tree exists and seeds .xlings.json if missing.

export module mcpp.config;

import std;
import mcpp.home;
import mcpp.libs.cache_size;
import mcpp.libs.toml;
import mcpp.manifest.platform;
import nlohmann.json;
import mcpp.pm.index_spec;
import mcpp.provider;
import mcpp.provider.select;
import mcpplibs.os.platform;
import mcpp.diag;
import mcpp.ui;
import mcpp.provider.network;

export namespace mcpp::config {

struct IndexRepo {
    std::string name;
    std::string url;
    std::string artifact;   // optional artifact source base (xlings >= 0.4.68, #269)
    // The CN base of the same artifact. Non-empty makes `artifact` the GLOBAL
    // half of a region object, which xlings resolves against its mirror
    // setting (xlings #377): `{"GLOBAL": artifact, "CN": artifactCn}`.
    std::string artifactCn;
    std::string source;     // optional "auto" | "artifact" | "git" ("" = xlings default auto)
    // Read from a `[index.repos.<name>]` table rather than added by mcpp as a
    // default. The provisioning line names an index that such a table
    // redirected (#634, C4).
    bool        fromConfig = false;
    // An index mcpp owns keeps its data in <mcppHome>/indices/<name> and its
    // payloads in <mcppHome>/xpkgs (design 2026-10-16 §5.1); empty for the
    // provider's own indexes.
    std::filesystem::path dir;
    std::filesystem::path store;
};

// Canonical mcpplibs index coordinates. The index repository moved from the
// mcpp-community org to the mcpplibs org (#267) — the legacy URL only works
// through GitHub's repo redirect, which breaks silently if the old name is
// ever re-taken. The artifact base is the release mirror consumed by
// xlings >= 0.4.68 per-repo artifact sync (#269); older xlings ignores it.
inline constexpr std::string_view kMcpplibsIndexUrl =
    "https://github.com/mcpplibs/mcpp-index.git";
inline constexpr std::string_view kMcpplibsIndexUrlLegacy =
    "https://github.com/mcpp-community/mcpp-index.git";
inline constexpr std::string_view kMcpplibsIndexArtifact =
    "https://github.com/xlings-res/mcpp-index";
// The GitCode mirror of the same artifact, published by mcpp-index's
// `tools/publish_mcpp_index.sh` with the same bytes as the GitHub copy
// (mcpplibs/mcpp-index#432 made that a property the script checks). A CN
// machine used to fetch the index from GitHub even with `mirror = CN`, and a
// connection that never answered held a background plan for eleven minutes
// (#648 A6).
inline constexpr std::string_view kMcpplibsIndexArtifactCn =
    "https://gitcode.com/xlings-res/mcpp-index";

struct GlobalConfig {
    // Resolved paths
    std::filesystem::path           mcppHome;            // ~/.mcpp/
    std::filesystem::path           binDir;              // mcppHome/bin
    // The provider's program (design 2026-12-18 D4, D22): the machine's xlings when the provider is
    // `xlings`; empty for the builtin registry, which the linked libxlings serves in this process.
    std::filesystem::path           xlingsBinary;
    std::filesystem::path           registryDir;         // mcppHome/registry
    std::filesystem::path           bmiCacheDir;         // mcppHome/build-cache/v1
    std::filesystem::path           metaCacheDir;        // mcppHome/cache
    std::filesystem::path           logDir;              // mcppHome/log
    std::filesystem::path           configFile;          // mcppHome/config.toml

    // From config.toml [xlings]
    // "builtin" (mcpp's registry, written by the linked libxlings) or "xlings" (the machine's xlings
    // and its home, reused); decided once at initialization (design 2026-12-18 D22, §5.13).
    std::string                     xlingsProvider = "builtin";
    std::filesystem::path           xlingsHomeOverride;  // empty = use registryDir
    // The provider is the machine's xlings: its home is that xlings', whose configuration, mirror,
    // indexes and upstreams are its own; mcpp acts in its scope, `<MCPP_HOME>/scope` (§5.13).
    bool                            reused = false;
    // THE REGISTRY IS ANOTHER HOME'S. Its configuration -- the places of its
    // indices, its upstreams -- is its owner's, and this home writes none of
    // it. Decided once, where the configuration is loaded: a registry that
    // `[xlings] home` names, or that `registry` reaches through a link, and
    // that holds a configuration already. Every writer of the registry's
    // configuration asks this, and no other test.
    bool                            registryBorrowed = false;

    // From config.toml [index]
    std::string                     defaultIndex;        // "mcpplibs"
    std::vector<IndexRepo>          indexRepos;

    // From config.toml [indices] — custom index repositories (new schema).
    // Merged: project mcpp.toml > global config.toml > built-in default.
    std::map<std::string, mcpp::pm::IndexSpec> indices;

    // From config.toml [cache]
    // NOTE (#315): this is no longer a gate on the build path. It bounds
    // `mcpp search` (which exists to ask upstream) and dates the status line.
    // Whether a build refreshes is decided by mcpp.pm.index_refresh from local
    // resolvability, not from a clock.
    std::int64_t                    searchTtlSeconds = 3600;
    // [cache] unused_days: the build cache's entries no build used for this
    // many days are collected after a build (design 2026-10-31 §4.6; 0 keeps).
    std::int64_t                    cacheUnusedDays = 30;
    // [cache] max_size = "None": the machine default build cache mode is local
    // (no global dependency or unit cache); explicit sources may override it.
    bool                            cacheDisabled = false;
    // [build] keep_days: a project's build directories no configuration used
    // for this many days are swept after a build (§8.4; 0 keeps).
    std::int64_t                    buildKeepDays = 3;
    // [notices] update: say at the end of a command that refreshed the index that a newer mcpp
    // is available (design 2026-12-18 §5.15); MCPP_UPDATE_NOTICE overrides it for one run.
    bool                            updateNotice = true;

    // From config.toml [index] auto_refresh
    // Machine-level opt-out from the automatic on-miss index refresh. Distinct
    // from offline mode: this only silences the index axis, package downloads
    // still happen. Policy lives in the global config, never in mcpp.toml — it
    // describes the machine's network, and a project that carried it would stop
    // being portable between a corporate LAN, a laptop and CI.
    bool                            indexAutoRefresh = true;

    // From config.toml [index] refresh_timeout (seconds). The total bound on
    // one index refresh; a refresh that exceeds it counts as failed and the
    // build continues from the local index (#648 A3). Machine policy, like
    // auto_refresh: it describes the network, not the project.
    std::int64_t                    indexRefreshTimeoutSeconds = 120;

    // From config.toml [build]
    std::int64_t                    defaultJobs = 0;
    // `[build] memory_threshold`: this machine's (design 2026-11-20 §5.5); empty: the engine's.
    std::string                     memoryThreshold;
    // `[build] allow_host_tools`: this machine's bootstrap tools from PATH
    // (design 2026-11-21 §3.3); `allowHostToolsStated` false: not stated.
    std::vector<std::string>        allowHostTools;
    bool                            allowHostToolsStated = false;
    // `[build] offline`: this machine's (design 2026-11-21 §3.2); none: not stated.
    std::optional<bool>             offline;
    // `[xlings] archives`: this machine's archive directories (design
    // 2026-11-21 §3.2), absolute; `archivesStated` false: not stated.
    std::vector<std::filesystem::path> archives;
    bool                            archivesStated = false;
    // `[build] compile_commands`: the default for a project that does not say
    // where its compile database goes (design 2026-10-26 D14). Empty: none.
    std::string                     compileCommands;

    // From config.toml [toolchain] (M5.5)
    //   default = "<compiler>@<version>"   e.g. "gcc@15.1.0"
    // Empty means no global default; mcpp will hard-error unless the project
    // mcpp.toml declares its own [toolchain].
    std::string                     defaultToolchain;

    // [xlings] upstream (design 2026-10-16 §8): read-only homes the registry
    // installs from by link -- the user's configuration, else the system's,
    // else none (self-contained). Each one passed the trust check.
    std::vector<std::filesystem::path> upstreams;
    // This home is the machine's system home (`mcpp --system`, §9).
    bool                            systemHome = false;
    //   default_target = "<triple>"        e.g. "x86_64-linux-musl"
    // The target axis of the default pair (toolchain = family@version and
    // target = triple are orthogonal axes). Empty means host.
    std::string                     defaultTarget;

    // From config.toml [xlings.overrides] (mcpp#755): where a declared xlings
    // payload comes from on THIS MACHINE. The same entries a root manifest's
    // `[xlings.overrides]` writes, below it in precedence: the environment
    // variable, then the project, then this file. Keyed by package identity,
    // `<ns>:<name>` with the namespace defaulted to `xim`.
    struct PayloadOverride {
        std::string kind = "path";   // "path" | "program" | "root"
        std::string value;
        std::string version;
        int         line = 0;
    };
    std::map<std::string, PayloadOverride> payloadOverrides;

    // From config.toml [target.<triple>] (design 2026-10-23 §3.3, §3.7): THIS
    // MACHINE'S DEFAULTS for a target's base and execution host. A project's
    // `mcpp.toml` outranks them and the environment overrides both. The
    // user's file outranks the system's (`/etc/mcpp/config.toml`), key by key.
    struct TargetDefault {
        std::string              sysroot;           // canonical text; `path:<abs>` for a table
        bool                     sysrootDeclared = false;
        std::vector<std::string> sysrootProvides;
        int                      sysrootLine = 0;
        std::vector<std::string> runUnder;
        int                      runUnderLine = 0;
        std::filesystem::path    sysrootFile;       // the config.toml that said so
        std::filesystem::path    runUnderFile;
    };
    std::map<std::string, TargetDefault> targetDefaults;
    // This machine's platform choices and overrides (SPEC-013 §3, §5): the
    // platform part of each `[target.<selector>]` table, the system file's
    // before the user's (a later one applies later), and `[host]`, the host
    // graph's platform. A project's mcpp.toml outranks them.
    std::vector<mcpp::manifest::platform::Override> platformOverrides;
    mcpp::manifest::platform::Override               hostPlatform;

    // Resolved xlings home (registryDir unless overridden)
    std::filesystem::path xlingsHome() const {
        return xlingsHomeOverride.empty() ? registryDir : xlingsHomeOverride;
    }
};

// Create an xlings::Env from the resolved GlobalConfig.
mcpp::provider::Location make_xlings_env(const GlobalConfig& cfg);

// mcpp's scope in the provider's home (design 2026-12-18 §5.13): the declaration of what mcpp
// installs for the machine, beside its state. Not the home's root: a directory with a declaration
// is a project, and every working directory under the home would be read as that project.
std::filesystem::path machine_scope(const GlobalConfig& cfg);

// Create an xlings::Env that targets the project-level .mcpp/ directory.
// Used when custom (non-builtin) indices are configured in mcpp.toml.
mcpp::provider::Location make_project_xlings_env(const GlobalConfig& cfg,
                                           const std::filesystem::path& projectDir);

// The scope of the SubOS a project file of xlings declares (`[xlings] subos = { path }`, design
// 2026-12-18 §5.7 rule 4): the declaration's directory and variant, and its state where the provider
// keeps it -- beside the declaration (`.xlings/`) for the machine's xlings, whose commands in that
// directory read the same state, and `<owner>/.mcpp/.xlings/` for the registry mcpp makes, where no
// other program writes it.
mcpp::provider::Location project_file_scope(const GlobalConfig& cfg, const std::filesystem::path& declaration,
                                            const std::filesystem::path& ownerRoot);

std::vector<std::filesystem::path>
project_xlings_data_roots(const std::filesystem::path& projectDir);

std::filesystem::path
resolve_project_index_path(const std::filesystem::path& projectDir,
                           const mcpp::pm::IndexSpec& spec);

// ONE LOCATION IS ONE INDEX (design 2026-11-22 §6.2). Two entries of the
// effective `[indices]` -- one manifest's, or a member's beside its
// workspace's -- that name one directory, or one repository at one pin,
// register its packages twice, and each package of it is then two candidates
// of one qualified name: the install stopped at the provider with
// "package '<ns>:<name>@<v>' is ambiguous", naming neither entry. Measured on
// mcpp-index, whose members name the checkout as `mcpplibs` beside the
// workspace's `compat`. Empty when every location has one name; otherwise the
// refusal, naming both entries, the location and the remedy.
std::string index_location_named_twice(const std::filesystem::path& projectDir,
                                       const std::map<std::string, mcpp::pm::IndexSpec>& indices);

// Where a project keeps the data of its own index `name` (design 2026-10-16 §5.1, D4): the
// checkout of a git index (mcpp.pm.index_copy), or what the provider fetched of an artifact.
std::filesystem::path project_index_copy(const std::filesystem::path& projectDir, std::string_view name);

// Check that the sandbox bootstrap completed successfully.
// Returns empty string if ok, or a description of what's missing.
std::string check_base_init(const GlobalConfig& cfg);

// THE MIRROR MCPP CHOSE (design 2026-11-27 §3.13.2, items 3 to 7): the value it
// wrote and why, `CN: time zone Asia/Shanghai`, beside the provider's
// configuration. The file marks the value as inferred, which the first check
// of the network may correct; a value the user states removes it.
std::filesystem::path mirror_basis_file(const std::filesystem::path& xlingsHome);

std::optional<std::string> mirror_basis(const std::filesystem::path& xlingsHome);

void write_mirror_basis(const std::filesystem::path& xlingsHome, std::string_view mirror, std::string_view why);

void forget_mirror_basis(const std::filesystem::path& xlingsHome);

// Why the mirror in effect is the one: what mcpp inferred it from, or the
// user's statement.
std::string mirror_reason(const std::filesystem::path& xlingsHome, std::string_view mirror);

// The mirror in effect and why, for `mcpp self doctor` and `mcpp self config`.
std::string describe_mirror(const std::filesystem::path& xlingsHome, std::string_view mirror);

// The first check of a home whose mirror mcpp inferred: the inference stands
// unless its region was not reached and the other region was.
void check_inferred_mirror(const std::filesystem::path& xlingsHome, const mcpp::provider::Provider& provider,
                           const mcpp::provider::NetworkReport& report);

// THE NETWORK, IN ONE LINE (design 2026-11-27 §3.13.2, items 8 to 10): the
// sources reached of those checked; each source is in --verbose. A source not
// reached is one warning, with the advice that names the command and the
// mirror in effect. Returns whether the check found a problem. A network
// failure never prevents reuse of installed tools, and never changes the
// command's local errors. `choose`: the first initialization of the home, where
// an inferred mirror is checked against what was reached.
bool report_network(const GlobalConfig& cfg, bool quiet = false, bool choose = false);

// Delete the registry directory (sandbox) for a clean re-init.
// Preserves: bin/mcpp (self-contained mode), config.toml, log/.
void reset_registry(const GlobalConfig& cfg);

// Ensure the project-level .mcpp/ directory exists and contains a
// .xlings.json seeded with custom non-builtin index entries
// entries. Returns true if a .mcpp/ directory was created/updated.
bool ensure_project_index_dir(
    const GlobalConfig& cfg,
    const std::filesystem::path& projectDir,
    const std::map<std::string, mcpp::pm::IndexSpec>& indices,
    const mcpp::provider::ProjectEnv& penv = {});

struct ConfigError { std::string message; };

// Load (or create) the global config. Idempotent. Performs:
//   1. Resolve $MCPP_HOME (env or ~/.mcpp)
//   2. Create directory tree if missing
//   3. Seed config.toml if missing
//   4. State the registry: mcpp's record of its indexes, mirror and upstreams; a registry already
//      made is brought to it, one not made yet is made from it by the first operation needing it

// Streaming download-progress info for the sandbox bootstrap step (patchelf,
// ninja). cli.cppm wraps a ui::ProgressBar around this so the user sees the
// same percent / MB / s display they get for `mcpp toolchain install`.
//
// We can't use mcpp.fetcher's EventHandler here because fetcher imports
// config — the dependency would be cyclic.
using BootstrapFile             = mcpp::provider::BootstrapFile;
using BootstrapProgress         = mcpp::provider::BootstrapProgress;
using BootstrapProgressCallback = mcpp::provider::BootstrapProgressCallback;

enum class Initialization { ReadOnly, Local, Bootstrap };

// `initial_mirror`: for a fresh registry (none made and no mirror recorded), the mirror it is
// made with instead of the one inferred from where the user is; empty: inferred. Used by
// `mcpp self config --mirror X` so that the registry's first download goes to the mirror chosen.
// A registry with a mirror is changed by the provider's set_mirror.
std::expected<GlobalConfig, ConfigError> load_or_init(
    bool quiet = false,
    BootstrapProgressCallback onBootstrapProgress = {},
    std::string_view initial_mirror = {},
    Initialization initialization = Initialization::Bootstrap);

// Whether `[cache] max_size = "None"` disables the build cache in this home's
// config.toml. Reads the file without initializing the home; an invalid
// max_size is reported so a build refuses it before doing work.
std::expected<bool, std::string> machine_cache_disabled();

// Pretty-print resolved config for `mcpp env` command.
void print_env(const GlobalConfig& cfg);
std::string default_toolchain_line(const GlobalConfig& cfg);

// THE CONFIGURATION THIS HOME GIVES A RUN (`mcpp self config`, `mcpp.config`):
// mcpp's own keys and the provider they choose, each as mcpp resolved it,
// asked of the provider through the port (its handshake, its mirror). The
// provider's own record is named by its path and never shown: it holds the
// provider's install state, megabytes of it on a used home, and the paths of
// the user's projects, none of which is mcpp's configuration.
nlohmann::json configuration(const GlobalConfig& cfg);
// The same facts as `key = value` lines, the command's result on standard
// output.
void print_configuration(const nlohmann::json& data);

// The provider's collection of the registry's store (`mcpp cache gc`): what
// nothing references is removed, or with `dryRun` listed. Its exit status.
int collect_store(const GlobalConfig& cfg, bool dryRun);

// `[xlings.overrides]` of a parsed config.toml, keyed by package identity
// (`<ns>:<name>`, the namespace defaulted to `xim`): where a declared xlings
// payload comes from on this machine (mcpp#755). A pure function of the
// document, so a test reads it without a home to bootstrap.
std::expected<std::map<std::string, GlobalConfig::PayloadOverride>, std::string>
parse_payload_overrides(const mcpp::libs::toml::Document& doc);

// `[target.<triple>]` of a parsed config.toml: `sysroot` (a string, or
// `{ path, provides }` with `path` relative to the file) and `run_under`.
// Merged into `into` below what it already holds, so the user's file is read
// first and the system's fills the gaps.
std::expected<void, std::string>
parse_target_defaults(const mcpp::libs::toml::Document& doc,
                      const std::filesystem::path& file,
                      std::map<std::string, GlobalConfig::TargetDefault>& into,
                      std::vector<mcpp::manifest::platform::Override>* platforms = nullptr,
                      mcpp::manifest::platform::Override* host = nullptr);

// Normalize legacy index naming in a loaded config (exported for tests):
// org migration mcpp-community/mcpp-index -> mcpplibs/mcpp-index, index name
// mcpp-index -> mcpplibs, then name+url dedup. Order matters: URL first, so
// old-config name entries still match and legacy/default entries fold.
void canonicalize_legacy_index_names(GlobalConfig& cfg);

// M5.5: persist [toolchain].default to config.toml.
std::expected<void, ConfigError>
write_default_toolchain(const GlobalConfig& cfg, std::string_view spec);

// One `<key> = <literal>` under `[<section>]` of config.toml, the other lines
// as they were (`mcpp self config --cache-unused-days`, `--keep-days`).
std::expected<void, ConfigError>
write_config_value(const GlobalConfig& cfg, std::string_view section, std::string_view key,
                   std::string_view literal);

// Persist [toolchain].default_target ("" = host / clear).
std::expected<void, ConfigError>
write_default_target(const GlobalConfig& cfg, std::string_view targetTriple);

} // namespace mcpp::config

module :private;

import mcpplibs.mwrap.libc;
import mcpp.modgraph.glob;   // try_narrow: the one UTF-8 spelling of a path
import mcpp.libs.path_identity;
import mcpp.manifest.platform_toml;
import mcpp.provider.roots;
import mcpplibs.os.windows;
import mcpplibs.os.env;
import mcpplibs.os.fs;
import mcpp.invocation;
import mcpp.effects;
import mcpp.home.files;
import mcpp.log;
import mcpp.toolchain.triple;   // pins: the host's first run, named in a hint
import mcpp.compat.config_migration;
import mcpp.compat.project_environment;
import mcpp.pm.compat.registry;
import mcpp.provider.decision;
import mcpp.build.refusal;
import mcpp.libs.copy;

namespace libc = mcpplibs::mwrap::libc::macros;

namespace mcpp::config {

mcpp::provider::Location make_xlings_env(const GlobalConfig& cfg) {
    // A reused home is acted on in mcpp's scope (design 2026-12-18 §5.13): what mcpp installs is
    // installed there without activation, and no environment of that home changes.
    if (cfg.reused)
        return {.binary = cfg.xlingsBinary, .home = cfg.xlingsHome(), .projectDir = machine_scope(cfg), .byPath = true};
    return { cfg.xlingsBinary, cfg.xlingsHome() };
}

std::filesystem::path machine_scope(const GlobalConfig& cfg) {
    return cfg.mcppHome / "scope";
}

mcpp::provider::Location make_project_xlings_env(const GlobalConfig& cfg,
                                           const std::filesystem::path& projectDir) {
    return { cfg.xlingsBinary, cfg.xlingsHome(), projectDir / ".mcpp" };
}

mcpp::provider::Location project_file_scope(const GlobalConfig& cfg, const std::filesystem::path& declaration,
                                            const std::filesystem::path& ownerRoot) {
    mcpp::provider::Location at{.binary = cfg.xlingsBinary, .home = cfg.xlingsHome(),
                                .projectDir = declaration.parent_path()};
    // `xlings.<variant>.toml` names a variant; `xlings.toml` the project's own.
    const auto file = declaration.filename().string();
    if (file != "xlings.toml" && file.starts_with("xlings.") && file.ends_with(".toml"))
        at.variant = file.substr(7, file.size() - 7 - 5);
    at.state = cfg.reused ? at.projectDir / ".xlings" : ownerRoot / ".mcpp" / ".xlings";
    return at;
}

std::vector<std::filesystem::path>
project_xlings_data_roots(const std::filesystem::path& projectDir)
{
    auto dotMcpp = projectDir / ".mcpp";
    return {
        dotMcpp / "data",
        dotMcpp / ".xlings" / "data",
    };
}

std::filesystem::path
resolve_project_index_path(const std::filesystem::path& projectDir,
                           const mcpp::pm::IndexSpec& spec)
{
    auto source = spec.path;
    if (source.is_relative()) source = projectDir / source;
    return source.lexically_normal();
}

std::string index_location_named_twice(const std::filesystem::path& projectDir,
                                       const std::map<std::string, mcpp::pm::IndexSpec>& indices)
{
    std::map<std::filesystem::path, std::string> dirs;
    std::map<std::string, std::string> repos;
    for (auto const& [name, spec] : indices) {
        if (spec.is_builtin()) continue;
        std::string first, where;
        if (spec.is_local()) {
            const auto written = resolve_project_index_path(projectDir, spec);
            auto dir = mcpp::libs::path_identity::resolved(written);
            // `<dir>/..` normalises to `<parent>/`.
            if (!dir.has_filename() && dir.has_relative_path()) dir = dir.parent_path();
            auto [it, fresh] = dirs.try_emplace(dir, name);
            if (fresh) continue;
            const auto text = dir.generic_u8string();
            first = it->second;
            where = std::format("the directory {}", std::string(text.begin(), text.end()));
        } else {
            const auto pin = !spec.rev.empty() ? "rev " + spec.rev : !spec.tag.empty() ? "tag " + spec.tag
                           : !spec.branch.empty() ? "branch " + spec.branch : std::string("its default branch");
            auto [it, fresh] = repos.try_emplace(spec.url + "\n" + pin, name);
            if (fresh) continue;
            first = it->second;
            where = std::format("the repository {} at {}", spec.url, pin);
        }
        return std::format(
            "[indices] `{}` and `{}` name one index, {}: each of its packages would be two candidates of "
            "one name, and installing one is refused as ambiguous [index-location-named-twice]\n"
            "       Keep one name for the location: drop one entry, or, when one of them is a "
            "[workspace.indices] entry, state the index in the members that use it instead.",
            first, name, where);
    }
    return {};
}

std::filesystem::path project_index_copy(const std::filesystem::path& projectDir, std::string_view name) {
    return projectDir / ".mcpp" / "indices" / std::string(name);
}

std::string check_base_init(const GlobalConfig& cfg) {
    auto xlEnv = make_xlings_env(cfg);
    // The machine's xlings, when it is the provider.
    if (!cfg.xlingsBinary.empty() && !std::filesystem::exists(cfg.xlingsBinary))
        return std::format("the provider's xlings is missing: {}", cfg.xlingsBinary.string());

    // The provider's own environment, initialised once.
    if (!mcpp::provider::open(xlEnv)->initialized())
        return "the provider's environment is not initialized";

    // PATCHELF IS NOT ASKED FOR HERE (design 2026-11-21, offline and toolchain
    // defaults §3.3). A payload's install declares it as a build dependency and
    // the provider installs it then; mcpp itself runs it only when it packs
    // (`sandbox_patchelf`), which asks for it there. Requiring it of every
    // build refused one with the machine's toolchain and `glibc@system`, which
    // relocates nothing.
    //
    // NOR IS NINJA: mcpp runs a build's graph itself, and the program is for
    // build programs that drive another build system (2026.12.24.1).

    return {};  // all ok
}

std::filesystem::path mirror_basis_file(const std::filesystem::path& xlingsHome) {
    return xlingsHome / ".mcpp-mirror";
}

std::optional<std::string> mirror_basis(const std::filesystem::path& xlingsHome) {
    std::ifstream in(mirror_basis_file(xlingsHome), std::ios::binary);
    std::string line;
    if (!in || !std::getline(in, line) || line.empty()) return std::nullopt;
    return line;
}

void write_mirror_basis(const std::filesystem::path& xlingsHome, std::string_view mirror, std::string_view why) {
    std::ofstream(mirror_basis_file(xlingsHome), std::ios::binary | std::ios::trunc) << mirror << ": " << why << "\n";
    mcpp::log::verbose("network", std::format("mirror {}: {}", mirror, why));
}

void forget_mirror_basis(const std::filesystem::path& xlingsHome) {
    std::error_code ec;
    std::filesystem::remove(mirror_basis_file(xlingsHome), ec);
}

std::string mirror_reason(const std::filesystem::path& xlingsHome, std::string_view mirror) {
    if (mirror.empty()) return "none stated; a new home is given one";
    if (const auto basis = mirror_basis(xlingsHome); basis && basis->starts_with(std::string(mirror) + ": "))
        return basis->substr(mirror.size() + 2);
    return "stated with mcpp self config --mirror";
}

std::string describe_mirror(const std::filesystem::path& xlingsHome, std::string_view mirror) {
    if (mirror.empty()) return mirror_reason(xlingsHome, mirror);
    return std::format("{} ({})", mirror, mirror_reason(xlingsHome, mirror));
}

void check_inferred_mirror(const std::filesystem::path& xlingsHome, const mcpp::provider::Provider& provider,
                           const mcpp::provider::NetworkReport& report) {
    namespace net = mcpp::provider::network;
    const auto basis = mirror_basis(xlingsHome);
    const auto current = provider.mirror();
    if (!basis || current.empty() || !basis->starts_with(current + ": ")) return;
    bool reached = false, otherReached = false;
    for (const auto& e : report.endpoints) {
        if (e.region == current) reached |= e.reachable;
        else if (e.region == net::other(current)) otherReached |= e.reachable;
    }
    const auto chosen = net::checked(current, reached, otherReached);
    if (chosen == current) return;
    if (!provider.set_mirror(chosen)) return;
    write_mirror_basis(xlingsHome, chosen, std::format("{}; {} was not reached and {} was",
                       basis->substr(current.size() + 2), net::host(current), net::host(chosen)));
}

bool report_network(const GlobalConfig& cfg, bool quiet, bool choose) {
    const auto provider = mcpp::provider::open(make_xlings_env(cfg));
    const auto report = provider->check_network();
    if (report.status == "offline") {
        if (!quiet) mcpp::ui::status("Network", "Skipped (offline mode)");
        return false;
    }
    if (report.status != "checked") {
        if (!quiet) mcpp::ui::status("Network", std::format("Check {} (local operations remain available)", report.status));
        return true;
    }
    if (report.endpoints.empty()) {
        if (!quiet) mcpp::ui::status("Network", "No remote index sources configured");
        return false;
    }
    if (choose) check_inferred_mirror(cfg.xlingsHome(), *provider, report);
    std::size_t reached = 0;
    bool proxy = false;
    std::string missed;
    for (const auto& e : report.endpoints) {
        mcpp::log::verbose("network", std::format("{} {} {}: {}{}{}", e.resource,
            e.region.empty() ? "custom" : e.region, e.host.empty() ? "endpoint" : e.host, e.status,
            e.elapsedSeconds > 0 ? std::format(", {:.0f} ms", e.elapsedSeconds * 1000) : std::string(),
            e.proxy ? " (proxy)" : ""));
        reached += e.reachable ? 1 : 0;
        proxy |= e.proxy;
        const auto name = e.host.empty() ? e.resource : e.host;
        if (!e.reachable && missed.find(name) == std::string::npos)
            missed += (missed.empty() ? "" : ", ") + name;
    }
    const auto total = report.endpoints.size();
    if (reached == total) {
        if (!quiet) mcpp::ui::status("Network", std::format("{}/{} reachable{}", reached, total, proxy ? " (proxy)" : ""));
        return false;
    }
    mcpp::provider::network::trouble("network/unreachable",
        std::format("the network check reached {}/{} sources; not reached: {}", reached, total, missed),
        provider->mirror());
    return true;
}

void reset_registry(const GlobalConfig& cfg) {
    std::error_code ec;
    auto registry = cfg.xlingsHome();
    if (std::filesystem::exists(registry))
        std::filesystem::remove_all(registry, ec);

    // Also clear BMI and metadata caches (stale after registry reset).
    if (std::filesystem::exists(cfg.bmiCacheDir))
        std::filesystem::remove_all(cfg.bmiCacheDir, ec);
    if (std::filesystem::exists(cfg.metaCacheDir))
        std::filesystem::remove_all(cfg.metaCacheDir, ec);
}

} // namespace mcpp::config

namespace mcpp::config {

namespace t = mcpp::libs::toml;

namespace {

// The bootstrap's status lines, through the narration stream's one writer
// (design 2026-11-27 §3.11.2, point 4): standard error, never a command's
// result.
void print_status(std::string_view verb, std::string_view msg) { mcpp::ui::status(verb, msg); }

// config.toml and .xlings.json are read by every mcpp of the home: programs that
// start at once on a fresh home each write config.toml, and an in-place rewrite
// let one read a part of another's ("invalid config.toml: expected '='").
bool write_file(const std::filesystem::path& p, std::string_view content) {
    return mcpp::home::write_replacing(p, content);
}

std::string default_config_toml(std::string_view provider, const std::filesystem::path& home) {
    std::string text = R"(# mcpp global config — auto-generated; safe to edit.

[xlings]
# provider: "builtin" (mcpp's registry, written by the xlings library mcpp links) or "xlings" (this
# machine's xlings and its home, reused). Decided when this home was initialized;
# MCPP_XLINGS_PROVIDER overrides it for a run, `mcpp self init --provider` changes it.
provider = @PROVIDER@
# home: the provider's home. "xlings": the home that xlings uses; "builtin": empty, $MCPP_HOME/registry.
home     = @HOME@
# archives: directories of archives (a `mcpp fetch --to` directory, a mirror
# on a shared volume), taken by sha256 before the network and in its place
# offline. Unset: the project's [xlings] archives, else none.
# archives = ["/srv/mcpp-archives"]

[index]
default = "mcpplibs"
# auto_refresh: refresh the package index automatically when a dependency
# cannot be resolved from the local copy (never merely because time passed).
# Set false to require an explicit `mcpp index update`.
auto_refresh = true
# refresh_timeout: seconds one automatic or explicit index refresh may take.
# A refresh that exceeds it is stopped, counts as failed, and the build
# continues with the local index.
refresh_timeout = 120

[index.repos."mcpplibs"]
url      = "https://github.com/mcpplibs/mcpp-index.git"
artifact = { GLOBAL = "https://github.com/xlings-res/mcpp-index", CN = "https://gitcode.com/xlings-res/mcpp-index" }
# source = "auto"  # default: artifact first, git fallback; set "git" to force git
# xlings auto-adds xim / awesome / scode / d2x as defaults.

[cache]
# Bounds `mcpp search` and the age shown by `mcpp index status`. It is NOT
# what decides whether a build refreshes the index — see [index] auto_refresh.
search_ttl_seconds = 3600
# After a build, at most once a day, the build cache's entries (packages,
# std modules, host tools) unused for this many days are removed. 0 keeps all.
unused_days = 30
# Capacity budget for the build cache's non-std entries. After a build, at
# most once a day, entries are collected when their total passes
# high_watermark * max_size, down to low_watermark * max_size. Std modules are
# kept. max_size = 0 turns the budget off.
# A string: "Infinity" for no size budget, "None" to disable the build cache
# for this home, or a positive size such as "20GiB". The final B/b is
# case-sensitive: B is bytes, b is bits ("20Mib" is one eighth of "20MiB").
# Any other value is refused.
max_size = "20GiB"
high_watermark = 0.90
low_watermark = 0.80
# Compress package and unit payload files unused for this many days with
# zstd; a hit expands them before use. Off by default; `mcpp cache compress`
# does the same by hand.
compress = false
compress_after_days = 14

[build]
default_jobs    = 0
# A compiler starts only while the system has this much memory available; below
# it, it waits for one already running to end ("2GiB", "512MiB", or bytes).
# Unset: the project's [build] memory_threshold, else 1 GiB.
# memory_threshold = "2GiB"
# Bootstrap tools taken from PATH instead of the home's store ("ninja",
# "patchelf"). Unset: the project's [build] allow_host_tools, else none.
# allow_host_tools = ["ninja"]
# Never use the network: payloads come from the home, the download cache and
# the [xlings] archives directories. Unset: the project's [build] offline,
# else online.
# offline = true
# After a build, at most once a day, the build directories of this project that
# no configuration used for this many days are removed. 0 keeps all.
keep_days       = 3
# Publish each project's compile database at this path under its root, for a
# project whose mcpp.toml does not say ([build] compile_commands). Unset: the
# database stays in the build directory (target/<triple>/<fp>/).
# compile_commands = "compile_commands.json"
# Wait at most this long for a lock another mcpp holds, then refuse
# (lock-wait-exceeded). Unset: the project's [build] lock_wait, else wait as
# long as the holder holds. --lock-wait and MCPP_LOCK_WAIT override it.
# lock_wait = "10m"

[new]
# Version control for a project `mcpp new` creates: "git" makes a repository
# (no commit; the branch is git's), "none" makes none. A project created inside
# another project or repository gets one only with `mcpp new --vcs git`.
# vcs = "git"

[notices]
# At the end of a command that refreshed the package index, on a terminal, say
# that the index offers a newer mcpp and the command that installs it, at most
# once a week for one version (an mcpp xlings installed only). false: never;
# MCPP_UPDATE_NOTICE=0 or 1 decides for one run.
# update = true
)";
    const auto put = [&](std::string_view marker, std::string_view value) {
        if (const auto at = text.find(marker); at != std::string::npos) text.replace(at, marker.size(), value);
    };
    put("@PROVIDER@", mcpp::libs::toml::escape_string(provider));
    put("@HOME@", mcpp::libs::toml::escape_string(home.generic_string()));
    return text;
}

// ── What config.toml states reaches the registry (#634, C4; design 2026-12-18 D24) ──────────
//
// Every run states the registry's indexes, in order, as config.toml has them: an index mcpp owns
// with its places, and every `[index.repos.<name>]` table (a consumer's CI points `xim` at a
// checkout of an unmerged recipe branch). The linked libxlings writes them; an index a statement
// no longer names is no longer read, so a table that leaves config.toml takes its redirection with
// it. Each table that changes is said in one line, and one that left in one line: mcpp's record of
// the tables it stated, beside the registry (`.mcpp-index-overrides.json`).
namespace {

std::filesystem::path index_override_record(const std::filesystem::path& registry) {
    return registry / ".mcpp-index-overrides.json";
}

std::optional<nlohmann::json> read_json_file(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) return std::nullopt;
    auto doc = nlohmann::json::parse(in, nullptr, false);
    if (doc.is_discarded()) return std::nullopt;
    return doc;
}

bool write_json_file(const std::filesystem::path& path, const nlohmann::json& doc) {
    return write_file(path, doc.dump(2) + "\n");
}

nlohmann::json index_repo_entry(const IndexRepo& r) {
    nlohmann::json e = { {"name", r.name}, {"url", r.url} };
    if (!r.artifact.empty() && !r.artifactCn.empty())
        e["artifact"] = { {"GLOBAL", r.artifact}, {"CN", r.artifactCn} };
    else if (!r.artifact.empty())
        e["artifact"] = r.artifact;
    if (!r.source.empty())   e["source"] = r.source;
    if (!r.dir.empty())      e["dir"] = r.dir.generic_string();
    if (!r.store.empty())    e["store"] = r.store.generic_string();
    return e;
}

std::string describe_index_repo(const IndexRepo& r) {
    return std::format("{} -> {} ([index.repos.{}] in config.toml)", r.name, r.url, r.name);
}

// What the line of a changed table adds where the home holds data of that index: they are of the source stated
// before, and a refresh replaces them. A home without data fetches them from where the table says.
std::string_view read_after_refresh(const GlobalConfig& cfg, const mcpp::provider::Provider& provider,
                                    std::string_view name) {
    std::error_code ec;
    const bool held = mcpp::provider::layout().is_provider_index(name)
        ? provider.official_index_status(0).present
        : std::filesystem::exists(cfg.mcppHome / "indices" / name / "pkgs", ec);
    return held ? ", read from the next `mcpp index update` on" : "";
}

// The tables stated, by name; a record an earlier mcpp wrote kept `{previous, written}`.
nlohmann::json stated_tables(const std::filesystem::path& registry) {
    auto record = read_json_file(index_override_record(registry)).value_or(nlohmann::json::object());
    if (!record.is_object()) return nlohmann::json::object();
    for (auto it = record.begin(); it != record.end(); ++it)
        if (it.value().is_object() && it.value().contains("written")) it.value() = it.value()["written"];
    return record;
}

} // namespace

// mcpp's scope in a reused home (design 2026-12-18 §5.13): its declaration states mcpp's own
// indexes with their places in mcpp's home; a table of config.toml that redirects one of the
// provider's indexes is that home's to state, and is said not to apply.
void state_scope(const GlobalConfig& cfg) {
    std::vector<mcpp::provider::SeedRepo> repos;
    for (auto& r : cfg.indexRepos) {
        if (mcpp::provider::layout().is_provider_index(r.name)) {
            if (r.fromConfig)
                mcpp::diag::warning("upstream-not-applicable", std::format(
                    "[index.repos.{}] in config.toml is not used: the provider is the machine's xlings, whose "
                    "home states its own index {}", r.name, r.name),
                    "state it in that home (xlings config), or use mcpp's own registry: "
                    "mcpp self init --provider builtin");
            continue;
        }
        repos.push_back({ r.name, r.url, r.artifact, r.source, r.artifactCn, r.dir, r.store });
    }
    mcpp::provider::open(make_xlings_env(cfg))->seed(repos, {});
}

// The data an index of mcpp's own kept where the provider keeps an index's (<registry>/data/<name>),
// moved once to the place config.toml gives it: a rename on one filesystem, a copy and a removal
// across two. An earlier mcpp's registry holds it there until its first run of this one (916); the
// provider states the new place and never moves what is at the old (measured: the place was
// recorded and the index data stayed, so the index was fetched again).
void adopt_legacy_index_data(const std::filesystem::path& registry, std::span<const mcpp::provider::SeedRepo> repos) {
    for (const auto& r : repos) {
        if (r.dir.empty()) continue;
        std::error_code ec;
        const auto old = registry / "data" / r.name;
        if (!std::filesystem::is_directory(old, ec) || std::filesystem::exists(r.dir, ec)) continue;
        std::filesystem::create_directories(r.dir.parent_path(), ec);
        std::filesystem::rename(old, r.dir, ec);
        if (!ec) continue;
        ec.clear();
        ec = mcpp::libs::copy::tree(old, r.dir);
        if (!ec) std::filesystem::remove_all(old, ec);
        else std::filesystem::remove_all(r.dir, ec);
    }
}

void state_registry(const GlobalConfig& cfg, std::string_view initialMirror, bool quiet) {
    const auto registry = cfg.xlingsHome();
    const auto provider = mcpp::provider::open(make_xlings_env(cfg));
    std::error_code ec;
    // Fresh: no registry, and no mirror recorded for the one to be made.
    const bool fresh = !std::filesystem::exists(provider->config_file(), ec) && provider->mirror().empty();

    std::vector<mcpp::provider::SeedRepo> repos;
    repos.reserve(cfg.indexRepos.size());
    for (auto& r : cfg.indexRepos)
        repos.push_back({ r.name, r.url, r.artifact, r.source, r.artifactCn, r.dir, r.store });

    // THE MIRROR, CHOSEN ONCE (design 2026-11-27 §3.13.2, items 3 to 6): by where the user is --
    // CN for mainland China, GLOBAL otherwise -- and recorded as inferred, which the first check of
    // the network may correct. An explicit --mirror is written as given and is never corrected.
    std::string mirror;
    if (fresh && initialMirror.empty()) {
        const auto at = mcpp::provider::network::this_machine();
        mirror = mcpp::provider::network::prior(at);
        write_mirror_basis(registry, mirror, mcpp::provider::network::basis(at));
    } else if (fresh) {
        mirror = std::string(initialMirror);
        forget_mirror_basis(registry);
    }

    const auto before = stated_tables(registry);
    nlohmann::json now = nlohmann::json::object();
    for (auto const& r : cfg.indexRepos) {
        if (!r.fromConfig) continue;
        if (r.name == "mcpplibs" && r.url == kMcpplibsIndexUrl) continue;  // the default
        now[r.name] = index_repo_entry(r);
        if (!quiet && (!before.contains(r.name) || before[r.name] != now[r.name]))
            print_status("Index", std::format("{}{}", describe_index_repo(r), read_after_refresh(cfg, *provider, r.name)));
    }
    if (!quiet)
        for (auto it = before.begin(); it != before.end(); ++it)
            if (!now.contains(it.key()))
                print_status("Index", std::format("{} is no longer redirected (its [index.repos.{}] table is no "
                                                  "longer in config.toml){}", it.key(), it.key(),
                                                  read_after_refresh(cfg, *provider, it.key())));

    adopt_legacy_index_data(registry, repos);
    provider->seed(repos, mirror);

    if (before != now) {
        if (now.empty()) std::filesystem::remove(index_override_record(registry), ec);
        else (void)write_json_file(index_override_record(registry), now);
    }
    // A registry from before 2026.12.4.1 states `auto`, which xlings reads as no region (GitHub
    // first): it is inferred as a new registry's is, once.
    if (!fresh && provider->mirror() == "auto") {
        const auto at = mcpp::provider::network::this_machine();
        const auto inferred = mcpp::provider::network::prior(at);
        if (provider->set_mirror(inferred))
            write_mirror_basis(registry, inferred, mcpp::provider::network::basis(at) + "; was auto");
    }
}

// Migration helpers delegated to mcpp.compat.config_migration.
// canonicalize_legacy_index_names is exported (declared above, defined after
// this helper namespace) so its ordering rules stay under unit test.

// Xlings binary acquisition delegated to mcpp.fallback.xlings_binary.

// Run `xlings self init` against the sandbox to create the standard
// directory layout (subos/default/{bin,lib,usr,generations}, data/, config/,
// shell profiles, and the empty workspace .xlings.json). Idempotent.
//
// TODO(xlings-upstream): Once xlings ships a `xlings sandbox bootstrap` /
// `xlings self init --copy-self-bin` API that does init + binary placement
// + patchelf in one shot, this function and ensure_sandbox_xlings_binary +
// ensure_sandbox_patchelf below can collapse into a single call.
// The machine's statements of the keys that hold for a whole run (SPEC-004
// §2, `mcpp::effects::state_key`): `[build] offline`, `[build]
// allow_host_tools`, `[xlings] archives`.
void state_machine_keys(const GlobalConfig& cfg) {
    using mcpp::effects::Tier;
    if (cfg.offline)
        mcpp::effects::state_key("MCPP_OFFLINE", Tier::Machine, *cfg.offline ? "1" : "0",
                                 "config.toml [build] offline");
    if (cfg.allowHostToolsStated) {
        std::string joined;
        for (auto const& t : cfg.allowHostTools) joined += (joined.empty() ? "" : ",") + t;
        mcpp::effects::state_key("MCPP_ALLOW_HOST_TOOLS", Tier::Machine, joined.empty() ? "none" : joined,
                                 "config.toml [build] allow_host_tools");
    }
    if (cfg.archivesStated)
        mcpp::effects::state_key("MCPP_ARCHIVES", Tier::Machine, mcpplibs::os::env::join_list(cfg.archives),
                                 "config.toml [xlings] archives");
}

void ensure_sandbox_init(const GlobalConfig& cfg, bool quiet) noexcept {
    // A reused home is made and upgraded by its xlings, never by mcpp (design 2026-12-18 §5.13).
    if (cfg.reused) return;
    mcpp::provider::open(make_xlings_env(cfg))->ensure_initialized(quiet);
}

// Bootstrap install: delegated to mcpp.xlings module.

void ensure_sandbox_ninja(const GlobalConfig& cfg, bool quiet,
                          const BootstrapProgressCallback& cb) noexcept
{
    mcpp::provider::open(make_xlings_env(cfg))->ensure_ninja(quiet, cb);
}

void ensure_sandbox_patchelf(const GlobalConfig& cfg, bool quiet,
                              const BootstrapProgressCallback& cb) noexcept
{
    mcpp::provider::open(make_xlings_env(cfg))->ensure_patchelf(quiet, cb);
}

} // namespace

void canonicalize_legacy_index_names(GlobalConfig& cfg) {
    if (cfg.defaultIndex == "mcpp-index")
        cfg.defaultIndex = "mcpplibs";

    std::vector<IndexRepo> normalized;
    for (auto r : cfg.indexRepos) {
        // ① Org migration first — later steps (name match, dedup) key on the
        // canonical URL, so legacy entries fold instead of surviving as dupes.
        if (r.url == kMcpplibsIndexUrlLegacy)
            r.url = std::string(kMcpplibsIndexUrl);
        // ② Legacy index name. The URL condition keeps a user's unrelated
        // repo that happens to be named "mcpp-index" untouched.
        if (r.name == "mcpp-index" && r.url == kMcpplibsIndexUrl)
            r.name = "mcpplibs";
        // ③ In-memory artifact default for the official index (#269): heals
        // configs written by pre-artifact templates on every load without
        // text surgery on user-editable config.toml. `source = "git"` is the
        // explicit opt-out; a user-set artifact base always wins.
        if (r.url == kMcpplibsIndexUrl && r.artifact.empty() && r.source != "git")
            r.artifact = std::string(kMcpplibsIndexArtifact);
        // The CN half of the default (#648 A6), for a configuration written
        // before it existed. Only when the GLOBAL base is the default one: a
        // user's own artifact base has no mirror mcpp knows of.
        if (r.url == kMcpplibsIndexUrl && r.artifact == kMcpplibsIndexArtifact
            && r.artifactCn.empty())
            r.artifactCn = std::string(kMcpplibsIndexArtifactCn);
        bool duplicate = std::any_of(normalized.begin(), normalized.end(),
            [&](const IndexRepo& existing) {
                return existing.name == r.name && existing.url == r.url;
            });
        if (!duplicate) normalized.push_back(std::move(r));
    }
    cfg.indexRepos = std::move(normalized);
}

std::expected<void, std::string>
parse_target_defaults(const mcpp::libs::toml::Document& doc,
                      const std::filesystem::path& file,
                      std::map<std::string, GlobalConfig::TargetDefault>& into,
                      std::vector<mcpp::manifest::platform::Override>* platforms,
                      mcpp::manifest::platform::Override* host) {
    namespace mp = mcpp::manifest::platform;
    // What the reader warns of (an unknown key, SPEC-013 §18.1), said when the reader is done, on
    // every path out of this function. The configuration is read by every prepare; mcpp.diag says
    // a text once per process.
    struct Said {
        const std::filesystem::path& file;
        std::vector<std::string> warnings;
        ~Said() {
            for (auto const& w : warnings)
                mcpp::diag::warning("config", std::format("{}: {}", file.string(), w));
        }
    } said{ file, {} };
    const mp::Reader reader{file, mp::Tier::Config, &said.warnings};
    // `[host]`: the platform of this machine's host graph (SPEC-013 §6.1). A
    // nearer file's choice stands.
    if (auto* ht = doc.get_table("host"); ht && host && !host->platformSet) {
        auto ov = reader.override_(*ht, "");
        if (!ov) return std::unexpected(std::format("{} {}", file.string(), ov.error()));
        *host = std::move(*ov);
    }
    auto* tt = doc.get_table("target");
    if (!tt) return {};
    std::vector<mp::Override> ours;
    for (auto const& [triple, body] : *tt) {
        if (!body.is_table())
            return std::unexpected(std::format(
                "{} [target.{}] must be a table with `sysroot` and/or `run_under`",
                file.string(), triple));
        auto& d = into[triple];
        // The platform keys (SPEC-013 §5.2), read by the reader a manifest uses.
        bool platformKeys = false;
        for (auto k : mp::kOverrideKeys) platformKeys |= body.as_table().contains(k);
        platformKeys |= body.as_table().contains("runner") || body.as_table().contains("runners");
        if (platformKeys && platforms) {
            auto ov = reader.override_(body.as_table(), triple);
            if (!ov) return std::unexpected(std::format("{} {}", file.string(), ov.error()));
            ours.push_back(std::move(*ov));
        }
        for (auto const& [k, v] : body.as_table()) {
            if (std::ranges::find(mp::kOverrideKeys, k) != std::end(mp::kOverrideKeys)
                || k == "runner" || k == "runners")
                continue;
            if (k == "sysroot") {
                if (d.sysrootDeclared) continue;   // a nearer file said it
                std::string text;
                std::vector<std::string> provides;
                if (v.is_string()) {
                    text = v.as_string();
                } else if (v.is_table()) {
                    std::string path;
                    for (auto const& [tk, tv] : v.as_table()) {
                        if (tk == "path" && tv.is_string()) path = tv.as_string();
                        else if (tk == "provides" && tv.is_array()) {
                            for (auto const& el : tv.as_array())
                                if (el.is_string()) provides.push_back(el.as_string());
                        } else
                            return std::unexpected(std::format(
                                "{} [target.{}].sysroot: '{}' is not a key of a sysroot table; "
                                "the keys are `path` and `provides`", file.string(), triple, tk));
                    }
                    if (path.empty())
                        return std::unexpected(std::format(
                            "{} [target.{}].sysroot is a table without `path`", file.string(), triple));
                    std::filesystem::path p(path);
                    if (path == "~" || path.starts_with("~/"))
                        if (auto h = mcpp::invocation::get((mcpplibs::os::host() == mcpplibs::os::platform::windows) ? "USERPROFILE" : "HOME"))
                            p = std::filesystem::path(*h) / (path.size() > 2 ? path.substr(2) : std::string{});
                    if (p.is_relative()) p = file.parent_path() / p;
                    text = "path:" + p.lexically_normal().generic_string();
                } else {
                    return std::unexpected(std::format(
                        "{} [target.{}].sysroot must be a string or {{ path = \"<dir>\" }}",
                        file.string(), triple));
                }
                d.sysroot = std::move(text);
                d.sysrootProvides = std::move(provides);
                d.sysrootDeclared = true;
                d.sysrootLine = static_cast<int>(v.position.line);
                d.sysrootFile = file;
            } else if (k == "run_under") {
                if (!d.runUnder.empty()) continue;
                if (!v.is_array())
                    return std::unexpected(std::format(
                        "{} [target.{}].run_under must be an array of strings", file.string(), triple));
                for (auto const& el : v.as_array()) {
                    if (!el.is_string())
                        return std::unexpected(std::format(
                            "{} [target.{}].run_under must contain only strings", file.string(), triple));
                    d.runUnder.push_back(el.as_string());
                }
                d.runUnderLine = static_cast<int>(v.position.line);
                d.runUnderFile = file;
            } else {
                return std::unexpected(std::format(
                    "{} [target.{}]: '{}' is not a key of a machine's target defaults; "
                    "the keys are `sysroot`, `run_under` and the platform's: platform, layers, "
                    "tools, carrier, link, runner, runners (everything else about a target "
                    "belongs in the project's mcpp.toml)", file.string(), triple, k));
            }
        }
    }
    // The file read first is the nearer one; a later override applies later,
    // so the nearer file's tables go after those already held.
    if (platforms) platforms->insert(platforms->begin(), ours.begin(), ours.end());
    return {};
}

// A MACHINE FILE KEEPS THE READING OF EARLIER RELEASES (mcpp#1043). TOML 1.0 refuses a key
// written twice; releases before 2026.12.6.1 read the later definition, and `[index]
// auto_refresh = false` appended to the default file, as docs/05 states the key, is such a
// file. Refusing it would stop every command, `self doctor` too, so the later definition is
// read and the file is reported (once a process, as diag prints a fact).
std::expected<mcpp::libs::toml::Document, mcpp::libs::toml::ParseError>
read_machine_toml(std::string_view text, const std::filesystem::path& file) {
    namespace t = mcpp::libs::toml;
    auto strict = t::parse(text);
    if (strict) return strict;
    auto later = t::parse(text, {.duplicates = t::Duplicates::last});
    if (!later) return strict;
    mcpp::diag::warning("config", std::format("{}: {}; the later definition is read, as earlier releases read it",
                                              file.string(), strict.error().message),
                        "keep one of the two definitions");
    return later;
}

std::expected<bool, std::string> machine_cache_disabled() {
    std::error_code ec;
    const auto config = mcpp::home::root() / "config.toml";
    if (!std::filesystem::exists(config, ec)) return false;
    const auto text = mcpp::home::read_whole(config);
    if (!text) return false;
    auto doc = read_machine_toml(*text, config);
    if (!doc) return false;   // the full load reports a parse error
    if (!doc->contains("cache.max_size")) return false;
    const auto* value = doc->get("cache.max_size");
    if (!value || !value->is_string())
        return std::unexpected(std::format(
            "{}: [cache] max_size must be a string: \"Infinity\", \"None\", or a size such as \"20GiB\"",
            config.string()));
    const auto policy = mcpp::libs::cache_size::parse(value->as_string());
    if (!policy)
        return std::unexpected(std::format("{}: {}", config.string(), policy.error()));
    return policy->kind == mcpp::libs::cache_size::Kind::Disabled;
}

std::expected<std::map<std::string, GlobalConfig::PayloadOverride>, std::string>
parse_payload_overrides(const mcpp::libs::toml::Document& doc) {
    std::map<std::string, GlobalConfig::PayloadOverride> out;
    auto* ot = doc.get_table("xlings.overrides");
    if (!ot) return out;
    for (auto const& [key, val] : *ot) {
        GlobalConfig::PayloadOverride o;
        o.line = static_cast<int>(val.position.line);
        if (val.is_string()) {
            o.value = val.as_string();
        } else if (val.is_table()) {
            for (auto const& [k, v] : val.as_table()) {
                if ((k != "program" && k != "root" && k != "version") || !v.is_string())
                    return std::unexpected(std::format(
                        "config.toml [xlings.overrides] {}: '{}' is not a key of an "
                        "override; an override is a path, or a table of `program` "
                        "or `root` and an optional `version`", key, k));
                if (k == "version") o.version = v.as_string();
                else { o.kind = k; o.value = v.as_string(); }
            }
        }
        if (o.value.empty())
            return std::unexpected(std::format(
                "config.toml [xlings.overrides] {}: expected a path, or a table "
                "naming `program` or `root`", key));
        // The identity, as the manifest and the address set spell it: a key
        // without a namespace names the `xim` package, and a version in the key
        // is dropped -- an override states where a package comes from, not
        // which version of it is wanted.
        auto colon = key.find(':');
        std::string ident = colon == std::string::npos ? "xim:" + key : key;
        if (auto at = ident.find('@'); at != std::string::npos) ident.resize(at);
        out.insert_or_assign(std::move(ident), std::move(o));
    }
    return out;
}

std::expected<GlobalConfig, ConfigError> load_or_init(
    bool quiet,
    BootstrapProgressCallback onBootstrapProgress,
    std::string_view initial_mirror,
    Initialization initialization)
{
    GlobalConfig cfg;

    // 1. Resolve paths (mcpp.home is the single resolver — #311)
    cfg.mcppHome      = mcpp::home::root();
    cfg.binDir        = cfg.mcppHome / "bin";
    cfg.registryDir   = cfg.mcppHome / "registry";
    cfg.bmiCacheDir   = mcpp::home::cache_root();
    cfg.metaCacheDir  = cfg.mcppHome / "cache";
    cfg.logDir        = cfg.mcppHome / "log";
    cfg.configFile    = cfg.mcppHome / "config.toml";

    // 1b. The home is part of every toolchain path a build writes into
    // build.ninja and compile_commands.json, which are UTF-8 text. A home with
    // no UTF-8 spelling -- a Windows account name the ANSI code page of an
    // older host renders in its own bytes, or a POSIX name that is not UTF-8 --
    // let toolchains install and then failed every build with an internal JSON
    // exception (#693, F-693f). It is refused before anything is written there.
    if (!mcpp::modgraph::try_narrow(cfg.mcppHome)) {
        return std::unexpected(ConfigError{std::format(
            "the mcpp home '{}' has no UTF-8 spelling.\n"
            "       {}\n"
            "       Set MCPP_HOME to a directory whose path has one.",
            mcpp::modgraph::escaped_spelling(cfg.mcppHome),
            mcpp::modgraph::no_utf8_spelling_reason())});
    }

    // 2. Create directory tree
    std::error_code ec;
    // `--deny init-mcpp-home` (design 2026-10-26 §5.5): a home that holds no
    // configuration yet is not set up, and the caller said not to.
    if (initialization != Initialization::ReadOnly
        && !std::filesystem::exists(cfg.configFile, ec)
        && mcpp::effects::effect_denied("init-mcpp-home")) {
        mcpp::effects::note_effect_refused("init-mcpp-home", cfg.mcppHome.generic_string());
        return std::unexpected(ConfigError{std::format(
            "effect denied: init-mcpp-home -- {} is not set up yet, and the caller denied "
            "creating it (--deny init-mcpp-home)", cfg.mcppHome.generic_string())});
    }
    if (initialization != Initialization::ReadOnly) {
        for (auto& d : { cfg.binDir, cfg.registryDir, cfg.bmiCacheDir,
                         cfg.metaCacheDir, cfg.logDir }) {
            std::filesystem::create_directories(d, ec);
            if (ec) return std::unexpected(ConfigError{
                std::format("cannot create '{}': {}", d.string(), ec.message())});
        }
        mcpp::log::Config logCfg;
        logCfg.logDir = cfg.logDir;
        mcpp::log::init(logCfg);
    }

    // 3. Seed config.toml if missing, with the provider decided once (design 2026-12-18 D22): the one
    // the run states (MCPP_XLINGS_PROVIDER), else the machine's xlings when it can be reused, else
    // the builtin registry. An xlings that was found and is not reused is said once, with why.
    bool fresh_config = !std::filesystem::exists(cfg.configFile);
    std::string seededProvider(mcpp::provider::decision::kBuiltin);
    std::filesystem::path seededHome;
    if (fresh_config) {
        const auto stated = mcpp::invocation::get("MCPP_XLINGS_PROVIDER");
        if (stated && (*stated == mcpp::provider::decision::kBuiltin || *stated == mcpp::provider::decision::kXlings)) {
            seededProvider = *stated;
            if (*stated == mcpp::provider::decision::kXlings)
                seededHome = mcpp::invocation::get("MCPP_XLINGS_HOME").value_or("");
        } else if (!stated && initialization != Initialization::ReadOnly) {
            auto decided = mcpp::provider::decision::decide();
            seededProvider = decided.provider;
            seededHome = decided.home;
            if (!decided.why.empty())
                mcpp::diag::note("provider-not-adopted", std::format(
                    "{}; this home uses mcpp's own registry. To reuse that xlings once it can be: "
                    "mcpp self init --provider xlings", decided.why));
        }
    }
    if (initialization != Initialization::ReadOnly) {
        if (fresh_config) write_file(cfg.configFile, default_config_toml(seededProvider, seededHome));
        else mcpp::compat::migrate_config_toml_index_names(cfg.configFile);
    }

    // 4. Load config.toml
    // Read as a writer leaves it (read_whole): another mcpp may be replacing it.
    const auto configText = fresh_config ? std::optional<std::string>(default_config_toml(seededProvider, seededHome))
                                         : mcpp::home::read_whole(cfg.configFile);
    if (!configText)
        return std::unexpected(ConfigError{std::format("invalid config.toml: cannot open '{}'", cfg.configFile.string())});
    auto doc = read_machine_toml(*configText, cfg.configFile);
    if (!doc) {
        return std::unexpected(ConfigError{
            std::format("invalid config.toml: {}", doc.error().message)});
    }

    // COMPAT(config-xlings-binary): the xlings program mcpp ran against its registry. The registry is
    // written by the libxlings mcpp links (design 2026-12-18 D4); "bundled", the value every
    // configuration mcpp wrote states, meant that one and needs no word.
    if (auto binary = doc->get_string("xlings.binary"); binary && *binary != "bundled") {
        const auto* row = mcpp::pm::compat::find_deprecation("config-xlings-binary");
        mcpp::pm::compat::record_use("config-xlings-binary", cfg.configFile.generic_string(), "[xlings] binary", true);
        mcpp::diag::warning("config/deprecated", std::format(
            "{}: [xlings] binary = \"{}\" is {} and is ignored: the registry is mcpp's own. "
            "To use this machine's xlings and its home instead: {}",
            cfg.configFile.string(), *binary, mcpp::pm::compat::deprecation_clause(*row), row->canonical));
    }
    // COMPAT(vendored-xlings-env): an xlings program run instead of mcpp's own.
    if (auto vendored = mcpp::invocation::get("MCPP_VENDORED_XLINGS"); vendored && !vendored->empty()) {
        const auto* row = mcpp::pm::compat::find_deprecation("vendored-xlings-env");
        mcpp::pm::compat::record_use("vendored-xlings-env", "the environment", "MCPP_VENDORED_XLINGS", true);
        mcpp::diag::warning("config/deprecated", std::format(
            "MCPP_VENDORED_XLINGS is {} and is ignored. To use this machine's xlings and its home: {}",
            mcpp::pm::compat::deprecation_clause(*row), row->canonical));
    }
    // [xlings] provider (design 2026-12-18 D22, §5.13): the run's statement, then this file. A home
    // initialized before the key existed is the builtin registry's, and records it.
    const auto providerInFile = doc->get_string("xlings.provider");
    if (auto stated = mcpp::invocation::get("MCPP_XLINGS_PROVIDER")) cfg.xlingsProvider = *stated;
    else if (providerInFile) cfg.xlingsProvider = *providerInFile;
    if (cfg.xlingsProvider != mcpp::provider::decision::kBuiltin && cfg.xlingsProvider != mcpp::provider::decision::kXlings)
        return std::unexpected(ConfigError{std::format(
            "[xlings] provider = \"{}\" is neither \"builtin\" nor \"xlings\" ({})",
            cfg.xlingsProvider, mcpp::invocation::get("MCPP_XLINGS_PROVIDER") ? "MCPP_XLINGS_PROVIDER" : cfg.configFile.string())});
    if (!providerInFile && !fresh_config && initialization != Initialization::ReadOnly)
        (void)write_config_value(cfg, "xlings", "provider", "\"builtin\"");
    cfg.reused = cfg.xlingsProvider == mcpp::provider::decision::kXlings;
    // The file's `home` is the reused xlings' home where the file's provider is "xlings": a run that
    // states the builtin registry instead (MCPP_XLINGS_PROVIDER=builtin, `self init --provider
    // builtin`, the way out of every failure of that xlings) does not read it as a registry's place.
    const bool fileHomeIsReused = providerInFile == mcpp::provider::decision::kXlings && !cfg.reused;
    std::string statedHome = mcpp::invocation::get("MCPP_XLINGS_HOME").value_or(
        fileHomeIsReused ? std::string{} : doc->get_string("xlings.home").value_or(""));
    if (cfg.reused) {
        // THE MACHINE'S XLINGS, CHECKED ON EVERY RUN (D22, D25): its program, its handshake against
        // the requirement table (cached by the program's identity), its home. Not available is an
        // error: falling back to the registry would move every payload without anyone deciding.
        const std::filesystem::path home = statedHome;
        if (auto why = mcpp::provider::decision::unavailable(home); !why.empty()) {
            mcpp::build::refusal::record(mcpp::build::refusal::Code::ProviderUnavailable);
            return std::unexpected(ConfigError{std::format(
                "the provider of this home is the machine's xlings, and it cannot serve mcpp: {} "
                "[provider-unavailable]\n"
                "       Update or reinstall xlings, or use mcpp's own registry: mcpp self init --provider builtin "
                "(for one run: MCPP_XLINGS_PROVIDER=builtin)", why)});
        }
        cfg.xlingsHomeOverride = home;
        cfg.xlingsBinary = mcpp::provider::decision::program_of(home);
        statedHome.clear();
    }
    mcpp::provider::network::mirror_owned_by_xlings(cfg.reused);
    if (!statedHome.empty()) {
        cfg.xlingsHomeOverride = statedHome;
        // The registry is mcpp's (design 2026-10-16 §12, D10): a provider
        // home mcpp did not make -- one whose configuration names none of
        // mcpp's indices -- is somebody else's, and reusing it is what an
        // upstream is for. `mcpp-index` is the name an earlier mcpp gave it
        // (COMPAT(internal:legacy-index-name)).
        if (const auto served = mcpp::provider::layout().indices_of(cfg.xlingsHomeOverride); !served.empty()) {
            const bool mcpps = std::ranges::any_of(served, [](const std::string& name) {
                return name == "mcpplibs" || name == "mcpp-index";
            });
            if (!mcpps)
                return std::unexpected(ConfigError{std::format(
                    "[xlings] home = \"{}\" is a home mcpp did not make; to reuse its packages, name it as "
                    "an upstream instead: [xlings] upstream = [\"{}\"]",
                    cfg.xlingsHomeOverride.string(), cfg.xlingsHomeOverride.string())});
        }
    }
    cfg.defaultIndex   = doc->get_string("index.default").value_or("mcpplibs");
    cfg.indexAutoRefresh = doc->get_bool("index.auto_refresh").value_or(true);
    if (auto t = doc->get_int("index.refresh_timeout"); t && *t > 0)
        cfg.indexRefreshTimeoutSeconds = *t;
    mcpp::provider::set_index_refresh_timeout(std::chrono::seconds{cfg.indexRefreshTimeoutSeconds});
    cfg.searchTtlSeconds = doc->get_int("cache.search_ttl_seconds").value_or(3600);
    cfg.cacheUnusedDays  = doc->get_int("cache.unused_days").value_or(30);
    if (doc->contains("cache.max_size")) {
        const auto* value = doc->get("cache.max_size");
        if (!value || !value->is_string())
            return std::unexpected(ConfigError{std::format(
                "{}: [cache] max_size must be a string: \"Infinity\", \"None\", or a size such as \"20GiB\"",
                cfg.configFile.string())});
        const auto policy = mcpp::libs::cache_size::parse(value->as_string());
        if (!policy)
            return std::unexpected(ConfigError{std::format(
                "{}: {}", cfg.configFile.string(), policy.error())});
        cfg.cacheDisabled = policy->kind == mcpp::libs::cache_size::Kind::Disabled;
    }
    cfg.buildKeepDays    = doc->get_int("build.keep_days").value_or(3);
    cfg.updateNotice     = doc->get_bool("notices.update").value_or(true);
    cfg.defaultJobs    = doc->get_int("build.default_jobs").value_or(0);
    if (auto v = doc->get_string_array("build.allow_host_tools")) {
        cfg.allowHostTools = *v;
        cfg.allowHostToolsStated = true;
    }
    if (auto v = doc->get_bool("build.offline")) cfg.offline = *v;
    if (auto v = doc->get_string_array("xlings.archives")) {
        for (auto const& d : *v) {
            const std::filesystem::path p = d;
            cfg.archives.push_back(p.is_absolute() ? p : (cfg.configFile.parent_path() / p).lexically_normal());
        }
        cfg.archivesStated = true;
    }
    if (auto v = doc->get_string("build.memory_threshold")) cfg.memoryThreshold = *v;
    else if (auto n = doc->get_int("build.memory_threshold")) cfg.memoryThreshold = std::to_string(*n);
    cfg.compileCommands = doc->get_string("build.compile_commands").value_or("");
    // The machine's tier of the wait limit (design 2026-11-27 §3.7.2).
    if (auto v = doc->get_string("build.lock_wait")) {
        if (auto limit = mcpp::home::parse_wait(*v))
            mcpp::home::state_wait_limit(mcpp::home::WaitSource::Machine, limit, "[build] lock_wait in config.toml");
        else
            mcpp::diag::warning("config", std::format("{}: ignoring [build] lock_wait = \"{}\", which is "
                                                      "not a duration (\"30s\", \"2m\", \"0\")",
                                                      cfg.configFile.string(), *v));
    }
    cfg.defaultToolchain = doc->get_string("toolchain.default").value_or("");
    cfg.defaultTarget    = doc->get_string("toolchain.default_target").value_or("");
    // The system-level configuration (design 2026-10-16 §8.1, §9): what an
    // administrator states for every user, below what the user states.
    cfg.systemHome = mcpp::home::is_system_home(cfg.mcppHome);
    std::optional<mcpp::libs::toml::Document> systemDoc;
    if (const auto sysFile = mcpp::home::system_config_file(); std::filesystem::exists(sysFile, ec))
        if (auto text = mcpp::home::read_whole(sysFile))
            if (auto sys = read_machine_toml(*text, sysFile)) systemDoc = std::move(*sys);
    if (cfg.defaultToolchain.empty() && systemDoc) {
        cfg.defaultToolchain = systemDoc->get_string("toolchain.default").value_or("");
        if (cfg.defaultTarget.empty())
            cfg.defaultTarget = systemDoc->get_string("toolchain.default_target").value_or("");
    }
    {
        auto declared = doc->get_string_array("xlings.upstream");
        if (!declared && systemDoc) declared = systemDoc->get_string_array("xlings.upstream");
        // A reused home's layering is its own, and xlings states that a home with upstreams has no
        // system layer (design 2026-12-18 §5.13): an upstream of mcpp's is the registry's only.
        if (cfg.reused && declared && !declared->empty()) {
            mcpp::diag::warning("upstream-not-applicable", std::format(
                "[xlings] upstream is not used: the provider is the machine's xlings, whose home {} has "
                "its own layering", cfg.xlingsHome().string()),
                "remove [xlings] upstream, or use mcpp's own registry: mcpp self init --provider builtin");
            declared.reset();
        }
        for (auto entry : declared.value_or(std::vector<std::string>{})) {
            std::filesystem::path dir = entry;
            if (entry == "~" || entry.starts_with("~/"))
                if (auto h = mcpp::invocation::get((mcpplibs::os::host() == mcpplibs::os::platform::windows) ? "USERPROFILE" : "HOME"))
                    dir = std::filesystem::path(*h) / (entry.size() > 2 ? entry.substr(2) : std::string{});
            dir = dir.lexically_normal();
            std::error_code ec;
            // A Luban system's /xlings is its store, wherever its xlings put it
            // (the home that made it, for a system made on a host).
            if (dir == "/xlings" && !std::filesystem::is_directory(dir, ec))
                if (auto store = mcpp::provider::layout().system_home("/"); !store.empty()) dir = store;
            if (!dir.is_absolute() || !std::filesystem::is_directory(dir, ec)) {
                // Fewer packages reused than asked for: said, not hidden.
                mcpp::diag::degraded("xlings/upstream", std::format("[xlings] upstream {} is not a directory", entry),
                                     "this run does not reuse it");
                continue;
            }
            // The trust boundary (§8.2): another user's home is code that
            // user can replace at any time.
            if (auto why = mcpp::home::untrusted_because(dir); !why.empty())
                return std::unexpected(ConfigError{std::format(
                    "[xlings] upstream {}: not used, {}; an upstream belongs to this user or to the system "
                    "and only its owner can change it", dir.string(), why)});
            if (mcpp::provider::layout().upstream_of(dir).empty()) {
                mcpp::diag::degraded("xlings/upstream",
                                     std::format("[xlings] upstream {} is neither an mcpp home nor an xlings home",
                                                 dir.string()),
                                     "this run does not reuse it");
                continue;
            }
            cfg.upstreams.push_back(dir);
        }
    }
    // [xlings.overrides] (mcpp#755), read by the same function the tests read.
    if (auto overrides = parse_payload_overrides(*doc); overrides)
        cfg.payloadOverrides = std::move(*overrides);
    else
        return std::unexpected(ConfigError{overrides.error()});
    // [target.<triple>]: this machine's defaults, the user's first.
    if (auto r = parse_target_defaults(*doc, cfg.configFile, cfg.targetDefaults,
                                       &cfg.platformOverrides, &cfg.hostPlatform); !r)
        return std::unexpected(ConfigError{r.error()});
    if (systemDoc)
        if (auto r = parse_target_defaults(*systemDoc, mcpp::home::system_config_file(),
                                           cfg.targetDefaults, &cfg.platformOverrides,
                                           &cfg.hostPlatform); !r)
            return std::unexpected(ConfigError{r.error()});

    // A read-only report must not create its log directory either.
    if (initialization != Initialization::ReadOnly) {
        mcpp::log::Config logCfg;
        logCfg.logDir = cfg.logDir;
        auto levelStr = doc->get_string("log.level").value_or("off");
        if      (levelStr == "debug") logCfg.level = mcpp::log::Level::debug;
        else if (levelStr == "info")  logCfg.level = mcpp::log::Level::info;
        else if (levelStr == "warn")  logCfg.level = mcpp::log::Level::warn;
        else if (levelStr == "error") logCfg.level = mcpp::log::Level::error;
        logCfg.maxFileSize = static_cast<std::size_t>(
            doc->get_int("log.max_file_size").value_or(10 * 1024 * 1024));
        logCfg.maxFiles = static_cast<int>(
            doc->get_int("log.max_files").value_or(3));
        mcpp::log::init(logCfg);
    }

    // [index.repos.NAME] tables
    if (auto* repos = doc->get_table("index.repos")) {
        for (auto& [name, val] : *repos) {
            if (!val.is_table()) continue;
            auto& tt = val.as_table();
            auto it = tt.find("url");
            if (it == tt.end() || !it->second.is_string()) continue;
            IndexRepo r{ name, it->second.as_string() };
            r.fromConfig = true;
            if (auto a = tt.find("artifact"); a != tt.end() && a->second.is_string()) {
                r.artifact = a->second.as_string();
            } else if (a != tt.end() && a->second.is_table()) {
                // The region form xlings reads: GLOBAL is the base every
                // mirror falls back to, CN the base a CN mirror asks first.
                auto& region = a->second.as_table();
                if (auto g = region.find("GLOBAL"); g != region.end() && g->second.is_string())
                    r.artifact = g->second.as_string();
                if (auto c = region.find("CN"); c != region.end() && c->second.is_string())
                    r.artifactCn = c->second.as_string();
            }
            if (auto s = tt.find("source"); s != tt.end() && s->second.is_string())
                r.source = s->second.as_string();
            cfg.indexRepos.push_back(std::move(r));
        }
    }
    // [indices] — new-schema custom index repositories.
    // Accepts the same short/long/path forms as mcpp.toml [indices].
    if (auto* indices_t = doc->get_table("indices")) {
        for (auto& [k, v] : *indices_t) {
            mcpp::pm::IndexSpec spec;
            spec.name = k;
            if (v.is_string()) {
                spec.url = v.as_string();
            } else if (v.is_table()) {
                auto& sub = v.as_table();
                if (auto it = sub.find("url");    it != sub.end() && it->second.is_string()) spec.url    = it->second.as_string();
                if (auto it = sub.find("rev");    it != sub.end() && it->second.is_string()) spec.rev    = it->second.as_string();
                if (auto it = sub.find("tag");    it != sub.end() && it->second.is_string()) spec.tag    = it->second.as_string();
                if (auto it = sub.find("branch"); it != sub.end() && it->second.is_string()) spec.branch = it->second.as_string();
                if (auto it = sub.find("path");   it != sub.end() && it->second.is_string()) spec.path   = it->second.as_string();
                if (auto it = sub.find("artifact"); it != sub.end() && it->second.is_string()) spec.artifact = it->second.as_string();
                if (auto it = sub.find("source");   it != sub.end() && it->second.is_string()) spec.source   = it->second.as_string();
            }
            if (!spec.url.empty() || !spec.path.empty())
                cfg.indices[k] = std::move(spec);
        }
    }

    // Defaults: only mcpplibs. xlings auto-adds its own standard
    // defaults (xim / awesome / scode / d2x) because globalIndexRepos_
    // is non-empty (per xlings/src/core/config.cppm). Explicitly listing
    // them ourselves can cause cross-index name conflicts during
    // dependency resolution (e.g. linux-headers existing in both
    // scode and xim). See docs/21 §VII.
    auto add_default = [&](std::string_view name, std::string_view url,
                           std::string_view artifact = {},
                           std::string_view artifactCn = {}) {
        for (auto& r : cfg.indexRepos) if (r.name == name) return;
        IndexRepo r{ std::string(name), std::string(url), std::string(artifact) };
        r.artifactCn = std::string(artifactCn);
        cfg.indexRepos.push_back(std::move(r));
    };
    add_default("mcpplibs", kMcpplibsIndexUrl, kMcpplibsIndexArtifact,
                kMcpplibsIndexArtifactCn);
    canonicalize_legacy_index_names(cfg);
    // Ownership is by index (design 2026-10-16 §5): an index mcpp serves
    // keeps its data and payloads in mcpp's home; the provider's own indexes
    // stay where the provider keeps them. A registry another home made
    // (`[xlings] home` naming an existing one) keeps the places that home
    // recorded: writing this home's there sent every later user of the
    // registry to this home's store, which ended with it (the e2e homes under
    // a temporary directory, measured on Windows and macOS). A home whose
    // `registry` is a link to another home's borrows it the same way: its
    // writes reached the other home's configuration through the link, and on
    // Linux every install of the shared home went to a case's store after the
    // case had removed it ("install path missing after fetch", 2026-11-14).
    cfg.registryBorrowed = [&] {
        std::error_code ec;
        if (cfg.reused) return true;
        if (!std::filesystem::exists(mcpp::provider::open(make_xlings_env(cfg))->config_file(), ec)) return false;
        if (!cfg.xlingsHomeOverride.empty())
            return !std::filesystem::equivalent(cfg.xlingsHomeOverride, cfg.registryDir, ec);
        return !mcpp::libs::path_identity::within(cfg.registryDir, cfg.mcppHome);
    }();
    for (auto& r : cfg.indexRepos) {
        // A reused home's configuration is its own, and mcpp's indexes are stated in mcpp's scope,
        // with their places in mcpp's home.
        if ((cfg.registryBorrowed && !cfg.reused) || mcpp::provider::layout().is_provider_index(r.name)) continue;
        r.dir = cfg.mcppHome / "indices" / r.name;
        r.store = mcpp::provider::layout().own_store(cfg.mcppHome);
    }

    // The path budget (design 2026-10-16 §11): with Windows' long paths off,
    // a payload whose deepest file (gcc's libstdc++ headers: 140 characters
    // below <MCPP_HOME>, measured) would pass MAX_PATH cannot be installed.
    // Native Windows only: an ok image reaches no Win32 function, and mcpplibs.os leaves the
    // code pages, long paths, the registry and the drives undefined there (okrun's affair).
    if constexpr (mcpplibs::os::is_windows) {
        constexpr std::size_t kDeepestPayloadSuffix = 140;
        const auto length = cfg.mcppHome.native().size();
        if (!mcpplibs::os::windows::long_paths_enabled() && length + 1 + kDeepestPayloadSuffix > 259)
            mcpp::diag::degraded("home/path-budget",
                std::format("MCPP_HOME is {} characters long and Windows long paths are off", length),
                "installing a toolchain may fail because a path is too long",
                "enable long paths (LongPathsEnabled = 1, `mcpp self doctor` shows it) or use a shorter MCPP_HOME");
    }

    // The provider's home of this process: the store payloads are looked up in.
    mcpp::provider::use_home(cfg.xlingsHome());

    // THE MACHINE'S TIER OF THE KEYS OF THE WHOLE RUN (SPEC-004 §2), stated
    // before anything reads them, whatever the initialization: the bootstrap
    // below is the first reader. A project's statement takes precedence.
    state_machine_keys(cfg);

    if (initialization == Initialization::ReadOnly) return cfg;

    // 5. The registry states what config.toml says (design 2026-12-18 D4, D24): its indexes, mcpp's
    // own keeping their data and payloads in mcpp's home, and for a new registry the mirror, chosen
    // once. The linked libxlings writes it; a registry another home made is that home's to state.
    // A reused home is the machine's xlings': mcpp's indexes are stated in mcpp's scope.
    if (cfg.reused) state_scope(cfg);
    if (!cfg.registryBorrowed) {
        // Before the library reads it: the names an mcpp before the index rename wrote.
        mcpp::compat::migrate_xlings_json_index_names(mcpp::provider::open(make_xlings_env(cfg))->config_file());
        state_registry(cfg, initial_mirror, quiet);
    }
    // A home from before the store's roots: one root for each payload it holds,
    // before its first collection (design 2026-11-22 §3.11). A borrowed
    // registry is its owner's to seed.
    if (!cfg.registryBorrowed) (void)mcpp::provider::roots::seed();

    // The upstreams are the registry's too: a borrowing home's `[xlings]
    // upstream` would replace its owner's.
    if (!cfg.registryBorrowed) {
        std::vector<mcpp::provider::Upstream> upstreams;
        for (auto& dir : cfg.upstreams)
            for (auto& u : mcpp::provider::layout().upstream_of(dir)) upstreams.push_back(std::move(u));
        mcpp::provider::open(make_xlings_env(cfg))->set_upstreams(upstreams);
    }

    if (initialization == Initialization::Local) return cfg;

    // 7. Sandbox bootstrap (mcpp self-contained xlings environment).
    //    Order matters:
    //      a. Mirror xlings binary into sandbox so shim creation works.
    //      b. xlings self init: creates subos/default/{bin,lib,usr} skeleton.
    //      c. Install patchelf so xim install hooks can patch ELF binaries.
    //
    //    TODO(xlings-upstream): collapse into a single
    //    `xlings sandbox bootstrap --home <X>` once that command exists
    //    upstream (see docs/short-term-vs-long-track plan).
    //
    //    NOT UNDER --offline. Each of the three steps below reaches the
    //    network when the sandbox is fresh: `xlings self init` clones the
    //    package index, and patchelf and ninja arrive through `xlings
    //    install`. `--offline` promises never to touch the network, and an
    //    empty home is exactly where that promise was being broken --
    //    measured: `MCPP_OFFLINE=1 mcpp self doctor` in a fresh home fetched
    //    the index and 126 MB of tools before running its first check.
    //
    //    A bootstrapped home loses nothing: every step is a no-op once its
    //    artefact exists, and the completion markers below are still written
    //    from what is on disk. A fresh home stays un-bootstrapped, and the
    //    commands that need the tools say so through check_base_init().
    const bool bootstrapAllowed = mcpp::effects::install_sources() != mcpp::effects::InstallSources::None;
    if (bootstrapAllowed) {
        if (!check_base_init(cfg).empty()) report_network(cfg, quiet, /*choose=*/true);
        ensure_sandbox_init(cfg, quiet);
        // The registry's entry, before the tools: their names are links to it. A registry another
        // home made, or the machine's xlings home, is its owner's to state.
        if (!cfg.registryBorrowed)
            mcpp::provider::open(make_xlings_env(cfg))->ensure_runner(quiet, onBootstrapProgress);
    } else if (!quiet) {
        // Once per process: the doctor loads the configuration more than once,
        // and the same sentence twice reads as two events.
        static bool announced = false;
        if (!announced && !mcpp::provider::open(make_xlings_env(cfg))->initialized()) {
            announced = true;
            print_status("Skipping", std::format(
                "sandbox bootstrap (offline, no archive directory; {} to bootstrap)",
                mcpp::effects::offline_remedy()));
        }
    }
    {
    if (mcpplibs::os::host() == mcpplibs::os::platform::linux) {
            // patchelf is ELF-only; macOS uses Mach-O and Windows uses PE.
            if (bootstrapAllowed)
                ensure_sandbox_patchelf(cfg, quiet, onBootstrapProgress);
    }
        if (bootstrapAllowed)
            ensure_sandbox_ninja(cfg, quiet, onBootstrapProgress);
    }

    // 8. Bootstrap check is NOT done here — it's deferred to commands that
    //    actually need bootstrap tools (build, run, toolchain install).
    //    Light commands (self env, toolchain list) should work even if
    //    bootstrap is incomplete. Commands call check_base_init() themselves.

    return cfg;
}

int collect_store(const GlobalConfig& cfg, bool dryRun) {
    // A reused home's store is that xlings' to collect (design 2026-12-18 §5.13): mcpp's roots that
    // expired are gone already, and what they held is collected by its command.
    if (cfg.reused) {
        print_status("Collect", std::format("the store of {} is collected by its xlings: xlings self clean",
                                            mcpp::home::spelling(cfg.xlingsHome())));
        return 0;
    }
    auto provider = mcpp::provider::open(make_xlings_env(cfg));
    if (!provider->initialized()) return 0;   // no store yet: nothing to collect
    return provider->collect_store(dryRun);
}

void print_env(const GlobalConfig& cfg) {
    // One report in sections (design 2026-12-06 §4.3): the paths, then the
    // indices; the toolchain section follows from its caller.
    const auto row = [](std::string_view key, std::string_view value) { mcpp::ui::report_row(key, value, 20, 2); };
    const auto home = mcpp::home::selection();
    mcpp::ui::report_heading("Paths:", /*first=*/true);
    row("MCPP_HOME", mcpp::home::spelling(home.original));
    if (home.redirected) row("mcpp home", mcpp::home::spelling(cfg.mcppHome));
    row("config", cfg.configFile.string());
    row("build cache", cfg.bmiCacheDir.string());
    row("meta cache", cfg.metaCacheDir.string());
    const auto info = mcpp::provider::describe(cfg.xlingsBinary);
    row("provider", cfg.xlingsBinary.empty()
                        ? std::format("builtin (libxlings {}, linked)", info.version)
                        : std::format("xlings {} at {} (the machine's, reused)", info.version, cfg.xlingsBinary.string()));
    row("xlings home", cfg.xlingsHome().string());
    if (cfg.reused) row("mcpp scope", machine_scope(cfg).string());
    mcpp::ui::report_heading("Indices:");
    for (auto& r : cfg.indexRepos)
        row(r.name, std::format("{}{}", r.url, r.name == cfg.defaultIndex ? " (default)"
                                                : r.artifact.empty() ? "" : " (artifact)"));
}

// The default toolchain and where it is stated: the first row of `self env`'s
// toolchain section.
std::string default_toolchain_line(const GlobalConfig& cfg) {
    if (!cfg.defaultToolchain.empty()) return std::format("{} (config.toml [toolchain] default)", cfg.defaultToolchain);
    return std::format("none (mcpp toolchain install {})",
                       mcpp::toolchain::triple::pins::install_words(mcpp::toolchain::triple::pins::kFirstRunNoMsvc));
}

nlohmann::json configuration(const GlobalConfig& cfg) {
    using mcpp::home::spelling;
    const auto provider = mcpp::provider::open(make_xlings_env(cfg));
    const auto mirror = provider->mirror();
    nlohmann::json indices = nlohmann::json::array();
    for (const auto& r : cfg.indexRepos)
        indices.push_back({{"name", r.name}, {"url", r.url}, {"artifact", !r.artifact.empty()},
                           {"default", r.name == cfg.defaultIndex}});

    // The linked library (builtin) is the version mcpp ships; the machine's xlings answers its handshake.
    const bool linked = cfg.xlingsBinary.empty();
    nlohmann::json p{{"name", std::string(mcpp::provider::kName)},
                     {"kind", cfg.xlingsProvider},
                     {"pinned", linked ? mcpp::provider::describe({}).version : std::string{}},
                     {"binary", linked ? std::string{} : spelling(cfg.xlingsBinary)},
                     {"binaryMode", linked ? "bundled" : "system"},
                     {"home", spelling(cfg.xlingsHome())},
                     {"borrowed", cfg.registryBorrowed},
                     {"scope", cfg.reused ? spelling(machine_scope(cfg)) : std::string{}},
                     {"upstreams", nlohmann::json::array()},
                     {"archives", nlohmann::json::array()},
                     {"state", spelling(provider->config_file())}};
    std::error_code ec;
    p["installed"] = linked || std::filesystem::is_regular_file(cfg.xlingsBinary, ec);
    if (p["installed"].get<bool>()) {
        // The handshake every run passes, read from its cache when a run
        // wrote one; a query writes none.
        const auto info = mcpp::provider::describe(cfg.xlingsBinary);
        p["version"] = info.version;
        p["protocol"] = info.protocol;
        // Why it cannot serve this mcpp (design 2026-12-18 §5.13): a run stops at provider-unavailable.
        if (const auto why = mcpp::provider::unmet(info); !why.empty()) p["unmet"] = why;
    }
    for (const auto& u : cfg.upstreams) p["upstreams"].push_back(spelling(u));
    for (const auto& a : mcpp::effects::archive_dirs()) p["archives"].push_back(spelling(a));
    p["archivesFrom"] = mcpp::effects::key_origin("MCPP_ARCHIVES").where;

    return nlohmann::json{
        {"home", spelling(cfg.mcppHome)},
        {"config", spelling(cfg.configFile)},
        {"mirror", {{"value", mirror}, {"reason", mirror_reason(cfg.xlingsHome(), mirror)}}},
        {"indices", std::move(indices)},
        {"retention", {{"cacheUnusedDays", cfg.cacheUnusedDays}, {"buildKeepDays", cfg.buildKeepDays}}},
        {"notices", {{"update", cfg.updateNotice}}},
        {"provider", std::move(p)},
    };
}

void print_configuration(const nlohmann::json& d) {
    // The text of 2026.12.4.1, line for line; the keys and the asides styled.
    const auto line = [](std::string_view key, std::string_view value) { mcpp::ui::report_row(key, value); };
    const auto text = [](const nlohmann::json& v) { return v.is_string() ? v.get<std::string>() : v.dump(); };
    const auto joined = [&](const nlohmann::json& list) {
        std::string out;
        for (const auto& v : list) out += (out.empty() ? "" : ", ") + text(v);
        return out;
    };
    line("config", text(d["config"]));
    const auto& m = d["mirror"];
    line("mirror", text(m["value"]).empty() ? text(m["reason"])
                                            : std::format("{} ({})", text(m["value"]), text(m["reason"])));
    for (const auto& r : d["indices"])
        line("index", std::format("{} {}{}{}", text(r["name"]), text(r["url"]),
                                  r["artifact"].get<bool>() ? "  [artifact]" : "",
                                  r["default"].get<bool>() ? "  (default)" : ""));
    line("cache.unused_days", text(d["retention"]["cacheUnusedDays"]));
    line("build.keep_days", text(d["retention"]["buildKeepDays"]));
    line("notices.update", text(d["notices"]["update"]));

    const auto& p = d["provider"];
    const auto mode = text(p["binaryMode"]);
    const auto chosen = mode == "bundled" ? std::string("the one mcpp ships")
                      : mode == "system"  ? std::string("[xlings] binary = \"system\": the one on PATH")
                                          : std::string("[xlings] binary");
    std::string what = !p["installed"].get<bool>()
        ? std::format("{}, not installed yet; the first build installs {}", text(p["name"]), text(p["pinned"]))
        : text(p["version"]).empty()
        ? std::format("{}, which did not answer the handshake", text(p["name"]))
        : std::format("{} {}, protocol {}", text(p["name"]), text(p["version"]), text(p["protocol"]));
    std::println("");
    line("provider", std::format("{} ({})", what, chosen));
    if (p.contains("unmet"))
        std::println("{:22}{}", "", mcpp::ui::styled(mcpp::ui::Role::Warn, mode == "bundled"
            ? std::format("it {}; the next build replaces it with {}", text(p["unmet"]), text(p["pinned"]))
            : std::format("it {}; builds use the one mcpp ships", text(p["unmet"]))));
    line("provider binary", text(p["binary"]));
    line("provider home", std::format("{} ({})", text(p["home"]),
                                      p["borrowed"].get<bool>() ? "another home's, linked" : "this home's own"));
    line("upstreams", p["upstreams"].empty() ? "none ([xlings] upstream)" : joined(p["upstreams"]));
    line("archives", p["archives"].empty() ? "none ([xlings] archives, MCPP_ARCHIVES)"
                                           : std::format("{} ({})", joined(p["archives"]), text(p["archivesFrom"])));
    line("provider state", std::format("{} (the provider's own record; not shown)", text(p["state"])));
}

bool ensure_project_index_dir(
    const GlobalConfig& cfg,
    const std::filesystem::path& projectDir,
    const std::map<std::string, mcpp::pm::IndexSpec>& indices,
    const mcpp::provider::ProjectEnv& penv)
{
    // Collect custom non-builtin indices that need xlings project-scope data.
    // Local path indices are also seeded so xlings can create its own
    // project-local repo link and install packages from that index.
    std::vector<mcpp::provider::SeedRepo> customRepos;
    for (auto& [name, spec] : indices) {
        if (spec.is_builtin()) continue;
        if (spec.is_local()) {
            auto source = resolve_project_index_path(projectDir, spec);
            std::error_code ec;
            std::filesystem::remove(source / ".xlings-index-cache.json", ec);
            customRepos.push_back({ name, source.generic_string(), "", "" });
            continue;
        }
        // A project's index keeps its data and payloads in the project
        // (design 2026-10-16 §5.1, D4). The checkout of a repository is
        // mcpp's, at the reference the entry states (mcpp.pm.index_copy), and
        // the provider reads it as a local index; an artifact (#269) is
        // fetched by the provider, which knows its format.
        mcpp::provider::SeedRepo repo{ .name = name };
        repo.dir = project_index_copy(projectDir, name);
        repo.store = mcpp::provider::layout().own_store(projectDir / ".mcpp");
        if (spec.artifact_applicable()) {
            repo.url      = spec.url;
            repo.artifact = spec.artifact;
            repo.source   = spec.source;
        } else {
            repo.url = repo.dir.generic_string();
            if (!spec.artifact.empty())
                mcpp::diag::warning("config", std::format("[indices].{}: artifact source ignored "
                                                          "(rev/tag/branch/path pins force git)", name));
        }
        customRepos.push_back(std::move(repo));
    }

    // NOTE: the official global `xim` index is deliberately NOT injected into
    // the project's customRepos here. `xim` (and its dynamically-discovered
    // sub-indexes) are xlings GLOBAL-default indices — global IS the default
    // scope, and a repo is only project-scoped when it lands in the project's
    // index_repos. Injecting `xim` as a project repo made every `xim:*` tool
    // (cmake/glibc/gcc/make/…) resolve project-scoped and install into the
    // project store instead of the shared registry, which broke ELF loader
    // resolution for build-dep tools (cmake interpreter dangling). `xim:*`
    // resolves fine at global scope via xlings' global index_repos + the
    // registry-local clone, and stays visible to the project via additive.
    // See .agents/docs/2026-07-09-project-index-scope-global-infra-fix.md.
    std::error_code ec;

    if (customRepos.empty() && penv.empty()) return false;  // nothing to do

    auto dotMcpp = projectDir / ".mcpp";
    mcpp::home::mark_project_state(dotMcpp);

    // The project's declaration (design 2026-12-18 §5.7): its indices and its environment, generated
    // as xlings.toml beside the state the provider keeps. No mirror: the home's applies.
    mcpp::compat::retire_project_xlings_json(dotMcpp);
    mcpp::provider::open(make_project_xlings_env(cfg, projectDir))->seed(customRepos, {}, penv);

    auto exposeLocalIndex = [&](const std::string& name,
                                const std::filesystem::path& source,
                                const std::filesystem::path& dataRoot)
    {
        std::error_code ec2;
        auto target = dataRoot / name;
        std::filesystem::create_directories(dataRoot, ec2);
        const bool sourceHeld = std::filesystem::exists(source / "pkgs", ec2);
        // The link of the path the manifest states now. What the directory held before -- the link of an
        // earlier `path`, or a copy of another kind of entry -- has a `pkgs/` too, and the provider
        // answered from it. A link is removed as the entry it is, never followed.
        if (sourceHeld && mcpp::libs::path_identity::same(target, source)) return;
        if (!std::filesystem::remove(target, ec2)) std::filesystem::remove_all(target, ec2);
        if (!sourceHeld) return;
        if (mcpplibs::os::fs::create_link(source, target, /*directory=*/true)
            && std::filesystem::exists(target / "pkgs", ec2))
            return;
        std::filesystem::remove(target, ec2);
        // Neither a link nor a junction: a copy, links followed, made anew by every build.
        ec2 = mcpp::libs::copy::tree(source, target, /*followLinks=*/true);
    };

    for (auto& [name, spec] : indices) {
        if (spec.is_builtin() || !spec.is_local()) continue;
        auto source = resolve_project_index_path(projectDir, spec);
        exposeLocalIndex(name, source, dotMcpp / ".xlings" / "data");
        exposeLocalIndex(name, source, dotMcpp / "data");
    }

    // (removed) The official global `xim` index is no longer exposed/copied into
    // the project data dir: it is not a project-scoped repo (see the note above),
    // so `xim:*` resolves at GLOBAL scope via the registry-local xim clone, not
    // from a project-local copy. Only genuinely user-declared local custom
    // indices are exposed project-locally (the loop above).
    return true;
}

// M5.5: persist one key of a section into config.toml without disturbing
// other fields. Naive: read text, replace/insert one line.
std::expected<void, ConfigError>
write_config_value(const GlobalConfig& cfg, std::string_view section, std::string_view key,
                   std::string_view literal) {
    // The reader is closed before the file is replaced: Windows refuses to
    // rename over a file this process holds open.
    auto read = mcpp::home::read_whole(cfg.configFile);
    if (!read) return std::unexpected(ConfigError{
        std::format("cannot open '{}'", cfg.configFile.string())});
    std::string text = std::move(*read);

    // The file's own line ending: a config.toml written on Windows by an
    // editor ends its lines with `\r\n`, and a line this writer adds ends as
    // the others do. A header or a key is matched before either ending.
    const std::string_view eol = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    std::string line = std::format("{} = {}{}", key, literal, eol);
    const auto header = std::format("[{}]", section);
    auto ends_line = [&](std::size_t at) {
        return at == text.size() || text[at] == '\n' || (text[at] == '\r' && at + 1 < text.size() && text[at + 1] == '\n');
    };

    // The header at the start of a line, so `[toolchain]` is not found inside
    // `[toolchain.x]` or a comment.
    auto sectionPos = std::string::npos;
    for (auto p = text.find(header); p != std::string::npos; p = text.find(header, p + 1))
        if ((p == 0 || text[p - 1] == '\n') && ends_line(p + header.size())) {
            sectionPos = p;
            break;
        }
    if (sectionPos == std::string::npos) {
        // Append the section's block at end.
        if (!text.empty() && text.back() != '\n') text += eol;
        text += std::format("{}{}{}{}", eol, header, eol, line);
    } else {
        // Locate an existing `<key> = ...` line within the section. Match at
        // line starts with a word boundary after the key, so `default` never
        // matches the `default_target` line (and vice versa).
        auto headerEnd = text.find('\n', sectionPos);
        if (headerEnd == std::string::npos) headerEnd = text.size();
        auto bodyStart = (headerEnd == text.size()) ? text.size() : headerEnd + 1;
        auto nextSec = text.find("\n[", bodyStart);
        auto bodyEnd = (nextSec == std::string::npos) ? text.size() : nextSec;
        auto body = std::string_view(text).substr(bodyStart, bodyEnd - bodyStart);

        std::size_t kRel = std::string_view::npos;
        for (std::size_t p = 0; p < body.size();) {
            auto lineEnd = body.find('\n', p);
            if (lineEnd == std::string_view::npos) lineEnd = body.size();
            auto l = body.substr(p, lineEnd - p);
            auto ws = l.find_first_not_of(" \t");
            if (ws != std::string_view::npos && l.substr(ws).starts_with(key)) {
                auto after = l.substr(ws + key.size());
                if (after.empty() || after[0] == ' ' || after[0] == '\t'
                    || after[0] == '=') {
                    kRel = p + ws;
                    break;
                }
            }
            p = lineEnd + 1;
        }
        if (kRel != std::string_view::npos) {
            auto kAbs = bodyStart + kRel;
            auto lineEnd = text.find('\n', kAbs);
            if (lineEnd == std::string::npos) lineEnd = text.size();
            text.replace(kAbs, lineEnd - kAbs + 1, line);
        } else {
            text.insert(bodyStart, line);
        }
    }

    if (!write_file(cfg.configFile, text)) return std::unexpected(ConfigError{
        std::format("cannot write '{}'", cfg.configFile.string())});
    return {};
}

std::expected<void, ConfigError>
write_toolchain_key(const GlobalConfig& cfg, std::string_view key, std::string_view value) {
    return write_config_value(cfg, "toolchain", key, std::format("\"{}\"", value));
}

std::expected<void, ConfigError>
write_default_toolchain(const GlobalConfig& cfg, std::string_view spec) {
    return write_toolchain_key(cfg, "default", spec);
}

std::expected<void, ConfigError>
write_default_target(const GlobalConfig& cfg, std::string_view targetTriple) {
    return write_toolchain_key(cfg, "default_target", targetTriple);
}

} // namespace mcpp::config
