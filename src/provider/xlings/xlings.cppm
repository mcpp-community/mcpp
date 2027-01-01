// mcpp.xlings — unified abstraction layer for all xlings (external package
// manager) interactions. Consolidates NDJSON event parsing, subprocess
// command building, path helpers, and bootstrap progress types that were
// previously scattered across config.cppm, package_fetcher.cppm, cli.cppm,
// flags.cppm, ninja_backend.cppm, and stdmod.cppm.
//
// This module is a LEAF dependency: it only imports `std` and
// `mcpp.pm.compat`. It must NOT import mcpp.config or any other mcpp module.

export module mcpp.provider.xlings;

import std;
import mcpp.provider;
import mcpp.pm.compat;
import mcpp.pm.index_contract;
import mcpplibs.os.platform;
import mcpp.toolchain.triple;   // the bootstrap tools' versions, data of the built-in table
import mcpp.invocation;
import mcpp.effects;
import mcpp.build.command_line;
import mcpp.home.files;
import mcpp.log;
import mcpp.ui;                 // closing notices of the refresh guard
import mcpp.home;
import mcpp.xpkg_version;
import nlohmann.json;
import mcpplibs.os.fs;

export namespace mcpp::provider::xlings {

// ─── Env: resolved xlings binary + home directory ───────────────────

using Env = mcpp::provider::Location;

// ─── Pinned version constants ───────────────────────────────────────

namespace pinned {
    // The bootstrap tools' versions are data: `[[default]]` of the built-in
    // table (modules/toolchain-model/data/builtin.toml; design 2026-11-21 §3.7).
    inline const std::string_view kPatchelfVersion =
        mcpp::toolchain::triple::pins::tool_version("patchelf");
    // ninja with the correction of ninja-build/ninja#2662 (mcpp#945): loading
    // a dyndep file while an edge finishes invalidated the iterators of the
    // loops that finish it. A version key of its own in xim-pkgindex, not
    // `latest`; `ninja --version` answers this string.
    inline const std::string_view kNinjaVersion =
        mcpp::toolchain::triple::pins::tool_version("ninja");
    // The upstream version an mcpp revision (`<upstream>-mcpp.<n>`) corrects:
    // what a home takes where the index it reads does not list the pin.
    inline const std::string_view kNinjaBaseVersion = kNinjaVersion.substr(0, kNinjaVersion.find("-mcpp."));
    // The builtin registry's entry (design 2026-12-18 D3): the release a registry is given, and the
    // oldest one a registry that has its entry goes on with (design 2026-12-23, okrun compatibility §4.6).
    inline const std::string_view kOkrunVersion =
        mcpp::toolchain::triple::pins::tool_version("okrun");
    inline const std::string_view kOkrunFloor =
        mcpp::toolchain::triple::pins::tool_floor("okrun");
    inline constexpr std::string_view kNasmVersion     = "3.02";
}

// THE REQUIREMENT TABLE (design 2026-12-18 §5.4, D24): what mcpp needs of the machine's xlings it
// reuses, in the handshake's words. A version is never compared: the interface only grows within
// 1.x, an entry is added only where mcpp comes to need it, and each addition is a line of the
// CHANGELOG. The linked libxlings meets it by construction.
inline constexpr std::array<std::string_view, 20> kRequiredFeatures{
    "index_dir", "index_store", "payload_status", "sync_index", "payload_currency", "binding_state",
    "network_diagnostics", "download_socket_budgets", "read_only_queries", "store_roots", "step_outcomes",
    "hook_notices", "diagnostics", "capability_records", "environment_info", "index_status", "index_mirror",
    "store_bundle", "install_keep_selection", "install_declared"};
inline constexpr std::array<std::string_view, 10> kRequiredCapabilities{
    "install_packages", "install_declared", "payload_status", "sync_index", "environment_info", "index_status",
    "index_mirror", "system_status", "network_endpoints", "probe_url"};

// The refusals the provider states only as a `diagnostic` record (interface 1.20, §6.3.3) whose
// meaning is the interface's E_NOT_FOUND: the index has the package and no version the request
// accepts. The error that ends such a call says that it was refused and not why (E_INTERNAL; E_UNSUPPORTED
// from xlings 2026.12.29.1), and a version the index predates is what the refresh policy answers (#648 A5).
inline constexpr std::array<std::string_view, 1> kNotFoundDiagnostics{"xvm.constraint_unsatisfied"};
inline constexpr std::array<std::string_view, 2> kRefusedErrors{"E_INTERNAL", "E_UNSUPPORTED"};
// The refusals that are a person's file of the scope (its declaration, or a lock that does not satisfy
// it: xlings.toml XT-24, xlings-lock XL-5, XL-9), which mcpp reads and never writes. Stated as the
// port's E_DECLARATION, the record's summary and the command that settles it (design 2026-12-18 §5.7).
inline constexpr std::array<std::string_view, 3> kDeclarationDiagnostics{
    "scope.lock_stale", "scope.declaration_unreadable", "env.dependency_conflict"};

// ─── Path helpers (pure functions, no subprocess) ───────────────────

namespace paths {

    // xpkgs base: env.home / "data" / "xpkgs"
    std::filesystem::path xpkgs_base(const Env& env);

    // sandbox bin: env.home / "subos" / "default" / "bin"
    std::filesystem::path sandbox_bin(const Env& env);

    // sandbox sysroot: env.home / "subos" / "default"
    std::filesystem::path sysroot(const Env& env);

    // xim tool root: xpkgs_base / "xim-x-<tool>"
    std::filesystem::path xim_tool_root(const Env& env, std::string_view tool);

    // xim tool versioned: xpkgs_base / "xim-x-<tool>" / "<version>"
    std::filesystem::path xim_tool(const Env& env, std::string_view tool,
                                   std::string_view version);

    // ── A declared `[xlings] deps` entry, and where its payload landed ──────
    //
    // The two helpers above hardcode the `xim` namespace, which was right
    // while the only callers were mcpp's own tools (ninja, nasm). A manifest
    // may name any namespace — `local:qemu-riscv` during development,
    // `scode:…` for a source-built package — and the store spells an installed
    // package `<namespace>-x-<name>/<version>`.
    //
    // Here rather than in the build layer because THIS module already owns
    // that layout (`xpkgs_base`, `xim_tool`). A second place deriving it is
    // the shape this codebase has paid for repeatedly: it does not fail when
    // you add it, it fails later, somewhere else.
    using XpkgRef = mcpp::provider::PackageRef;

    // Parse `[<ns>:]<name>[@<version>]` exactly as a manifest writes it.
    XpkgRef parse_xpkg_ref(std::string_view spec);

    // Where that package's payload is, or nullopt if it is not installed.
    //
    // The answer is the one xlings gave when it resolved the address. A
    // recorded resolution (below) answers first; without one, the request
    // selects among the installed directories under xlings' own version
    // grammar (mcpp.xpkg_version): a literal directory, then written-prefix
    // equality for three or more segments (1.8.12 matches 1.8.12.4 and never
    // 1.9.0), a prefix range for one or two (1.7 matches 1.7.0.1, #712), and
    // ranges for operators. An unpinned ref takes the highest version present.
    std::optional<std::filesystem::path>
    xpkg_payload(const Env& env, const XpkgRef& ref);

    // Which of the version directories `installed` of the store entry `entry` a request takes: the one it names,
    // else among the machine's own releases, else among all. The grammar reads `1.0.0` and another platform's
    // `1.0.0+openkal` as one version, which left the choice to the order of the directory.
    std::optional<std::string>
    pick_release(std::string_view entry, const std::vector<std::string>& installed, std::string_view request);

    // `version` as the release of the table mcpp reads an entry of sources by (Layout::source_release).
    std::string source_release(std::string_view version);

    // The grammar half of that resolution against an explicit xpkgs base,
    // without the record. Exists so the rule is testable without a home.
    std::optional<std::filesystem::path>
    xpkg_payload_at(const std::filesystem::path& xpkgsBase, const XpkgRef& ref);

    // ── What xlings resolved each requested address to ──────────────────
    //
    // xlings >= 2026.9.27.1 reports, for every address an install was asked
    // for, the version it selected and where the payload is (the
    // `install_targets` interface event, protocol 1.1), on every path
    // including "everything was already installed". mcpp keeps one record per
    // (xpkgs base, address) under <MCPP_HOME>/provisioned/resolved/, so the
    // question "which payload did `libglvnd@1.7` select" has xlings' answer
    // wherever it is asked -- by the root, by a member, by a dependency's build
    // program. The grammar above answers only when no record exists: an older
    // xlings, or a payload installed outside mcpp.
    //
    // The capability is detected by the event's presence, not by a version
    // number: an xlings that does not emit it simply leaves no record.
    struct ResolvedTarget {
        std::string           request;    // the address as it was sent
        std::string           ns;
        std::string           name;
        std::string           version;    // what the request resolved to
        int                   revision = 0;
        std::string           status;     // installed | already_present | failed
        std::filesystem::path payloadDir;
    };

    // The targets of one `install_targets` payload (`{"targets":[...]}`).
    std::vector<ResolvedTarget> parse_install_targets(std::string_view payloadJson);

    // Record every resolved target whose payload exists. Written through a
    // temporary file and a rename, so concurrent builds never read half a
    // record.
    void record_resolutions(const Env& env, std::span<const ResolvedTarget> targets);

    // The recorded payload for that address, if the record exists and its
    // directory is still the package's payload under this env's store.
    std::optional<std::filesystem::path>
    recorded_payload(const Env& env, const XpkgRef& ref);

    // The packaging revision xlings recorded for the payload in `payloadDir`
    // (`.xpkg-install.json`, xlings 2026.9.27.1+; openxlings/xlings#620), and
    // 0 when it recorded none -- the reading xlings itself gives a record that
    // predates the field. `nullopt` when there is no record at all.
    std::optional<int> installed_revision(const std::filesystem::path& payloadDir);

    // Whether that record says the install did not complete (`"incomplete": true`, which xlings
    // writes when an install hook failed). A payload with no record is an older one, not a failure.
    bool install_failed(const std::filesystem::path& payloadDir);

    // From compiler binary, climb parent dirs to find "xpkgs" directory.
    // Replaces 3 duplicate implementations in flags.cppm, ninja_backend.cppm,
    // stdmod.cppm.
    std::optional<std::filesystem::path>
    xpkgs_from_compiler(const std::filesystem::path& compilerBin);

    // The subos a TOOLCHAIN belongs to (mcpp#352).
    //
    // Derived from the compiler rather than from a global: a build already
    // knows which home its toolchain came from, and asking a second source
    // would let the two disagree — the "one question, several answerers" shape
    // that the same investigation found four times over on the xlings side.
    //
    // A PURE legacy ownership derivation, with no environment override in it.
    // Project runtime selection no longer calls this helper: it goes through
    // RuntimeSelection -> RuntimeBinding, which is rooted in mcpp.toml and the
    // configured xlings home. This remains useful for locating payload-adjacent
    // tools owned by a compiler installation.
    //
    // Empty when the toolchain is not sandbox-resident — a system compiler is
    // the user's explicit choice of the host world, and there is no subos
    // speaking for it.
    std::optional<std::filesystem::path>
    subos_dir_of(const std::filesystem::path& compilerBin);

    // Find a sibling xim tool relative to a compiler binary.
    // e.g. find_sibling_tool(gcc_bin, "binutils") returns highest version
    // dir of xim-x-binutils.
    std::optional<std::filesystem::path>
    find_sibling_tool(const std::filesystem::path& compilerBin,
                      std::string_view tool);

    // Find a binary inside a sibling tool (e.g. binutils/bin/ar,
    // ninja/ninja).
    std::optional<std::filesystem::path>
    find_sibling_binary(const std::filesystem::path& compilerBin,
                        std::string_view tool,
                        std::string_view binaryRelPath);

    // Find a sibling package across all index prefixes.
    // e.g. find_sibling_package(gcc_bin, "linux-headers") searches for
    // xim-x-linux-headers, scode-x-linux-headers, etc.
    // Metadata-only dirs (.xim-installed/.xpkg.lua husks left by delegating
    // index packages) never qualify; when requiredRelPath is given, only a
    // version dir containing it qualifies (the payload may live under a
    // different prefix than the husk — issue #120).
    std::optional<std::filesystem::path>
    find_sibling_package(const std::filesystem::path& compilerBin,
                         std::string_view packageName,
                         std::string_view requiredRelPath = {});

    // The requirement on `packageName` the payload `compilerBin` belongs to
    // declares as a runtime dependency on this host (`2.42.1`, `>=2.39`).
    std::optional<std::string>
    declared_dependency(const std::filesystem::path& compilerBin, std::string_view packageName);

    // xpkgs root of the ACTIVE mcpp home ($MCPP_HOME or ~/.mcpp). Payload
    // discovery consults this in addition to compiler siblings: an
    // inherited/symlinked compiler resolves into its owner home, while the
    // active home may own (or have just installed) the sysroot payloads.
    std::optional<std::filesystem::path> active_home_xpkgs();

    // The provider's home of this process, once the configuration has decided it (design
    // 2026-12-18 D22): the reused xlings home, or a registry `[xlings] home` names. Unset, the
    // registry of the mcpp home.
    void use_home(const std::filesystem::path& home);

    // Like find_sibling_tool, but anchored at the active home's xpkgs.
    // Searches across index prefixes (xim-x-, scode-x-, …) with the same
    // husk/requiredRelPath rules as find_sibling_package.
    std::optional<std::filesystem::path>
    find_home_tool(std::string_view tool,
                   std::string_view requiredRelPath = {});

    // index data root: env.home / "data"
    std::filesystem::path index_data(const Env& env);

    // Where the descriptor of `name` may be under an index data root: the
    // primary index first, then each sub-index by name.
    std::vector<std::filesystem::path>
    descriptor_candidates(const std::filesystem::path& data, std::string_view name);

    // ── Where each index is, and where its payloads go (design 2026-10-16
    // §5): an `index_repos` entry may name its own data directory and store
    // (xlings 2026.10.16.1, X1/X2); mcpp names them for the indices it owns.
    struct DeclaredIndex {
        std::string           name;
        std::filesystem::path dir;     // where its data is (absolute)
        std::filesystem::path store;   // where its payloads go (absolute; empty: the home's)
        bool                  owned = false;   // a `dir` was declared: its owner refreshes it
    };
    // The entries of this env's configuration (a project's, then the home's
    // when the env has a project).
    std::vector<DeclaredIndex> declared_indices(const Env& env);
    // Where the index `name` keeps its data here.
    std::filesystem::path index_dir_of(const Env& env, std::string_view name);
    // Every store a payload of this env may be in: the declared ones, then
    // the home's. A payload mcpp installed into the home's store before its
    // index had a store of its own is found there (COMPAT(internal:legacy-registry-store)).
    std::vector<std::filesystem::path> stores(const Env& env);
    // Every directory an index of this env's scope (its project's when it
    // has one, else the home's) keeps its data in, sorted.
    std::vector<std::filesystem::path> index_roots(const Env& env);
    // The same of a provider home (the global one, or a project's), read
    // from its configuration alone: its index directories, its stores.
    std::vector<std::filesystem::path> index_roots_of(const std::filesystem::path& home);
    std::vector<std::filesystem::path> stores_of(const std::filesystem::path& home);
    // The indexes a provider home serves: xim, then its configuration's
    // `index_repos`; empty when it has no configuration.
    std::vector<std::string> indices_of(const std::filesystem::path& home);

    // sandbox init marker: env.home / "subos" / "default" / ".xlings.json"
    std::filesystem::path sandbox_init_marker(const Env& env);

} // namespace paths

// ─── Shell quoting ──────────────────────────────────────────────────

// Shell-escape (single-quote) a string for the command line.
std::string shq(std::string_view s);

// `shq` for an argument that may carry a shell metacharacter (JSON, `>=`).
// See `shell::quote_windows_through_cmd`.
std::string shq_meta(std::string_view s);

// ─── One xlings invocation ──────────────────────────────────────────

// The command line a person runs to repeat what mcpp ran (diagnostics, the
// commands a message names), POSIX:
// cd '<home>' && env -u XLINGS_PROJECT_DIR PATH=<sandbox_bin>:"$PATH"
//     XLINGS_HOME='<home>' '<binary>'
std::string build_command_prefix(const Env& env);

// The Windows spelling of that prefix, compiled on every host so that it is
// tested from any: `cd /d "<home>" && "<binary>"`.
//
// THE WORKING DIRECTORY IS THE HOME ON BOTH PLATFORMS (#726). xlings enters
// project mode by walking up from its working directory to a `.xlings.json`.
// Started from a project that has one -- a project whose own mcpp is pinned
// there -- the registry's xlings adopted that project and wrote the shims of
// mcpp's toolchain and payloads (`cl`, `link`, `cmake`, ...) into the
// project's SubOS, whose `bin` is on PATH wherever the project's shell is.
std::string windows_command_prefix(const Env& env);

// THE ENVIRONMENT OF ONE XLINGS INVOCATION (#614), decided once. Each entry is
// a variable, its value, and whether it is present at all. Global mode is an
// absent XLINGS_PROJECT_DIR, because xlings resolves its subos scope from that
// variable. The started xlings receives the decision (`invocation`); the
// displayed command spells it (`env -u` and `K=V`).
//
// XLINGS_ACTIVE_SUBOS IS ALWAYS ABSENT. A shell that ran `xlings subos use
// <name>` exports it, and xlings ranks it above the home's own `activeSubos`.
// It names a SubOS of the shell's xlings home; mcpp's registry is a different
// home, whose paths mcpp derives from `subos/default`. Inherited, it made the
// registry install mcpp's tools and a project's payloads into a SubOS of the
// shell's name, where mcpp does not look (measured on 2026.9.14.2: a fresh
// home's `ninja` and `patchelf` landed in `registry/subos/<name>/bin`, and the
// pkg-config view `mcpp::pkg_config_libdir()` names stayed empty).
struct InvocationVar {
    std::string name;
    std::string value;
    bool        present = true;
};
std::vector<InvocationVar> invocation_env(const Env& env);

// The runtime the home's `abi` link selects (`xlings config --runtime`).
void select_runtime(const Env& env, std::string_view runtimeId);

// Where the state an install writes lives, every link resolved: the home's
// `subos`, whose environment an install for a project saves as well
// (Provider::state_dir).
std::filesystem::path state_dir(const Env& env);

// Build full xlings interface command.
// <prefix> interface <capability> --args '<argsJson>' 2>/dev/null
std::string build_interface_command(const Env& env,
                                    std::string_view capability,
                                    std::string_view argsJson);

// ─── NDJSON event types ─────────────────────────────────────────────

using ProgressEvent = mcpp::provider::ProgressEvent;

using LogEvent = mcpp::provider::LogEvent;

using DataEvent = mcpp::provider::DataEvent;

using ErrorEvent = mcpp::provider::ErrorEvent;

using ResultEvent = mcpp::provider::ResultEvent;

using Event = mcpp::provider::Event;

// Parse one NDJSON line into an Event.
std::optional<Event> parse_event_line(std::string_view line);

// ─── Subprocess call ────────────────────────────────────────────────

using CallResult = mcpp::provider::CallResult;

// The error-level lines of an xlings invocation's stderr, the last `limit` of
// them (#614). A line is kept when it contains "error" in any case, contains
// `E_`, or starts with `[xim]`; a trailing carriage return is dropped. Exported
// so the selection is stated as a unit test rather than through a failing
// install.
std::vector<std::string> stderr_error_tail(std::string_view text, std::size_t limit = 20);

// The summary of the first error-level `diagnostic` record among `events` whose code is one of
// kNotFoundDiagnostics; a failed call that carries one ends with E_NOT_FOUND, on either transport.
std::optional<std::string> not_found_record(const std::vector<mcpp::provider::DataEvent>& events);
// The first error-level `diagnostic` record whose code is in `kDeclarationDiagnostics`, as an error
// of the port (E_DECLARATION): its summary and source, and its first action's command as the hint.
std::optional<mcpp::provider::ErrorEvent> declaration_record(const std::vector<mcpp::provider::DataEvent>& events);

using EventHandler = mcpp::provider::EventHandler;

std::expected<CallResult, std::string>
call(const Env& env, std::string_view capability,
     std::string_view argsJson, EventHandler* handler = nullptr);

// ─── Bootstrap progress types ───────────────────────────────────────

using BootstrapFile = mcpp::provider::BootstrapFile;

using BootstrapProgress = mcpp::provider::BootstrapProgress;

using BootstrapProgressCallback = mcpp::provider::BootstrapProgressCallback;

// A download's bounds (design 2026-10-19 §6.2, R5). xlings gives each source
// kSourceConnectTimeout to connect and kSourceIdleTimeout without a byte, then
// tries the next source; mcpp stops the install when a file has had neither a
// byte nor a new source for kDownloadStallTimeout. The parent's bound is the
// longer one: were they equal, a source that connects and then sends nothing
// would stop the install at the moment xlings gives the source up, and no
// install would reach its second source.
inline constexpr std::chrono::seconds kSourceConnectTimeout{8};
inline constexpr std::chrono::seconds kSourceIdleTimeout{30};
inline constexpr std::chrono::seconds kDownloadStallTimeout{kSourceIdleTimeout + std::chrono::seconds(15)};

// Parent-owned byte progress protection, independent of provider heartbeats
// and socket reads (DNS or a trickle of headers may produce neither body bytes
// nor a socket timeout). Time is injectable for the state-machine tests.
class DownloadWatchdog {
    struct File {
        double bytes = 0;
        int attempt = 0;
        bool finished = false;
        std::chrono::steady_clock::time_point progress;
    };
    std::map<std::string, File> files_;
    std::chrono::milliseconds idle_;
public:
    explicit DownloadWatchdog(std::chrono::milliseconds idle = kDownloadStallTimeout) : idle_(idle) {}
    void observe(const BootstrapProgress& progress,
                 std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()) {
        for (const auto& f : progress.files) {
            auto [it, added] = files_.try_emplace(f.name);
            auto& state = it->second;
            const bool inactive = f.finished || !f.started;
            // Queued files appear in the batch before obtaining a download
            // slot. Their active budget begins when they start, even before
            // the first source attempt or byte has been reported.
            if (added || (state.finished && !inactive)
                || f.sourceAttempt != state.attempt || f.downloadedBytes > state.bytes)
                state.progress = now;
            state.bytes = f.downloadedBytes;
            state.attempt = f.sourceAttempt;
            state.finished = inactive;
        }
    }
    std::string failure_reason(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()) const {
        for (const auto& [name, state] : files_) {
            if (!state.finished && now - state.progress >= idle_)
                return std::format("download '{}' made no byte progress or source change for {}s (attempt {})",
                    name, std::chrono::duration_cast<std::chrono::seconds>(now - state.progress).count(),
                    state.attempt);
        }
        return {};
    }
    bool expired(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()) const {
        return !failure_reason(now).empty();
    }
};

class InstallDeadline {
    DownloadWatchdog downloads_;
    std::chrono::steady_clock::time_point started_;
    std::chrono::milliseconds preparation_;
    bool downloadSeen_ = false, localWork_ = false;
public:
    explicit InstallDeadline(std::chrono::milliseconds preparation = std::chrono::seconds(120),
        std::chrono::milliseconds idle = kDownloadStallTimeout,
        std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now())
        : downloads_(idle), started_(start), preparation_(preparation) {}
    void observe(std::string_view line,
        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
    std::string failure_reason(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()) const {
        if (auto reason = downloads_.failure_reason(now); !reason.empty()) return reason;
        if (!downloadSeen_ && !localWork_ && now - started_ >= preparation_)
            return "provider preparation made no download or local-work progress";
        return {};
    }
    bool expired(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()) const {
        return !failure_reason(now).empty();
    }
};

mcpp::provider::NetworkReport network_check(const Env& env, std::chrono::milliseconds budget);

// One structured install with native source/byte progress, an optional
// callback (otherwise the common download renderer), and parent-owned bounds.
int install_with_progress(const Env& env, std::string_view target,
                          const BootstrapProgressCallback& cb,
                          bool quiet = false);

// Run direct `xlings install <target> -y`.
// Used as a fallback when the NDJSON interface install path fails.
int install_direct(const Env& env, std::string_view target, bool quiet = false);
// `xlings download <refs> --to <dir> --with-index` and `xlings install --from
// <dir> <refs>` (xlings 2026.11.21.1), their lines shown as install_direct's.
int download_to(const Env& env, std::span<const std::string> refs, const std::filesystem::path& dir);
int install_from(const Env& env, const std::filesystem::path& dir, std::span<const std::string> refs);
std::vector<std::string> home_tools();
// `xlings self clean [--dry-run]` in the home: the store's collection, which
// keeps what the home's environments, their dependency closure and the owners'
// roots reference (xlings' store-roots specification).
std::expected<mcpp::provider::StoreCollection, std::string> collect_store(const Env& env, bool dryRun);
std::string adopt_index_snapshot(const Env& env, std::string_view name, const std::filesystem::path& snapshot);
// The builtin registry made, from mcpp's record of its statement, when it is not yet; with `bundle`,
// from that bundle's index snapshots and archives (libxlings' CreateOptions::bundle). A registry of
// the machine's xlings is that xlings'. False when it could not be made.
bool make_registry(const Env& env, const std::filesystem::path& bundle = {});

// ─── Sandbox lifecycle ──────────────────────────────────────────────

// States what mcpp declares. For the home (no project directory): its indexes and its mirror, through
// the provider (`init_home`; the builtin registry by the linked library). For a project
// (`env.projectDir`): the declaration `<projectDir>/xlings.toml` (design 2026-12-18 §5.7), which mcpp
// generates and the provider reads; its state beside it is the provider's.
//
// `mirror` is the region the home downloads from first, `CN` or `GLOBAL`,
// which mcpp chose (mcpp.provider.network) or the user stated; empty writes no
// key. A project's file states none, so the home's applies: xlings lets a
// project's `mirror` override the home's, and the `auto` once written there
// is no region to xlings -- it took GitHub first whatever the home chose.
// The project's build-environment payload (L-1), materialized 1:1 into the
// `.xlings.json` keys xlings already understands. Plain types (no manifest
// dependency); the caller fills it from a manifest's [xlings] section.
using ProjectEnv = mcpp::provider::ProjectEnv;

// One index_repos entry for seed_xlings_json. `artifact`/`source` are the
// xlings >= 0.4.68 per-repo artifact-sync fields (#269); empty means "do not
// emit the key", which keeps pre-artifact output byte-identical and matches
// xlings' "undeclared = plain git" semantics. Older xlings ignores both keys.
using SeedRepo = mcpp::provider::SeedRepo;

void seed_xlings_json(const Env& env,
                      std::span<const SeedRepo> repos,
                      std::string_view mirror = {},
                      const ProjectEnv& penv = {});

// mcpp's record of the indexes it stated for a registry, beside it: what declared_indices reads, so
// the provider's configuration is never read back (design 2026-12-18 D24).
inline constexpr std::string_view kRegistryRecord = ".mcpp-registry.json";

// The home's mirror, set and read through the provider (`set_index_mirror`, `index_mirror`); a
// setting that failed answers with the provider's words.
std::expected<void, std::string> config_set_mirror(const Env& env, std::string_view mirror);
// The mirror the home downloads from; empty when it states none.
std::string configured_mirror(const Env& env);

// The first record of `kind` a capability answered, or why there is none.
std::expected<nlohmann::json, std::string>
capability_record(const Env& env, std::string_view capability, const nlohmann::json& args, std::string_view kind);

// The store's upstreams (`set_store_upstreams`), the copies an upstream holds too
// (`store_duplicates`), and one copy replaced by a link to the upstream's (`link_to_upstream`;
// empty, or why not).
void set_upstreams(const Env& env, std::span<const mcpp::provider::Upstream> upstreams);
std::vector<mcpp::provider::Duplicate> duplicates(const Env& env);
std::string link_to_upstream(const Env& env, const mcpp::provider::Duplicate& d);

// Run xlings self init.
void ensure_init(const Env& env, bool quiet);

// Ensure patchelf is installed.
void ensure_patchelf(const Env& env, bool quiet,
                     const BootstrapProgressCallback& cb);

// Ensure ninja is installed.
void ensure_ninja(const Env& env, bool quiet,
                  const BootstrapProgressCallback& cb);

// The builtin registry's entry, the pinned okrun: installed, and stated as the registry's entry.
void ensure_runner(const Env& env, bool quiet, const BootstrapProgressCallback& cb);

// Fast, side-effect-free probe for a usable nasm (>= 2.16): PATH first (CI
// images ship one), the mcpp sandbox second. NEVER triggers an install —
// pure lookup. A build that needs to *provision* nasm goes through the
// toolchain's synchronous fetcher gate
// (mcpp::pm::Fetcher::resolve_xpkg_path("xim:nasm@<version>", PayloadIntent::Use,
// ...)) from mcpp.build.prepare, the same gate the compiler toolchain uses:
// this module is a LEAF dependency and must not import mcpp.config /
// mcpp.fetcher (#232 — the old bespoke `ensure_nasm` install path skipped
// the index refresh and downgraded install failure to a warning).
std::optional<std::filesystem::path> find_usable_nasm(const Env& env);

// Whether `find_usable_nasm` answered with the host's assembler rather than
// the sandbox's. A host tool that reaches a build is named in the report.
bool nasm_is_from_host(const Env& env, const std::filesystem::path& bin);

// Locate an already-installed nasm inside the mcpp sandbox
// ($XLINGS_HOME/data/xpkgs/xim-x-nasm/<version>/...). Pure lookup: no PATH
// probe, no install. Called lazily — only when a build plan actually
// contains .asm units — after a provisioning gate has landed the package;
// the caller HARD-FAILS on nullopt, never silently skips assembly sources.
std::optional<std::filesystem::path> find_sandbox_nasm(const Env& env);

// ─── Index freshness ────────────────────────────────────────────────

// How long a just-completed index sync suppresses the next one.
//
// Re-running a multi-repo sync because a SECOND package is also missing cannot
// help: the first sync already fetched everything upstream had, so a package
// still absent afterwards is absent upstream. Lives here, in the leaf module,
// because both users need it and the policy layer (mcpp.pm.index_refresh)
// imports this module — the reverse would be a cycle.
inline constexpr std::int64_t kIndexRefreshDebounceSeconds = mcpp::provider::kIndexRefreshDebounceSeconds;

// ─── Bounds on the xlings children mcpp starts (#648 A3) ───────────────
//
// Every xlings invocation on the planning path is started by mcpp.run in a
// unit of its own (a process group, a job object on Windows) that ends with
// mcpp, and it is bounded. Before, an `xlings update`
// on a connection that never answered held `emit build-database` for eleven
// minutes, and outlived the mcpp its caller had killed.
//
// Which bound fits depends on what the child says while it works:
//   - the index refresh prints little and is small: a TOTAL bound, configured
//     by `[index] refresh_timeout`. A timed-out refresh is a failed refresh,
//     which the build already survives when the local index can answer;
//   - an install through the NDJSON interface emits a heartbeat after five
//     seconds of silence (xlings interface.cpp), so no output for
//     kInterfaceIdleTimeout means the xlings process itself is wedged, while a
//     slow download that makes progress is never cut short: an IDLE bound;
//   - a direct `xlings install -y` has its output sent to the null device, so
//     only a total bound can apply, and it is generous: a toolchain archive on a
//     slow link is not a hang;
//   - a local command (the one-time sandbox init) gets a total bound.
inline constexpr std::chrono::seconds kDefaultIndexRefreshTimeout = mcpp::provider::kDefaultIndexRefreshTimeout;
inline constexpr std::chrono::seconds kInterfaceIdleTimeout{300};
inline constexpr std::chrono::seconds kDirectInstallTimeout{3 * 3600};
inline constexpr std::chrono::seconds kLocalCommandTimeout{600};

// Set once from `[index] refresh_timeout` when the configuration is loaded;
// zero or negative restores the default.
void set_index_refresh_timeout(std::chrono::seconds timeout);
std::chrono::seconds index_refresh_timeout();

// Check whether the default mcpplibs index data exists and is fresh
// (within ttlSeconds).
// Returns true if index is present and fresh, false otherwise.
bool is_index_fresh(const Env& env, std::int64_t ttlSeconds);

// Check whether xlings' official xim index data exists and is fresh.
// This is separate from mcpp's default mcpplibs index because xlings
// toolchains live in xim-pkgindex, while modular libraries live in mcpplibs.
bool is_official_index_fresh(const Env& env, std::int64_t ttlSeconds);

// Check whether a specific package file exists in xlings' official xim index
// and the index is fresh. This catches restored CI caches that have an index
// directory and marker but predate a package added later.
bool is_official_package_index_fresh(const Env& env,
                                     std::string_view packageName,
                                     std::int64_t ttlSeconds);

// Run `xlings update` to refresh all index repos. Streams output to stderr.
// Returns the xlings exit code.
std::expected<void, std::string> update_index(const Env& env, bool quiet = false);

// Ensure the local index is present and fresh. Runs `xlings update` if
// the index is missing or older than ttlSeconds. Idempotent and quiet
// when no update is needed.
void ensure_index_fresh(const Env& env, std::int64_t ttlSeconds, bool quiet = false);

// Whether xlings' official xim index on disk carries a descriptor for
// `packageName`. Offline and read-only. Whether a miss may refresh the index is
// not decided here: that is mcpp.pm.refresh_policy's `decide_for_miss`, so
// `[index] auto_refresh`, `--offline` and the debounce apply to it as they do
// to every other refresh (mcpp-community/mcpp#648 A5).
bool official_package_present(const Env& env, std::string_view packageName);

// ─── Index status (read-only, offline) ──────────────────────────────
// Snapshot of a local index directory — computed without touching the
// network, for `mcpp index status`.
using IndexStatus = mcpp::provider::IndexStatus;
IndexStatus default_index_status(const Env& env, std::int64_t ttlSeconds);
IndexStatus official_index_status(const Env& env, std::int64_t ttlSeconds);

// The index's own content identity, as written by xlings into
// `<indexDir>/.xlings-index-version` when it materializes the tree.
//
// OPAQUE BY CONTRACT. Observed values are a 7-char short sha for the artifact-
// distributed indexes (`mcpp-index-8d67478.tar.gz` → `8d67478`) but a DATE
// VERSION for the sub-indexes (`xim-index-awesome-2026.7.30.1.tar.gz` →
// `2026.7.30.1`). Never parse it, never assume a length — only compare it for
// equality and print it. Returns nullopt when the file is missing (a local
// `path` index has none) or blank; callers must degrade, never hard-fail.
std::optional<std::string> index_revision(const std::filesystem::path& indexDir);

// What the xlings at `binary` is (`xlings interface --version`, protocol
// 1.10+): its version, protocol, capabilities, features and home layouts;
// `answered` false for an xlings before the handshake.
mcpp::provider::ProviderInfo describe(const std::filesystem::path& binary,
    std::chrono::milliseconds budget = std::chrono::seconds(3));

// Why that xlings cannot serve this mcpp (design 2026-10-16 §12): empty when
// it can. The pinned version, and every feature mcpp relies on.
std::string unmet(const mcpp::provider::ProviderInfo& info);

// The home the xlings at `binary` uses for the person running mcpp, as it
// answers (`interface env`) in this process's environment; nothing when it
// does not answer (design 2026-12-18 D22: mcpp does not infer a layering).
std::optional<std::filesystem::path> home_answered(const std::filesystem::path& binary);

} // namespace mcpp::provider::xlings
