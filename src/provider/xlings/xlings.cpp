// mcpp.provider.xlings — the implementation: how mcpp starts xlings, reads
// its events and keeps its home.
module mcpp.provider.xlings;

import std;
import mcpplibs.mwrap.libc;
import mcpp.provider;
import mcpp.pm.compat;
import mcpp.pm.index_contract;
import mcpplibs.os.platform;
import mcpp.invocation;
import mcpp.effects;
import mcpp.build.command_line;
import mcpp.run;
import mcpp.runtime.launch_env;
import mcpp.home.files;
import mcpp.log;
import mcpp.ui;                 // closing notices of the refresh guard
import mcpp.diag;
import mcpp.provider.network;   // the mirror's advice, slow downloads
import mcpp.home;
import mcpp.xpkg_version;
import mcpp.version_req;
import mcpp.manifest.xpkg;      // the runtime deps a payload's descriptor declares
import mcpp.toolchain.platform; // ...for this host
import nlohmann.json;
import mcpp.libs.json_fields;
import mcpplibs.os.fs;
import mcpplibs.os.env;
import mcpp.libs.path_identity;
import mcpp.provider.xlings.inprocess;
import mcpp.compat.registry_statement;
import mcpp.compat.registry_entry;
import mcpp.libs.toml;
import mcpp.upgrade;            // a sync the update notice reads

namespace libc = mcpplibs::mwrap::libc::macros;

namespace mcpp::provider::xlings {
// How mcpp starts xlings: `args` after the binary, the environment
// `invocation_env` decides with the sandbox's `bin` in front of PATH, and the
// home as the working directory (#726). The environment is the started
// program's alone: mcpp's own is the same after the invocation as before it,
// so a build that installed a payload starts ninja with the environment a
// build that installed nothing does (the sandbox's `bin` holds the shims
// `xim:llvm` registers on Windows -- `cl`, `link`, `lib`, `rc` -- which
// vcpkg's compiler detection met in front of MSVC's tools when the PATH
// prefix outlived an invocation).
struct Invocation {
    std::vector<std::string> argv;
    mcpp::run::Options       options;
};
Invocation invocation(const Env& env, std::vector<std::string> args);

// The transport under every capability (design 2026-12-18 D4, §5.4): the xlings program's
// interface, a process of `xlings interface <capability> --args <json>`; or, when the Location names
// no program (the builtin registry), the linked library. Either way `inv.options.on_line` hears the
// interface's NDJSON lines (or `output` collects them), and `should_stop` stops it.
mcpp::run::RunResult execute_(const Env& env, const Invocation& inv);

// The capability's invocation (`interface <capability> --args <json>`).
Invocation capability_invocation(const Env& env, std::string_view capability, std::string_view argsJson);

}  // namespace mcpp::provider::xlings

// ═══════════════════════════════════════════════════════════════════════
// Implementation
// ═══════════════════════════════════════════════════════════════════════

namespace mcpp::provider::xlings {

namespace {

// Right-pad a verb to 12 columns for bootstrap status lines, on standard
// error: the stream mcpp.ui narrates on.
// THROUGH THE NARRATION STREAM'S ONE WRITER (design 2026-11-27 §3.11.2, point
// 4). A line written to standard error beside mcpp.ui moved the cursor under a
// live region the module had drawn, so its next frame rose one row too few and
// left the first bar of a download on the screen.
void print_status(std::string_view verb, std::string_view msg) {
    mcpp::ui::status(verb, msg);
}

// Which source a download is taken from: said when it changes after the first
// attempt (a retry on another host is news); the first attempt is in -v.
void print_source(std::string_view name, std::string_view host, int attempt) {
    if (attempt <= 1)
        mcpp::log::verbose("xlings", std::format("{} from {} (attempt {})", name, host, attempt));
    else
        print_status("Source", std::format("{} {} (attempt {})", name, host, attempt));
}

// WHAT A PACKAGE'S HOOKS SAID TO THE USER (protocol 1.20, `install_notices`):
// a recipe's `log.warn` and `log.error`, by package, which an earlier provider
// did not pass on (openxlings/xlings#721). Stated as notes once the install has
// ended: they change nothing mcpp does, so `--strict` does not make a recipe's
// words refuse a build. At most eight lines a package, as the provider's own
// command line shows them; the rest is in the hook's log, which is named.
void state_install_notices(std::string_view payloadJson) {
    constexpr std::size_t kLines = 8;
    const auto j = nlohmann::json::parse(payloadJson, nullptr, false);
    if (!j.is_object() || !j.contains("packages") || !j["packages"].is_array()) return;
    for (const auto& p : j["packages"]) {
        if (!p.is_object() || !p.contains("notices") || !p["notices"].is_array()) continue;
        const auto package = p.value("package", std::string{});
        const auto& notices = p["notices"];
        for (std::size_t i = 0; i < std::min(kLines, notices.size()); ++i) {
            const auto& n = notices[i];
            if (!n.is_object()) continue;
            const auto hook = n.value("hook", std::string{});
            mcpp::diag::note("xlings/hook", std::format("{}: {} (its {}hook{})", package, n.value("text", std::string{}),
                                                        hook.empty() ? "" : hook + " ",
                                                        n.value("level", std::string{}) == "error" ? ", as an error" : ""));
        }
        if (notices.size() > kLines) {
            const auto log = p.contains("logs") && p["logs"].is_array() && !p["logs"].empty() && p["logs"][0].is_string()
                ? p["logs"][0].get<std::string>() : std::string("the provider's log");
            mcpp::diag::note("xlings/hook", std::format("{}: {} more lines in {}", package, notices.size() - kLines, log));
        }
    }
}

// A SCOPE'S STATE THE PROVIDER KEPT ASIDE AND REBUILT (xlings 2026.12.19.1, `scope.state_rebuilt`;
// design 2026-12-18 §5.13): the state of mcpp's scope is derived, each payload it registered is in
// the store, and the install that wanted one registered it again without a download. Said once, as
// the provider worded it; the unreadable file stays beside the new one.
void state_rebuilt_scope(std::string_view payloadJson) {
    const auto record = nlohmann::json::parse(payloadJson, nullptr, false);
    if (!record.is_object() || record.value("code", std::string{}) != "scope.state_rebuilt") return;
    mcpp::diag::note("provider/scope-state-rebuilt", record.value("summary", std::string{}));
}

std::filesystem::path default_index_dir(const Env& env) {
    return paths::index_dir_of(env, "mcpplibs");
}

std::filesystem::path official_index_dir(const Env& env) {
    return paths::index_data(env) / "xim-pkgindex";
}

std::filesystem::path index_pkgs_dir(const std::filesystem::path& indexDir) {
    return indexDir / "pkgs";
}

// AN INDEX IS PRESENT WHEN ITS PACKAGES ARE. A reader that finds none reports no local package
// index (`index_status_for`), and a refresh beside another process waits for it
// (`every_index_present`): one judgement, so that a directory another process has made and not
// yet filled is absent to both (mcpp#927).
bool index_present(const std::filesystem::path& indexDir) {
    std::error_code ec;
    return std::filesystem::exists(index_pkgs_dir(indexDir), ec) && !ec;
}

std::filesystem::path index_refresh_marker(const std::filesystem::path& indexDir) {
    return indexDir / ".mcpp-index-updated";
}

std::filesystem::path index_version_file(const std::filesystem::path& indexDir) {
    return indexDir / ".xlings-index-version";
}

std::filesystem::path official_package_file(const Env& env, std::string_view packageName) {
    if (packageName.empty()) return {};
    std::string name(packageName);
    return official_index_dir(env) / "pkgs" / std::string(1, name[0]) / (name + ".lua");
}

bool official_index_cache_matches_package_file(const Env& env,
                                               std::string_view packageName) {
    auto cache = official_index_dir(env) / ".xlings-index-cache.json";
    if (!std::filesystem::exists(cache)) return true;

    auto pkg = official_package_file(env, packageName);
    if (pkg.empty()) return false;

    std::ifstream is(cache);
    if (!is) return false;
    std::string body((std::istreambuf_iterator<char>(is)), {});
    auto rawPath = pkg.string();
    return body.find(rawPath) != std::string::npos
        || body.find(mcpp::libs::json_fields::escaped(rawPath)) != std::string::npos;
}

void mark_index_refreshed(const std::filesystem::path& indexDir) {
    if (!index_present(indexDir)) return;
    std::error_code ec;
    std::filesystem::create_directories(indexDir, ec);
    auto marker = index_refresh_marker(indexDir);
    {
        std::ofstream os(marker, std::ios::trunc);
        if (!os) return;
        os << "ok\n";
    }
    std::filesystem::last_write_time(
        marker, std::filesystem::file_time_type::clock::now(), ec);
}

void mark_known_indexes_refreshed(const Env& env) {
    // Project-scoped envs used to return early here, which left the global
    // indexes unmarked whenever a project with custom `[indices]` triggered the
    // sync — so `mcpp index status` reported "unknown" forever on exactly the
    // machines that refresh most. The marker is advisory (it debounces and it
    // dates the status line; it is NOT what decides whether a refresh is
    // needed), so marking it from either env is both safe and more accurate.
    mark_index_refreshed(default_index_dir(env));
    mark_index_refreshed(official_index_dir(env));
}

bool is_index_dir_fresh(const std::filesystem::path& indexDir, std::int64_t ttlSeconds) {
    std::error_code ec;
    if (!index_present(indexDir)) return false;

    auto marker = index_refresh_marker(indexDir);
    if (!std::filesystem::exists(marker)) return false;

    auto newest = std::filesystem::last_write_time(marker, ec);
    if (ec) return false;

    auto now = std::filesystem::file_time_type::clock::now();
    auto age = std::chrono::duration_cast<std::chrono::seconds>(now - newest);
    // A marker stamped in the FUTURE yields a negative age, which the plain
    // `age < ttl` test read as "fresh" — and stayed fresh until the wall clock
    // caught up, potentially for years. Future timestamps are routine: clock
    // skew in containers/VMs, a tar that preserved mtimes, a restored CI cache.
    // An unusable timestamp means "unknown", and unknown must mean stale.
    if (age.count() < 0) return false;
    return age.count() < ttlSeconds;
}

// The time since the index's refresh marker was last touched; none if the
// marker is missing/unreadable. Read-only — no network, no side effects.
std::optional<std::chrono::milliseconds> index_age(const std::filesystem::path& indexDir) {
    std::error_code ec;
    auto marker = index_refresh_marker(indexDir);
    auto newest = std::filesystem::last_write_time(marker, ec);
    if (ec) return std::nullopt;
    auto now = std::filesystem::file_time_type::clock::now();
    auto age = std::chrono::floor<std::chrono::milliseconds>(now - newest);
    if (age.count() < 0) return std::nullopt;   // future stamp → "unknown", same rule as above
    return age;
}

// Defined inside the anonymous namespace so `index_status_for` (also here) can
// use it; the exported `index_revision` below forwards to it.
std::optional<std::string> read_index_revision(const std::filesystem::path& indexDir) {
    std::ifstream is(index_version_file(indexDir), std::ios::binary);
    if (!is) return std::nullopt;
    std::string body((std::istreambuf_iterator<char>(is)), {});
    // The observed files carry no trailing newline, but trim anyway: this value
    // is compared for equality and printed, and a stray \r from a Windows-side
    // writer would otherwise turn "same rev" into "changed rev" every run.
    auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
    while (!body.empty() && isSpace(static_cast<unsigned char>(body.back())))
        body.pop_back();
    std::size_t b = 0;
    while (b < body.size() && isSpace(static_cast<unsigned char>(body[b]))) ++b;
    body.erase(0, b);
    if (body.empty()) return std::nullopt;
    return body;
}

IndexStatus index_status_for(const std::filesystem::path& indexDir,
                             std::int64_t ttlSeconds) {
    return IndexStatus{
        .dir        = indexDir,
        .present    = index_present(indexDir),
        .fresh      = is_index_dir_fresh(indexDir, ttlSeconds),
        .age        = index_age(indexDir),
        .rev        = read_index_revision(indexDir),
    };
}

// Replaced whole: another mcpp may be reading the file (a declaration, a record) as it is written.
void write_file(const std::filesystem::path& p, std::string_view content) {
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    (void)mcpp::home::write_replacing(p, content);
}

} // anonymous namespace

// ─── Index identity ─────────────────────────────────────────────────

std::optional<std::string> index_revision(const std::filesystem::path& indexDir) {
    return read_index_revision(indexDir);
}

// ─── The handshake ──────────────────────────────────────────────────

mcpp::provider::ProviderInfo describe(const std::filesystem::path& binary,
                                    std::chrono::milliseconds budget) {
    using namespace std::chrono;
    const auto deadline = steady_clock::now() + budget;
    // Older clients can adopt or journal a home before answering a query.
    // The handshake describes the binary, so ask it outside the user's home.
    static std::mutex mutex;
    static std::map<std::tuple<std::filesystem::path, std::uintmax_t,
        std::filesystem::file_time_type>, mcpp::provider::ProviderInfo> cache;
    std::lock_guard lock(mutex);
    mcpp::provider::ProviderInfo info;
    std::error_code ec;
    const auto executable = std::filesystem::absolute(binary, ec);
    if (ec) return info;
    const auto size = std::filesystem::file_size(executable, ec);
    if (ec) return info;
    const auto modified = std::filesystem::last_write_time(executable, ec);
    if (ec) return info;
    const auto key = std::tuple{executable, size, modified};
    if (auto it = cache.find(key); it != cache.end()) return it->second;
    // AND ACROSS PROCESSES (design 2026-10-26 §8): the answer describes the
    // binary, so it is kept under the home keyed as the in-process cache is,
    // by the file's path, size and modification time. Every query (`emit
    // build-database`, `toolchain list`) started a process for it.
    const auto parse = [&](const nlohmann::json& j) {
        const auto strings = [&](const char* field) {
            std::vector<std::string> values;
            if (j.contains(field) && j[field].is_array())
                for (const auto& value : j[field]) if (value.is_string()) values.push_back(value.get<std::string>());
            return values;
        };
        info.version = j.value("version", std::string{});
        info.protocol = j.value("protocol_version", std::string{});
        info.capabilities = strings("capabilities");
        info.features = strings("features");
        info.homeLayouts.clear();
        if (j.contains("home_layouts") && j["home_layouts"].is_array())
            for (const auto& value : j["home_layouts"]) if (value.is_number_integer()) info.homeLayouts.push_back(value.get<int>());
        info.answered = !info.version.empty();
    };
    const auto stamp = std::format("{}\t{}\t{}", executable.generic_string(),
        static_cast<std::uint64_t>(size), static_cast<std::int64_t>(modified.time_since_epoch().count()));
    const auto persisted = mcpp::home::root() / "cache" / "provider-handshake"
                         / (std::format("{:016x}", std::hash<std::string>{}(stamp)) + ".json");
    if (std::ifstream in(persisted, std::ios::binary); in) {
        auto j = nlohmann::json::parse(in, nullptr, false);
        if (j.is_object() && j.value("stamp", std::string{}) == stamp && j.contains("answer")) {
            parse(j["answer"]);
            if (info.answered) {
                cache.emplace(key, info);
                return info;
            }
            info = {};
        }
    }
    const auto temporary = std::filesystem::temp_directory_path(ec);
    if (ec) return info;
    const auto home = temporary / std::format("mcpp-provider-handshake-{}-{}",
        steady_clock::now().time_since_epoch().count(), std::random_device{}());
    if (!std::filesystem::create_directory(home, ec) || ec) return info;
    struct Cleanup {
        std::filesystem::path home;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(home, error); }
    } cleanup{home};
    try {
        const auto remaining = duration_cast<milliseconds>(deadline - steady_clock::now());
        if (remaining <= milliseconds::zero()) return info;
        auto inv = invocation(Env{executable, home, {}}, { "interface", "--version" });
        inv.argv.front() = mcpp::home::spelling(executable);
        inv.options.cwd = mcpp::home::spelling(home);
        inv.options.streams = mcpp::run::Streams::output;
        inv.options.total = remaining;
        inv.options.report_spawn_failure = false;
        const auto output = mcpp::run::execute(inv.argv, inv.options);
        const bool timedOut = output.timed_out;
        const auto j = !timedOut && output.exit_code == 0
            ? nlohmann::json::parse(output.output, nullptr, false) : nlohmann::json{};
        if (j.is_object()) {
            parse(j);
            // Written only by a run that writes the global cache, for the
            // reason the probe cache gives.
            if (info.answered && mcpp::effects::writes_global_cache()
                && std::filesystem::is_directory(mcpp::home::root(), ec)) {
                std::filesystem::create_directories(persisted.parent_path(), ec);
                auto tmp = persisted;
                tmp += std::format(".{:x}", std::random_device{}());
                { std::ofstream(tmp, std::ios::binary) << nlohmann::json{{"stamp", stamp}, {"answer", j}}.dump(); }
                std::filesystem::rename(tmp, persisted, ec);
                if (ec) std::filesystem::remove(tmp, ec);
            }
        }
    } catch (const std::exception&) { info = {}; }
    cache.emplace(key, info);
    return info;
}

std::optional<std::filesystem::path> home_answered(const std::filesystem::path& binary) {
    mcpp::run::Options options;
    options.streams = mcpp::run::Streams::output;
    options.total = std::chrono::seconds(10);
    options.report_spawn_failure = false;
    const auto out = mcpp::run::execute({mcpp::home::spelling(binary), "interface", "env"}, options);
    if (out.timed_out || out.exit_code != 0) return std::nullopt;
    std::istringstream lines(out.output);
    for (std::string line; std::getline(lines, line);) {
        const auto j = nlohmann::json::parse(line, nullptr, false);
        if (!j.is_object() || j.value("kind", std::string{}) != "data" || j.value("dataKind", std::string{}) != "env")
            continue;
        const auto payload = j.contains("payload") ? j["payload"] : nlohmann::json{};
        const auto home = payload.is_object() ? payload.value("xlingsHome", std::string{}) : std::string{};
        if (!home.empty()) return std::filesystem::path(home);
    }
    return std::nullopt;
}

std::string unmet(const mcpp::provider::ProviderInfo& info) {
    if (!info.answered) return "answers no handshake (an xlings before 2026.10.16.1)";
    // The linked library is the version mcpp was built with: it meets the table by construction.
    if (info.protocol.starts_with("libxlings-")) return {};
    for (auto feature : kRequiredFeatures)
        if (std::ranges::find(info.features, feature) == info.features.end())
            return std::format("does not offer `{}`", feature);
    for (auto capability : kRequiredCapabilities)
        if (std::ranges::find(info.capabilities, capability) == info.capabilities.end())
            return std::format("does not offer the capability `{}`", capability);
    return {};
}

// ─── Shell quoting ──────────────────────────────────────────────────

std::string shq(std::string_view s) {
    return mcpp::build::command_line::quote(s);
}

// The same, for an argument that may carry a shell metacharacter -- which the
// JSON payloads below do, and which a version constraint spelled `>=` does.
// See `quote_windows_through_cmd` for what `shq` alone leaves unprotected.
std::string shq_meta(std::string_view s) {
    return mcpp::build::command_line::quote_through_shell(s);
}

// ─── Path helpers ───────────────────────────────────────────────────

namespace paths {

std::filesystem::path xpkgs_base(const Env& env) {
    return env.home / "data" / "xpkgs";
}

std::filesystem::path sandbox_bin(const Env& env) {
    return env.home / "subos" / "default" / "bin";
}

std::filesystem::path sysroot(const Env& env) {
    return env.home / "subos" / "default";
}

std::filesystem::path xim_tool_root(const Env& env, std::string_view tool) {
    return xpkgs_base(env) / std::format("xim-x-{}", tool);
}

std::filesystem::path xim_tool(const Env& env, std::string_view tool,
                               std::string_view version) {
    return xpkgs_base(env) / std::format("xim-x-{}", tool) / std::string(version);
}

// Parse `[<ns>:]<name>[@<version>]` exactly as a manifest writes it.
XpkgRef parse_xpkg_ref(std::string_view spec) { return mcpp::provider::parse_ref(spec); }

// Where that package's payload is, or nullopt if it is not installed.
//
// THE ANSWER IS XLINGS' ANSWER. The address was resolved by xlings, so the
// payload it selected is found with xlings' grammar (mcpp.xpkg_version), not
// with the Cargo grammar mcpp reads its own dependencies with. They disagree
// where it matters (#712): `libglvnd@1.7` installed `1.7.0.1`, and the Cargo
// reading of `1.7` could not see a four-segment directory at all, so
// `mcpp::xpkg_dir` answered "" for a payload that was on disk.
//
// The request selects among the installed directories exactly as xlings would
// among index keys (`select_installed`): a literal name first, then a bare
// version of three or more segments as written-prefix equality (1.8.12 matches
// 1.8.12.x and never 1.9.0), one or two segments as a prefix range, operators
// as ranges; with no version, the highest installed one.
std::optional<std::filesystem::path>
xpkg_payload(const Env& env, const XpkgRef& ref) {
    if (auto recorded = recorded_payload(env, ref)) return recorded;
    for (const auto& store : stores(env))
        if (auto found = xpkg_payload_at(store, ref)) return found;
    return std::nullopt;
}

std::string source_release(std::string_view version) {
    return inprocess::release_of(version, mcpp::toolchain::platform::xpkg_platform());
}

std::optional<std::string>
pick_release(std::string_view entry, const std::vector<std::string>& installed, std::string_view request) {
    if (std::ranges::find(installed, request) != installed.end()) return std::string(request);
    std::vector<std::string> own;
    std::ranges::copy_if(installed, std::back_inserter(own),
                         [&](const std::string& version) { return inprocess::own_release(entry, version); });
    if (auto pick = mcpp::xpkg_version::select_installed(own, request)) return pick;
    return mcpp::xpkg_version::select_installed(installed, request);
}

std::optional<std::filesystem::path>
xpkg_payload_at(const std::filesystem::path& xpkgsBase, const XpkgRef& ref) {
    if (ref.name.empty()) return std::nullopt;
    const auto root = xpkgsBase / std::format("{}-x-{}", ref.ns, ref.name);
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec)) return std::nullopt;
    std::vector<std::string> installed;
    for (auto const& e : std::filesystem::directory_iterator(root, ec))
        if (e.is_directory(ec)) installed.push_back(e.path().filename().string());
    auto pick = pick_release(root.filename().string(), installed, ref.version);
    if (!pick) return std::nullopt;
    return root / *pick;
}


// ─── Resolution records ────────────────────────────────────────────

namespace {

// One file per (xpkgs base, address). The address is canonicalised through
// parse_xpkg_ref, so `libglvnd@1.7` and `xim:libglvnd@1.7` share a record, and
// the base is part of the key, so two homes never answer for each other.
std::filesystem::path record_path(const Env& env, const XpkgRef& ref) {
    std::uint64_t h = 1469598103934665603ull;   // FNV-1a
    const auto key = std::format("{}\n{}:{}@{}",
        xpkgs_base(env).generic_string(), ref.ns, ref.name, ref.version);
    for (unsigned char ch : key) { h ^= ch; h *= 1099511628211ull; }
    return mcpp::home::root() / "provisioned" / "resolved"
         / std::format("{:016x}.json", h);
}

} // namespace

std::vector<ResolvedTarget> parse_install_targets(std::string_view payloadJson) {
    std::vector<ResolvedTarget> out;
    auto j = nlohmann::json::parse(payloadJson, nullptr, /*allow_exceptions=*/false);
    if (!j.is_object() || !j.contains("targets") || !j["targets"].is_array()) return out;
    for (auto const& t : j["targets"]) {
        if (!t.is_object()) continue;
        ResolvedTarget r;
        r.request    = mcpp::libs::json_fields::text(t, "request");
        r.ns         = mcpp::libs::json_fields::text(t, "namespace");
        r.name       = mcpp::libs::json_fields::text(t, "name");
        r.version    = mcpp::libs::json_fields::text(t, "version");
        r.status     = mcpp::libs::json_fields::text(t, "status");
        r.payloadDir = mcpp::libs::json_fields::text(t, "payload_dir");
        if (t.contains("revision") && t["revision"].is_number_integer())
            r.revision = t["revision"].get<int>();
        if (!r.request.empty()) out.push_back(std::move(r));
    }
    return out;
}

void record_resolutions(const Env& env, std::span<const ResolvedTarget> targets) {
    for (auto const& t : targets) {
        if (t.status == "failed" || t.payloadDir.empty()) continue;
        std::error_code ec;
        if (!std::filesystem::is_directory(t.payloadDir, ec)) continue;
        const auto path = record_path(env, parse_xpkg_ref(t.request));
        std::filesystem::create_directories(path.parent_path(), ec);
        nlohmann::json j;
        j["request"]     = t.request;
        j["namespace"]   = t.ns;
        j["name"]        = t.name;
        j["version"]     = t.version;
        j["revision"]    = t.revision;
        j["payload_dir"] = t.payloadDir.generic_string();
        auto tmp = path;
        tmp += std::format(".{}.tmp",
            std::chrono::steady_clock::now().time_since_epoch().count());
        {
            std::ofstream o{tmp, std::ios::binary | std::ios::trunc};
            if (!o) continue;
            o << j.dump();
        }
        std::filesystem::rename(tmp, path, ec);
        if (ec) std::filesystem::remove(tmp, ec);
    }
}

namespace {
// The provider's record in a payload; not an object: none there.
nlohmann::json install_record(const std::filesystem::path& payloadDir) {
    std::ifstream in{payloadDir / ".xpkg-install.json", std::ios::binary};
    return nlohmann::json::parse(in, nullptr, /*allow_exceptions=*/false);
}
} // namespace

std::optional<int> installed_revision(const std::filesystem::path& payloadDir) {
    const auto j = install_record(payloadDir);
    if (!j.is_object()) return std::nullopt;
    if (!j.contains("revision") || !j["revision"].is_number_integer()) return 0;
    return j["revision"].get<int>();
}

bool install_failed(const std::filesystem::path& payloadDir) {
    const auto j = install_record(payloadDir);
    return j.is_object() && j.contains("incomplete") && j["incomplete"].is_boolean() && j["incomplete"].get<bool>();
}

std::optional<std::filesystem::path>
recorded_payload(const Env& env, const XpkgRef& ref) {
    if (ref.name.empty()) return std::nullopt;
    std::ifstream in{record_path(env, ref), std::ios::binary};
    if (!in) return std::nullopt;
    std::string text{std::istreambuf_iterator<char>(in), {}};
    auto j = nlohmann::json::parse(text, nullptr, /*allow_exceptions=*/false);
    if (!j.is_object() || !j.contains("payload_dir") || !j["payload_dir"].is_string())
        return std::nullopt;
    const std::filesystem::path dir = j["payload_dir"].get<std::string>();
    // A record answers only for a payload that is still there and still this
    // package's, in this env's store. Anything else -- the payload was
    // removed, the home moved -- falls through to the grammar, and the
    // provisioning check treats "no answer" as not installed (#716).
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return std::nullopt;
    for (const auto& store : stores(env)) {
        const auto root = store / std::format("{}-x-{}", ref.ns, ref.name);
        if (dir.parent_path().lexically_normal() == root.lexically_normal()) return dir;
    }
    return std::nullopt;
}

std::optional<std::filesystem::path>
xpkgs_from_compiler(const std::filesystem::path& compilerBin) {
    // UP TO THE ROOT, WHICH IS ITS OWN PARENT (SPEC-020 §2.5). Ended where a name equalled its
    // `root_path`, the walk never ended in an ok image for a compiler outside every store named
    // beneath a drive (`path:D:/a/_temp/msys64/ucrt64`): `D:/` is its own parent there and its
    // `root_path` is `/`, and the plan spun here (mcpp#1120, Windows x64 and Arm64).
    for (auto p = compilerBin.parent_path(); !p.empty();) {
        if (p.filename() == "xpkgs") return p;
        auto up = p.parent_path();
        if (up == p) break;
        p = std::move(up);
    }
    return std::nullopt;
}

std::optional<std::filesystem::path>
subos_dir_of(const std::filesystem::path& compilerBin) {
    auto xpkgs = xpkgs_from_compiler(compilerBin);
    if (!xpkgs) return std::nullopt;
    // <home>/data/xpkgs → <home>/subos/default. Spelled from the xpkgs dir
    // rather than from Env so a toolchain inherited from ANOTHER home resolves
    // to that home's subos, which is the one whose payloads the binary was
    // actually linked against.
    auto home = xpkgs->parent_path().parent_path();
    if (home.empty()) return std::nullopt;
    return home / "subos" / "default";
}

namespace {
std::optional<std::filesystem::path>
companion_dir(const std::filesystem::path& xpkgs, const std::filesystem::path& compilerBin,
              std::string_view packageName, std::string_view requiredRelPath, bool anyPrefix);
std::optional<std::string>
declared_requirement(const std::filesystem::path& xpkgs, const std::filesystem::path& compilerBin,
                     std::string_view packageName);
} // namespace

std::optional<std::filesystem::path>
find_sibling_tool(const std::filesystem::path& compilerBin,
                  std::string_view tool) {
    auto xpkgs = xpkgs_from_compiler(compilerBin);
    if (!xpkgs) return std::nullopt;

    return companion_dir(*xpkgs, compilerBin, tool, {}, /*anyPrefix=*/false);
}

std::optional<std::string>
declared_dependency(const std::filesystem::path& compilerBin, std::string_view packageName) {
    auto xpkgs = xpkgs_from_compiler(compilerBin);
    if (!xpkgs) return std::nullopt;
    auto r = declared_requirement(*xpkgs, compilerBin, packageName);
    if (r && r->empty()) return std::nullopt;
    return r;
}

namespace {
std::mutex& used_home_lock() { static std::mutex m; return m; }
std::filesystem::path& used_home() { static std::filesystem::path h; return h; }
}  // namespace

void use_home(const std::filesystem::path& home) {
    std::lock_guard g(used_home_lock());
    used_home() = home;
}

std::optional<std::filesystem::path> active_home_xpkgs() {
    // `mcpp::home::root()`, NOT A FOURTH DERIVATION OF IT.
    //
    // This function used to resolve the home itself — `$MCPP_HOME`, else
    // `$HOME/.mcpp` — which is two of the three answers `mcpp.home` gives. The
    // one it left out is SELF-CONTAINED MODE: a release tarball or
    // `xlings install mcpp` puts the binary at `<root>/bin/mcpp` and the
    // unpacked tree IS the home. On such an install this function answered
    // `$HOME/.mcpp`, so payload discovery reached a DIFFERENT home than
    // everything else in the process — and what payload discovery produces is
    // `-isystem` rows on every compile command.
    //
    // `mcpp.home`'s own header opens with this: "Every path under the mcpp
    // home must be derived from here. Before #311 this logic existed in three
    // places … the copies drifted." This was the fourth copy, and it drifted
    // the same way.
    std::filesystem::path home;
    {
        std::lock_guard g(used_home_lock());
        home = used_home();
    }
    auto xpkgs = (home.empty() ? mcpp::home::root() / "registry" : home) / "data" / "xpkgs";
    std::error_code ec;
    if (!std::filesystem::exists(xpkgs, ec)) return std::nullopt;
    return xpkgs;
}

namespace {

// A version dir qualifies as a payload only if it has real content —
// dot-prefixed entries (.xim-installed, .xpkg/, .xpkg.lua) are install metadata,
// and a dir holding nothing else is the husk a delegating index package
// leaves behind (the payload lives under another prefix; issue #120).
// When requiredRelPath is given, the dir must also contain that path.
bool payload_dir_qualifies(const std::filesystem::path& versionDir,
                           std::string_view requiredRelPath) {
    std::error_code ec;
    bool hasContent = false;
    for (auto& f : std::filesystem::directory_iterator(versionDir, ec)) {
        if (!f.path().filename().string().starts_with(".")) {
            hasContent = true;
            break;
        }
    }
    if (!hasContent) return false;
    if (!requiredRelPath.empty()
        && !std::filesystem::exists(versionDir / requiredRelPath, ec))
        return false;
    return true;
}

// The qualifying version directories of `packageName` in `xpkgs`: under
// `xim-x-` alone, or under every index prefix (`xim-x-`, `scode-x-`, …).
std::vector<std::filesystem::path>
payload_versions(const std::filesystem::path& xpkgs, std::string_view packageName,
                 std::string_view requiredRelPath, bool anyPrefix) {
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    const std::string suffix = std::format("-x-{}", packageName);
    for (auto& entry : std::filesystem::directory_iterator(xpkgs, ec)) {
        const auto name = entry.path().filename().string();
        if (!entry.is_directory(ec) || !name.ends_with(suffix)) continue;
        if (!anyPrefix && name != "xim" + suffix) continue;
        for (auto& v : std::filesystem::directory_iterator(entry.path(), ec))
            if (v.is_directory(ec) && payload_dir_qualifies(v.path(), requiredRelPath))
                out.push_back(v.path());
    }
    return out;
}

// The recipe a payload was installed with (xlings derived-state §4.1): from
// 2026.12.5.1 an index of that one recipe, `.xpkg/pkgs/<dir>/<name>.lua`, beside
// the libs it imports; an earlier client kept `.xpkg.lua` alone, and the payload
// keeps it until a removal rewrites it.
std::optional<std::filesystem::path> kept_recipe(const std::filesystem::path& payload, std::string_view name) {
    std::error_code ec;
    for (std::filesystem::directory_iterator dir(payload / ".xpkg" / "pkgs", ec), end; !ec && dir != end; dir.increment(ec))
        if (const auto file = dir->path() / (std::string(name) + ".lua"); std::filesystem::is_regular_file(file, ec))
            return file;
    if (const auto file = payload / ".xpkg.lua"; std::filesystem::is_regular_file(file, ec)) return file;
    return std::nullopt;
}

// What the payload `compilerBin` belongs to declares for `packageName` on this
// host, one entry per descriptor that names the package: the requirement of its
// runtime dependency (`xim:binutils@2.42.1` gives `2.42.1`, an unversioned one
// gives ""). First the recipe the payload was installed with (`kept_recipe`),
// then the index's.
//
// TWO RECORDS, AND EITHER CAN BE THE ONE THIS STORE FOLLOWED. A home that
// installed the payload installed the companions its own descriptor named; the
// index's is the one the NEXT install reads. On 2026-11-21 xim's gcc recipe
// moved its binutils from 2.42.1 to 2.47: a gcc@16.1.0 installed before then,
// with binutils 2.42.1 beside it, was given no binutils after `mcpp index
// update` (mcpp 2026.11.21.1, "cannot execute 'as'", a home restored from a
// cache). A home whose `[xlings] upstream` holds the payload links it, with the
// upstream's descriptor in it, and installs its companions by the index: there
// the store holds 2.47 and not the 2.42.1 the linked descriptor names.
std::vector<std::string>
declared_requirements(const std::filesystem::path& xpkgs, const std::filesystem::path& compilerBin,
                      std::string_view packageName) {
    std::vector<std::string> out;
    if (compilerBin.empty()) return out;
    const auto rel = compilerBin.lexically_relative(xpkgs);
    if (rel.empty() || *rel.begin() == "..") return out;
    const auto dirName = rel.begin()->string();
    const auto dash = dirName.find("-x-");
    if (dash == std::string::npos) return out;
    const auto owner = dirName.substr(dash + 3);
    const auto host = mcpp::toolchain::platform::HostPlatform::programs();
    // The requirement one descriptor states; nullopt when it states none.
    auto requirement = [&](const std::string& body) -> std::optional<std::string> {
        for (const auto& dep : mcpp::manifest::xpkg_runtime_deps(body, host)) {
            std::string_view d = dep;
            if (auto colon = d.find(':'); colon != std::string_view::npos) d.remove_prefix(colon + 1);
            const auto at = d.find('@');
            if (d.substr(0, at) != packageName) continue;
            return at == std::string_view::npos ? std::string{} : std::string(d.substr(at + 1));
        }
        return std::nullopt;
    };
    auto read = [](const std::filesystem::path& file) -> std::optional<std::string> {
        std::ifstream in(file);
        if (!in) return std::nullopt;
        return std::string((std::istreambuf_iterator<char>(in)), {});
    };
    auto add = [&](std::optional<std::string> r) {
        if (r && std::ranges::find(out, *r) == out.end()) out.push_back(std::move(*r));
    };
    if (auto version = std::next(rel.begin()); version != rel.end())
        if (auto kept = kept_recipe(xpkgs / *rel.begin() / *version, owner))
            if (auto body = read(*kept)) add(requirement(*body));
    for (const auto& file : descriptor_candidates(xpkgs.parent_path(), owner))
        if (auto body = read(file)) { add(requirement(*body)); break; }
    return out;
}

// The payload's own declaration: the first of `declared_requirements`.
std::optional<std::string>
declared_requirement(const std::filesystem::path& xpkgs, const std::filesystem::path& compilerBin,
                     std::string_view packageName) {
    auto all = declared_requirements(xpkgs, compilerBin, packageName);
    if (all.empty()) return std::nullopt;
    return all.front();
}

// THE ONE CHOICE AMONG A STORE'S VERSIONS OF A COMPANION (design 2026-11-21,
// offline and toolchain defaults §3.5). The first declaration of the compiler's
// payload the store holds (`declared_requirements`): its exact key, or the
// newest that satisfies a requirement (`>=2.39`). Without a declaration (no
// compiler, or a payload that names no such dependency), the newest. Every
// picker of this file took the first directory the walk returned: with binutils
// 2.42 and 2.42.1 in one store the build took 2.42, which GCC's recipe does not
// declare and whose `ld` does not see the subos's libraries, or 2.42.1, by the
// filesystem's order. Declarations the store holds none of are reported: the
// build would otherwise take another and say nothing.
std::optional<std::filesystem::path>
companion_dir(const std::filesystem::path& xpkgs, const std::filesystem::path& compilerBin,
              std::string_view packageName, std::string_view requiredRelPath, bool anyPrefix) {
    namespace vr = mcpp::version_req;
    const auto dirs = payload_versions(xpkgs, packageName, requiredRelPath, anyPrefix);
    // The newest of `dirs` a requirement admits (every one when there is none).
    auto newest = [&](const std::optional<vr::Requirement>& req) -> std::optional<std::filesystem::path> {
        std::optional<std::filesystem::path> best;
        std::optional<vr::Version> bestVersion;
        for (const auto& d : dirs) {
            auto v = vr::parse_version(d.filename().string());
            if (!v || (req && !vr::matches(*req, *v))) continue;
            if (!bestVersion || *bestVersion < *v) { best = d; bestVersion = *v; }
        }
        return best;
    };
    const auto declared = declared_requirements(xpkgs, compilerBin, packageName);
    std::vector<std::string> versioned;
    for (const auto& declaration : declared) {
        if (declaration.empty()) break;  // an unversioned declaration admits the newest, below
        versioned.push_back(declaration);
        for (const auto& d : dirs)
            if (d.filename() == declaration) return d;
        if (!vr::is_constraint(declaration)) continue;
        if (auto r = vr::parse_req(declaration))
            if (auto hit = newest(*r)) return hit;
    }
    if (versioned.size() == declared.size() && !versioned.empty()) {
        std::string named;
        for (const auto& v : versioned) named += std::format("{}{}@{}", named.empty() ? "" : " or ", packageName, v);
        mcpp::diag::degraded("toolchain/companion", std::format(
            "the toolchain at {} declares {}, and this store holds no version that satisfies it",
            compilerBin.string(), named),
            std::format("{} is not used: the build may assemble, link or include with another or with none",
                        packageName),
            "install the toolchain again (`mcpp toolchain install`), which installs what it declares");
        return std::nullopt;
    }
    if (auto best = newest(std::nullopt)) return best;
    // No key parses as a version: the newest by name, still not the walk's order.
    std::optional<std::filesystem::path> best;
    for (const auto& d : dirs)
        if (!best || best->filename() < d.filename()) best = d;
    return best;
}

} // namespace

std::optional<std::filesystem::path>
find_home_tool(std::string_view tool, std::string_view requiredRelPath) {
    auto xpkgs = active_home_xpkgs();
    if (!xpkgs) return std::nullopt;
    return companion_dir(*xpkgs, {}, tool, requiredRelPath, /*anyPrefix=*/true);
}

std::optional<std::filesystem::path>
find_sibling_binary(const std::filesystem::path& compilerBin,
                    std::string_view tool,
                    std::string_view binaryRelPath) {
    auto xpkgs = xpkgs_from_compiler(compilerBin);
    if (!xpkgs) return std::nullopt;

    auto dir = companion_dir(*xpkgs, compilerBin, tool, binaryRelPath, /*anyPrefix=*/false);
    if (!dir) return std::nullopt;
    return *dir / std::string(binaryRelPath);
}

std::optional<std::filesystem::path>
find_sibling_package(const std::filesystem::path& compilerBin,
                     std::string_view packageName,
                     std::string_view requiredRelPath) {
    auto xpkgs = xpkgs_from_compiler(compilerBin);
    if (!xpkgs) return std::nullopt;

    // Search across index prefixes: xim-x-, scode-x-, compat-x-, etc.
    if (auto found = companion_dir(*xpkgs, compilerBin, packageName, requiredRelPath, /*anyPrefix=*/true))
        return found;

    // THE `~/.xlings` FALLBACK IS GONE, AND ITS REMOVAL IS THE POINT.
    //
    // It used to read: "Also check ~/.xlings/data/xpkgs/ (xlings global home)
    // as fallback." That was written when one machine had one home. It means
    // that a build whose `MCPP_HOME` names one tree can take a payload out of
    // ANOTHER, and what this function's callers do with the result is put it on
    // every compile command:
    //
    //     probe.cppm:448   linux-headers  →  -isystem <other home>/…/include
    //
    // ⇒ a hermetic build reaching outside its own sandbox for headers, with no
    // diagnostic, and with the resulting objects looking exactly like objects
    // built from the payload that was actually pinned. Reported as the second
    // half of mcpp#514, where a project's dependency units carried `-isystem`
    // rows naming a home the build was not using.
    //
    // THE DIRECTION IS THE SAFE ONE. Not finding a payload is reported —
    // `probe.cppm` already has the verbose branch for it, and a glibc build
    // that then fails at `<linux/limits.h>` says so at the first compile.
    // Finding the WRONG one says nothing at all, and this codebase has paid
    // for that shape before (`e2e-inherit-toolchain-corrupts-real-payloads`,
    // `dev-overlay-poisons-a-released-version`).
    return std::nullopt;
}

std::filesystem::path index_data(const Env& env) {
    return env.home / "data";
}

std::vector<std::filesystem::path>
descriptor_candidates(const std::filesystem::path& data, std::string_view name) {
    std::vector<std::filesystem::path> out;
    if (name.empty()) return out;
    const std::string subdir(1, name[0]), fname = std::string(name) + ".lua";
    out.push_back(data / "xim-pkgindex" / "pkgs" / subdir / fname);
    std::error_code ec;
    std::vector<std::filesystem::path> repos;
    for (auto it = std::filesystem::directory_iterator(data / "xim-index-repos", ec);
         !ec && it != std::filesystem::directory_iterator{}; it.increment(ec))
        if (it->is_directory(ec)) repos.push_back(it->path());
    std::ranges::sort(repos);
    for (const auto& r : repos) out.push_back(r / "pkgs" / subdir / fname);
    return out;
}

namespace {
// The indexes mcpp declared for a scope, from mcpp's own record of what it declared (design
// 2026-12-18 §5.4, D24: the provider's configuration is never read): a project's generated
// declaration (`<base>/xlings.toml`, its `[[index]]` tables), or the registry's statement record
// (`<base>/.mcpp-registry.json`, written with each statement). A registry an earlier mcpp stated
// and this one has not is read through the compatibility reader.
std::vector<DeclaredIndex> declared_in(const std::filesystem::path& base, const std::filesystem::path& dataRoot) {
    std::vector<DeclaredIndex> out;
    const auto absolute = [&](const std::string& p) {
        const std::filesystem::path path = p;
        return path.is_absolute() ? path.lexically_normal() : (base / path).lexically_normal();
    };
    const auto add = [&](std::string name, const std::string& dir, const std::string& store) {
        if (name.empty()) return;
        DeclaredIndex d;
        d.name = std::move(name);
        d.owned = !dir.empty();
        d.dir = dir.empty() ? dataRoot / d.name : absolute(dir);
        if (!store.empty()) d.store = absolute(store);
        out.push_back(std::move(d));
    };
    std::error_code ec;
    if (std::filesystem::is_regular_file(base / "xlings.toml", ec)) {
        auto doc = mcpp::libs::toml::parse_file(base / "xlings.toml");
        const auto* rows = doc ? doc->get("index") : nullptr;
        if (rows && rows->is_array())
            for (const auto& row : rows->as_array()) {
                if (!row.is_table()) continue;
                const auto& t = row.as_table();
                const auto str = [&](std::string_view key) {
                    const auto it = t.find(key);
                    return it != t.end() && it->second.is_string() ? it->second.as_string() : std::string{};
                };
                add(str("name"), str("dir"), str("store"));
            }
        return out;
    }
    if (std::ifstream in(base / kRegistryRecord); in) {
        const auto j = nlohmann::json::parse(in, nullptr, false);
        if (j.is_object() && j.contains("indexes") && j["indexes"].is_array())
            for (const auto& e : j["indexes"])
                if (e.is_object())
                    add(e.value("name", std::string{}), e.value("dir", std::string{}), e.value("store", std::string{}));
        return out;
    }
    for (auto& e : mcpp::compat::registry_index_repos(base)) add(std::move(e.name), e.dir, e.store);
    return out;
}
} // namespace

std::vector<DeclaredIndex> declared_indices(const Env& env) {
    std::vector<DeclaredIndex> out;
    if (!env.projectDir.empty())
        out = declared_in(env.projectDir, env.projectDir / "data");
    for (auto& d : declared_in(env.home, index_data(env)))
        if (std::ranges::none_of(out, [&](const DeclaredIndex& o) { return o.name == d.name; }))
            out.push_back(std::move(d));
    return out;
}

std::filesystem::path index_dir_of(const Env& env, std::string_view name) {
    for (auto& d : declared_indices(env))
        if (d.name == name) return d.dir;
    return index_data(env) / std::string(name);
}

std::vector<std::string> indices_of(const std::filesystem::path& home) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(home / ".xlings.json", ec)) return {};  // the provider's home is there
    std::vector<std::string> out{"xim"};
    for (auto& d : declared_in(home, home / "data"))
        if (std::ranges::find(out, d.name) == out.end()) out.push_back(d.name);
    return out;
}

std::vector<std::filesystem::path> index_roots_of(const std::filesystem::path& home) {
    const auto data = home / "data";
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    const auto declared = declared_in(home, data);
    // An owned index is read where its owner keeps it; a copy left at the
    // provider's own place (written by a provider that did not know the
    // owner's place) is not a second index.
    const auto owned_name = [&](const std::filesystem::path& p) {
        return std::ranges::any_of(declared, [&](const DeclaredIndex& d) { return d.owned && d.name == p.filename(); });
    };
    for (auto& e : std::filesystem::directory_iterator(data, ec))
        if (e.is_directory(ec) && !owned_name(e.path())) out.push_back(e.path());
    for (auto& d : declared)
        if (d.owned && std::filesystem::is_directory(d.dir, ec) && std::ranges::find(out, d.dir) == out.end())
            out.push_back(d.dir);
    std::ranges::sort(out);
    return out;
}

std::vector<std::filesystem::path> stores_of(const std::filesystem::path& home) {
    std::vector<std::filesystem::path> out;
    for (auto& d : declared_in(home, home / "data"))
        if (!d.store.empty() && std::ranges::find(out, d.store) == out.end()) out.push_back(d.store);
    if (auto own = home / "data" / "xpkgs"; std::ranges::find(out, own) == out.end()) out.push_back(own);
    return out;
}

std::vector<std::filesystem::path> index_roots(const Env& env) {
    return index_roots_of(env.projectDir.empty() ? env.home : env.projectDir);
}

std::vector<std::filesystem::path> stores(const Env& env) {
    std::vector<std::filesystem::path> out;
    for (auto& d : declared_indices(env))
        if (!d.store.empty() && std::ranges::find(out, d.store) == out.end()) out.push_back(d.store);
    if (auto home = xpkgs_base(env); std::ranges::find(out, home) == out.end()) out.push_back(home);
    return out;
}

std::filesystem::path sandbox_init_marker(const Env& env) {
    return env.home / "subos" / "default" / ".xlings.json";
}

} // namespace paths

// ─── Shell command builders ─────────────────────────────────────────

std::vector<InvocationVar> invocation_env(const Env& env) {
    auto cap = [](const char* key, int limit) {
        auto value = mcpp::invocation::get(key);
        int existing = 0;
        if (value) {
            const auto [end, ec] = std::from_chars(value->data(), value->data() + value->size(), existing);
            if (ec == std::errc{} && end == value->data() + value->size() && existing > 0)
                limit = std::min(limit, existing);
        }
        return std::to_string(limit);
    };
    std::vector<InvocationVar> vars{
        {"XLINGS_HOME", env.home.string(), true},
        {"XLINGS_PROJECT_DIR", env.projectDir.string(), !env.projectDir.empty()},
        // A variant of the project, `xlings.<variant>.toml` (xlings.toml XT-41): the SubOS the
        // project's commands act on. Its state is the canonical one: only the registry mcpp makes
        // keeps a project's state elsewhere, through the library.
        {"XLINGS_PROJECT_SUBOS", env.variant, !env.projectDir.empty() && !env.variant.empty()},
        {"XLINGS_ACTIVE_SUBOS", "", false},
        {"XLINGS_DOWNLOAD_CONNECT_TIMEOUT", cap("XLINGS_DOWNLOAD_CONNECT_TIMEOUT", static_cast<int>(kSourceConnectTimeout.count())), true},
        {"XLINGS_DOWNLOAD_IDLE_TIMEOUT", cap("XLINGS_DOWNLOAD_IDLE_TIMEOUT", static_cast<int>(kSourceIdleTimeout.count())), true},
        {"XLINGS_DOWNLOAD_LOW_SPEED", mcpp::invocation::get("XLINGS_DOWNLOAD_LOW_SPEED").value_or("off"), true},
    };
    // THE SOURCES OF THIS RUN (design 2026-11-21 §3.2; xlings 2026.11.21.1):
    // the archive directories before the caller's own, and offline, the
    // statement that the network is not one -- xlings then takes an archive
    // from its download cache and the directories, and names together those
    // no source holds. Not offline, a caller's XLINGS_NET_UNREACHABLE stays.
    if (auto dirs = mcpp::effects::archive_dirs(); !dirs.empty()) {
        if (auto own = mcpp::invocation::get("XLINGS_ARCHIVES"); own && !own->empty())
            for (auto& d : mcpplibs::os::env::split_list(*own)) dirs.push_back(std::move(d));
        vars.push_back({"XLINGS_ARCHIVES", mcpplibs::os::env::join_list(dirs), true});
    }
    if (mcpp::effects::offline_mode())
        vars.push_back({"XLINGS_NET_UNREACHABLE", "mcpp runs offline", true});
    // ONE LIMIT FOR EVERY WAIT OF THE COMMAND (design 2026-11-27 §3.11.2
    // point 11): a stated wait limit reaches the provider's own state lock as
    // XLINGS_LOCK_TIMEOUT, in whole seconds. There `0` waits without end, so
    // mcpp's `0` (do not wait) is its shortest wait, one second.
    if (const auto limit = mcpp::home::wait_limit()) {
        const auto seconds = std::max<long long>(1, (limit->count() + 999) / 1000);
        vars.push_back({"XLINGS_LOCK_TIMEOUT", std::to_string(seconds), true});
    }
    return vars;
}

Invocation invocation(const Env& env, std::vector<std::string> args) {
    // What mcpp installs in its scope it uses by path (design 2026-12-18 §5.13): the install selects
    // nothing there (`keepSelection`, a requirement of reuse).
    if (env.byPath && args.size() >= 4 && args[0] == "interface" && args[1] == "install_packages" && args[2] == "--args")
        if (auto j = nlohmann::json::parse(args[3], nullptr, false); j.is_object()) {
            j["keepSelection"] = true;
            args[3] = j.dump();
        }
    // The program is told the system by an argument, the library by the call (inprocess::call_lines).
    if (!env.system.empty() && !env.binary.empty()) args.insert(args.begin(), {"--system", env.system});
    Invocation inv;
    inv.argv.reserve(args.size() + 1);
    inv.argv.push_back(env.binary.string());
    for (auto& a : args) inv.argv.push_back(std::move(a));
    for (auto const& var : invocation_env(env)) {
        if (var.present) inv.options.env.emplace_back(var.name, var.value);
        else             inv.options.unset.push_back(var.name);
    }
    auto path = paths::sandbox_bin(env).string();
    if (auto inherited = mcpp::invocation::get("PATH"))
        path += std::string(mcpp::runtime::launch_env::path_list_separator()) + *inherited;
    inv.options.env.emplace_back("PATH", std::move(path));
    inv.options.cwd = env.home.string();
    return inv;
}

Invocation capability_invocation(const Env& env, std::string_view capability, std::string_view argsJson) {
    return invocation(env, {"interface", std::string(capability), "--args", std::string(argsJson)});
}

mcpp::run::RunResult execute_(const Env& env, const Invocation& inv) {
    if (!env.binary.empty()) return mcpp::run::execute(inv.argv, inv.options);
    mcpp::run::RunResult out;
    if (inv.argv.size() < 3 || inv.argv[1] != "interface") {
        out.exit_code = 2;
        out.error_output = std::format("the in-process provider runs capabilities only, not `{}`",
                                       inv.argv.size() > 1 ? inv.argv[1] : std::string{});
        return out;
    }
    const std::string capability = inv.argv[2];
    const std::string args = inv.argv.size() > 4 && inv.argv[3] == "--args" ? inv.argv[4] : std::string("{}");
    // What a registry not made yet holds is known: nothing. A query of it answers so and makes nothing,
    // and `self doctor` on a cold home leaves it cold.
    static constexpr std::array<std::string_view, 4> kQueriesOfState{
        "system_status", "payload_status", "store_upstreams", "store_duplicates"};
    if (std::ranges::contains(kQueriesOfState, capability) && !inprocess::holds_home(env.home)) {
        out.exit_code = 0;
        return out;
    }
    if (!make_registry(env)) {
        out.exit_code = 1;
        out.error_output = std::format("the registry at {} could not be made", env.home.string());
        return out;
    }
    bool stopped = false;
    const auto onLine = [&](std::string_view line) {
        if (inv.options.on_line) inv.options.on_line(line);
        else if (inv.options.streams != mcpp::run::Streams::discard) {
            out.output += line;
            out.output += '\n';
        }
    };
    const auto shouldStop = [&] {
        if (inv.options.should_stop && inv.options.should_stop()) stopped = true;
        return stopped;
    };
    // What the out-of-process transport's program would receive, the library's programs and hooks
    // receive (#613: an install hook's MCPP_*; the run's sources and limits as XLINGS_*).
    out.exit_code = inprocess::call_lines(env, capability, args,
                                          mcpp::run::started_environment(inv.options), onLine, shouldStop);
    out.timed_out = stopped;
    return out;
}

std::filesystem::path state_dir(const Env& env) {
    // The home's, for a project's install as well: an install at project scope
    // also saves the home's environment (subos/default/.xlings.json), so a turn
    // in the project's directory let it collide with an install of another
    // project, or of none, on Windows (e2e images/1033, run 43632995462). One
    // turn per home orders every writer of either state.
    // The lock lies in the directory, so every spelling of one home takes the
    // same lock (SPEC-020): the address is the given spelling.
    return mcpp::libs::path_identity::given(env.home / "subos");
}

namespace {
// THE PROVIDER'S STATE, ONE WRITER AT A TIME (kStateTurn). xlings saves a
// SubOS description by writing it in place, and on Windows a save while
// another process of the same state held the file was refused: the install
// failed after its payload was placed. Every invocation that writes the state
// takes the turn; a caller already holding it (an install in prepare) nests.
// When the provider writes atomically, the turn orders writers that no longer
// collide, and costs a lock per install.
// False when the turn is not held: the wait limit passed, or its lock cannot
// be taken. The refusal is said here, once, and the writer does not write.
[[nodiscard]] std::string refused_turn(const std::optional<mcpp::home::Turn>& t) {
    if (!t || !t->failure()) return {};
    return std::format("{} [{}]", t->failure()->message(), t->failure()->token());
}
[[nodiscard]] bool hold_state_turn(std::optional<mcpp::home::Turn>& t, const Env& env, std::string_view what) {
    t.emplace(state_dir(env), mcpp::provider::kStateTurn,
              mcpp::home::LockRequest{.resource = "the install state of this home", .doing = std::string(what)});
    if (auto why = refused_turn(t); !why.empty()) {
        mcpp::ui::error(why);
        return false;
    }
    return true;
}
bool writes_state(std::string_view capability) {
    return capability == "install_packages" || capability == "add_repo" || capability == "remove_repo";
}
}  // namespace

// Whether `runtimeId` is the pinned runtime and the one the home's programs reach: its `runtime` and `abi.json`,
// each replaced whole when it is written, and the links the latter describes. What cannot be read, or leads
// nowhere, is not in force.
static bool runtime_in_force(const Env& env, std::string_view runtimeId) {
    const auto read = [&](std::string_view name) {
        std::ifstream in(env.home / name, std::ios::binary);
        return std::string{std::istreambuf_iterator<char>(in), {}};
    };
    const auto at = runtimeId.find('@');
    if (at == std::string_view::npos) return false;
    // The home's file holds a record of every version installed, megabytes after a year, and this is asked by every plan.
    if (mcpp::libs::json_fields::text_at(read(".xlings.json"), {"runtime", runtimeId.substr(0, at)}) != runtimeId.substr(at + 1))
        return false;
    const auto reached = nlohmann::json::parse(read("abi.json"), nullptr, false);
    if (!reached.is_object()) return false;
    const auto families = reached.value("families", nlohmann::json::object());
    for (auto family = families.begin(); family != families.end(); ++family) {
        if (mcpp::libs::json_fields::text(*family, "libc") != runtimeId) continue;
        std::error_code ec;
        const std::filesystem::directory_iterator links(env.home / "abi" / family.key(), ec);
        return !ec && std::ranges::all_of(links, [](const auto& link) {
            std::error_code gone;
            return std::filesystem::exists(link.path(), gone);
        });
    }
    return false;
}

void select_runtime(const Env& env, std::string_view runtimeId) {
    // Stated by every build, and in force for all but the first: that is read, with no turn, so a build with
    // nothing to install waits for nobody's install (mcpp#1130).
    if (runtime_in_force(env, runtimeId)) return;
    std::optional<mcpp::home::Turn> turn;
    if (!hold_state_turn(turn, env, "choosing the runtime")) return;
    auto inv = capability_invocation(env, "pin_runtime", nlohmann::json{{"runtime", std::string(runtimeId)}}.dump());
    inv.options.streams = mcpp::run::Streams::discard;
    (void)execute_(env, inv);
}

std::string windows_command_prefix(const Env& env) {
    return std::format("cd /d {} && {}",
        mcpp::build::command_line::quote_windows(env.home.string()),
        mcpp::build::command_line::quote_windows(env.binary.string()));
}

std::string build_command_prefix(const Env& env) {
    auto xvmBin = paths::sandbox_bin(env).string();
    if (mcpplibs::os::host() == mcpplibs::os::platform::windows) {
        return windows_command_prefix(env);
    } else {
        // `env` takes its `-u` operands before its assignments.
        std::string unset, assign;
        for (auto const& var : invocation_env(env)) {
            if (var.present) assign += std::format(" {}={}", var.name, shq(var.value));
            else             unset  += std::format(" -u {}", var.name);
        }
        return std::format("cd {} && env{} PATH={}:\"$PATH\"{} {}",
            shq(env.home.string()), unset, shq(xvmBin), assign,
            shq(env.binary.string()));
    }
}

std::string build_interface_command(const Env& env,
                                    std::string_view capability,
                                    std::string_view argsJson) {
    return std::format("{} interface {} --args {} {}",
        build_command_prefix(env), capability, shq_meta(argsJson),
        mcpp::build::command_line::null_redirect);
}

// ─── NDJSON event parser ────────────────────────────────────────────

std::optional<Event> parse_event_line(std::string_view line) {
    namespace jf = mcpp::libs::json_fields;
    const auto j = nlohmann::json::parse(line, nullptr, false);
    const auto kind = jf::text(j, "kind");
    if (kind == "progress")
        return ProgressEvent{ .phase = jf::text(j, "phase"),
                              .percent = static_cast<int>(jf::number(j, "percent").value_or(0)),
                              .message = jf::text(j, "message") };
    if (kind == "log")
        return LogEvent{ .level = jf::text(j, "level"), .message = jf::text(j, "message"),
                         .passing = jf::flag(j, "passing") };
    if (kind == "data") {
        // The payload as JSON text; a payload xlings could not parse arrives
        // as a string, which is no payload to read.
        DataEvent e;
        e.dataKind = jf::text(j, "dataKind");
        if (const auto it = j.find("payload"); it != j.end() && (it->is_object() || it->is_array()))
            e.payloadJson = it->dump();
        return e;
    }
    if (kind == "error")
        return ErrorEvent{ .code = jf::text(j, "code"), .message = jf::text(j, "message"),
                           .hint = jf::text(j, "hint"), .recoverable = jf::flag(j, "recoverable") };
    if (kind == "result")
        return ResultEvent{ .exitCode = static_cast<int>(jf::number(j, "exitCode").value_or(0)) };
    // heartbeat and unknown kinds
    return std::nullopt;
}

// ─── Subprocess call ────────────────────────────────────────────────

namespace {
std::optional<BootstrapProgress> download_progress_of(const DataEvent& event);

// SLOW DOWNLOADS OF ONE INSTALL (design 2026-11-27 §3.13.2, item 11): the bytes
// its files gained over the last 30 s, below 100 KB/s, are said once with the
// advice; the install goes on. The seconds are the provider's (`elapsedSec` of
// each frame), the time its downloads took, not the time mcpp read the frames.
class SlowDownloads {
public:
    explicit SlowDownloads(const Env& env) : env_(env) {}
    void observe(const BootstrapProgress& p) {
        std::uint64_t total = 0;
        bool active = false;
        for (const auto& f : p.files) {
            total += static_cast<std::uint64_t>(std::max(0.0, f.downloadedBytes));
            active |= f.started && !f.finished;
        }
        const auto at = std::chrono::steady_clock::time_point{} + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                                                    std::chrono::duration<double>(std::max(0.0, p.elapsedSec)));
        if (watch_.observe(total, active, at))
            mcpp::provider::network::trouble("network/slow", std::format(
                "downloads are slow: {:.0f} KB/s over the last 30 s", watch_.rate() / 1024), configured_mirror(env_));
    }
private:
    const Env& env_;
    mcpp::provider::network::SlowWatch watch_;
};
}

std::expected<CallResult, std::string>
call(const Env& env, std::string_view capability,
     std::string_view argsJson, EventHandler* handler)
{
    if (!env.binary.empty() && (capability == "system_status" || capability == "payload_status")) {
        const auto info = describe(env.binary);
        if (std::ranges::find(info.features, "read_only_queries") == info.features.end())
            return std::unexpected("the provider does not offer read_only_queries; status was not queried");
    }
    // STDERR IS KEPT APART, NOT DISCARDED AND NOT MERGED INTO STDOUT (#614).
    // Stdout is parsed line by line as NDJSON, so merging stderr into it could
    // split an event; discarding it lost the one line that names a rejection.
    // It is read only when the call fails.
    std::optional<mcpp::home::Turn> turn;
    if (writes_state(capability)) {
        turn.emplace(state_dir(env), mcpp::provider::kStateTurn,
                     mcpp::home::LockRequest{.resource = "the install state of this home",
                                             .doing = std::format("xlings {}", capability)});
        if (auto why = refused_turn(turn); !why.empty()) return std::unexpected(why);
    }
    auto inv = invocation(env, { "interface", std::string(capability), "--args", std::string(argsJson) });
    const auto cmd = mcpp::build::command_line::display(inv.argv);

    // #238: under MCPP_VERBOSE=1 surface the exact xlings invocation so a
    // failing install_packages can be reproduced/inspected by hand. The
    // NDJSON child's own error/warn lines are surfaced by the caller's
    // EventHandler (e.g. InstallProgressHandler).
    mcpp::log::verbose("xlings",
        std::format("interface {} exec: {}", capability, cmd));

    // An install reaches the network; the query capabilities read local state.
    if (capability == "install_packages" || capability == "update_packages")
        mcpp::effects::note_network_access();

    CallResult result;
    const bool installing = capability == "install_packages";
    const bool syncing = capability == "sync_index" || capability == "update_packages";
    InstallDeadline deadline;
    std::string progressDeadlineReason;
    std::map<std::string, int> sourceAttempts;
    SlowDownloads slow{env};
    inv.options.streams = mcpp::run::Streams::output_error_kept;
    inv.options.on_line = [&](std::string_view line) {
            if (line.empty()) return;
            if (installing) deadline.observe(line);
            auto ev = parse_event_line(line);
            if (!ev) return;
            if (const auto* data = std::get_if<DataEvent>(&*ev); installing && data)
                if (const auto progress = download_progress_of(*data)) {
                    slow.observe(*progress);
                    if (!mcpp::ui::is_quiet())
                        for (const auto& file : progress->files)
                            if (!file.sourceHost.empty() && sourceAttempts[file.name] != file.sourceAttempt) {
                                sourceAttempts[file.name] = file.sourceAttempt;
                                print_source(file.name, file.sourceHost, file.sourceAttempt);
                            }
                }

            std::visit([&](auto&& e) {
                using T = std::decay_t<decltype(e)>;
                if constexpr (std::is_same_v<T, ProgressEvent>) {
                    if (handler) handler->on_progress(e);
                } else if constexpr (std::is_same_v<T, LogEvent>) {
                    if (handler) handler->on_log(e);
                } else if constexpr (std::is_same_v<T, DataEvent>) {
                    result.dataEvents.push_back(e);
                    if (handler) handler->on_data(e);
                } else if constexpr (std::is_same_v<T, ErrorEvent>) {
                    // The FIRST error is the cause. A package whose
                    // dependency failed reports that after it (xlings
                    // 2026.10.10.2), and older clients followed a failure with
                    // its consequences ("registered none of its programs").
                    if (!result.error) result.error = e;
                    if (handler) handler->on_error(e);
                } else if constexpr (std::is_same_v<T, ResultEvent>) {
                    result.exitCode = e.exitCode;
                    result.resultJson = e.dataJson;
                    if (handler) handler->on_result(e);
                }
            }, *ev);
        };
    inv.options.total = installing ? std::chrono::duration_cast<std::chrono::milliseconds>(kDirectInstallTimeout)
                      : syncing ? std::chrono::duration_cast<std::chrono::milliseconds>(index_refresh_timeout())
                                : std::chrono::milliseconds{0};
    inv.options.idle = std::chrono::duration_cast<std::chrono::milliseconds>(kInterfaceIdleTimeout);
    inv.options.should_stop = [&] {
        if (!installing) return false;
        progressDeadlineReason = deadline.failure_reason();
        return !progressDeadlineReason.empty();
    };
    const auto ran = execute_(env, inv);
    const int rc = ran.exit_code;
    const bool timedOut = ran.timed_out;
    for (const auto& d : result.dataEvents) {
        if (d.dataKind == "install_notices") state_install_notices(d.payloadJson);
        if (d.dataKind == "diagnostic") state_rebuilt_scope(d.payloadJson);
    }
    if (timedOut) {
        result.exitCode = result.exitCode != 0 ? result.exitCode : 124;
        const auto message = progressDeadlineReason.empty()
            ? std::format("provider {} exceeded its process deadline and was stopped", capability)
            : std::format("provider {} stopped: {}", capability, progressDeadlineReason);
        if (installing || syncing) mcpp::provider::network::remember(configured_mirror(env));
        if (!result.error) result.error = ErrorEvent{
            installing || syncing ? "E_NETWORK" : "E_PROVIDER_TIMEOUT", message,
            installing || syncing ? mcpp::provider::network::advice(configured_mirror(env))
                                  : "retry the local provider operation", true};
        result.stderrTail.push_back(message);
    }
    if (rc != 0 && result.exitCode == 0) result.exitCode = rc;
    if (result.exitCode != 0) {
        // Error-level lines only, the last 20: enough to name a rejection, and
        // bounded so a verbose child cannot bury the diagnostic it is attached
        // to.
        auto tail = stderr_error_tail(ran.error_output);
        result.stderrTail.insert(result.stderrTail.end(), tail.begin(), tail.end());
        if (auto missed = not_found_record(result.dataEvents);
            missed && (!result.error || std::ranges::contains(kRefusedErrors, result.error->code)))
            result.error = ErrorEvent{"E_NOT_FOUND", *missed, {}, false};
        if (auto declared = declaration_record(result.dataEvents)) result.error = std::move(*declared);
    }
    return result;
}

std::optional<ErrorEvent> declaration_record(const std::vector<DataEvent>& events) {
    for (const auto& d : events) {
        if (d.dataKind != "diagnostic") continue;
        const auto record = nlohmann::json::parse(d.payloadJson, nullptr, false);
        if (!record.is_object() || record.value("level", std::string{}) != "error") continue;
        if (std::ranges::find(kDeclarationDiagnostics, record.value("code", std::string{})) == kDeclarationDiagnostics.end())
            continue;
        ErrorEvent out{"E_DECLARATION", record.value("summary", std::string{}), {}, false};
        if (const auto source = record.value("source", std::string{}); !source.empty()) out.message += " (" + source + ")";
        if (record.contains("facts") && record["facts"].is_array())
            for (const auto& fact : record["facts"])
                if (fact.is_object()) out.message += std::format("\n       {}: {}", fact.value("label", std::string{}),
                                                                  fact.value("value", std::string{}));
        if (record.contains("actions") && record["actions"].is_array() && !record["actions"].empty()
            && record["actions"][0].is_object())
            out.hint = record["actions"][0].value("command", std::string{});
        return out;
    }
    return std::nullopt;
}

std::optional<std::string> not_found_record(const std::vector<DataEvent>& events) {
    for (const auto& d : events) {
        if (d.dataKind != "diagnostic") continue;
        const auto record = nlohmann::json::parse(d.payloadJson, nullptr, false);
        if (!record.is_object() || record.value("level", std::string{}) != "error") continue;
        if (std::ranges::find(kNotFoundDiagnostics, record.value("code", std::string{})) != kNotFoundDiagnostics.end())
            return record.value("summary", std::string{});
    }
    return std::nullopt;
}

std::vector<std::string> stderr_error_tail(std::string_view text, std::size_t limit) {
    std::deque<std::string> tail;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const auto nl = text.find('\n', pos);
        std::string line(text.substr(pos, nl == std::string_view::npos
                                              ? std::string_view::npos : nl - pos));
        pos = nl == std::string_view::npos ? text.size() : nl + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string lower = line;
        std::ranges::transform(lower, lower.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower.find("error") == std::string::npos
            && line.find("E_") == std::string::npos
            && !line.starts_with("[xim]"))
            continue;
        tail.push_back(std::move(line));
        if (tail.size() > limit) tail.pop_front();
    }
    return {tail.begin(), tail.end()};
}

namespace {
// The `files[]` of one `download_progress` data event, in the order xlings
// reports them; nullopt for another event, or one that carries none. Shared by
// the sandbox bootstrap, the install and the index refresh, which render the
// same event.
std::optional<BootstrapProgress> download_progress_of(const DataEvent& event) {
    namespace jf = mcpp::libs::json_fields;
    if (event.dataKind != "download_progress") return std::nullopt;
    const auto j = nlohmann::json::parse(event.payloadJson, nullptr, false);
    if (!j.is_object() || !j.contains("files") || !j["files"].is_array()) return std::nullopt;
    BootstrapProgress prog;
    prog.elapsedSec = jf::number(j, "elapsedSec").value_or(0);
    for (auto const& f : j["files"]) {
        BootstrapFile file{ .name = jf::text(f, "name"),
                            .downloadedBytes = jf::number(f, "downloadedBytes").value_or(0),
                            .totalBytes = jf::number(f, "totalBytes").value_or(0),
                            .started = jf::flag(f, "started"), .finished = jf::flag(f, "finished"),
                            .sourceHost = jf::text(f, "sourceHost"),
                            .sourceAttempt = static_cast<int>(jf::number(f, "sourceAttempt").value_or(0)) };
        if (!file.name.empty()) prog.files.push_back(std::move(file));
    }
    if (prog.files.empty()) return std::nullopt;
    return prog;
}

// The events of one `xlings interface update_packages` run, rendered with the
// renderer every other acquisition uses (mcpp::ui::ProgressBar and
// DownloadProgress). A `progress` event carries a phase and a percentage
// (`index_sync`, one event per repository, and `index_rebuild`, one per
// descriptor file); the refresh is one bar, because which repository was not
// refreshed is known at its end alone: `index_synced` states each one's state
// and reason (mcpp#1172: a row per repository said `done` of one that no
// source answered for). A `download_progress` data event is an index artifact
// being fetched. A line
// that is not an event is not rendered: an xlings that predates structured
// index progress printed its own terminal text on this stream, and the bar
// is what replaces it.
class IndexRefreshRenderer {
public:
    void line(std::string_view text) {
        const auto ev = parse_event_line(text);
        if (!ev) return;
        if (const auto* r = std::get_if<ResultEvent>(&*ev)) {
            resultExit_ = r->exitCode;
        } else if (const auto* e = std::get_if<ProgressEvent>(&*ev)) {
            if (e->phase.empty()) return;
            if (!bar_) bar_.emplace("Updating", kLabel);
            bar_->update(static_cast<std::size_t>(std::clamp(e->percent, 0, 100)));
        } else if (const auto* x = std::get_if<ErrorEvent>(&*ev)) {
            error_ = x->message;
        } else if (const auto* d = std::get_if<DataEvent>(&*ev)) {
            if (d->dataKind == "index_synced") return synced(d->payloadJson);
            auto prog = download_progress_of(*d);
            if (!prog) return;
            // One row at a time: the download's says what the refresh does now.
            if (bar_) { bar_->dismiss(); bar_.reset(); }
            std::vector<mcpp::ui::DownloadFile> files;
            for (auto const& f : prog->files)
                files.push_back({f.name,
                                 static_cast<std::size_t>(f.downloadedBytes),
                                 static_cast<std::size_t>(f.totalBytes),
                                 f.started, f.finished});
            download_.update(files, prog->elapsedSec);
        }
    }
    // The exit code the result event carried, or -1 when none arrived.
    int result_exit() const { return resultExit_; }
    // Why a refresh failed: the indexes that were not refreshed, by reason, else what the provider says.
    std::string reason() const {
        if (unrefreshed_.empty()) return error_;
        std::string out;
        for (auto const& [why, names] : unrefreshed_)
            out += std::format("{}{}: {}", out.empty() ? "" : "; ", names, why);
        return out;
    }
    // The run failed or was stopped: the open bar says the step did not
    // complete rather than reporting it done.
    void fail() { failed_ = true; }
    ~IndexRefreshRenderer() {
        if (bar_) failed_ ? bar_->finish_failed(kLabel) : bar_->finish();
        failed_ ? download_.finish_failed() : download_.finish();
    }

private:
    static constexpr std::string_view kLabel = "package index";

    void synced(const std::string& report) {
        const auto j = nlohmann::json::parse(report, nullptr, false);
        if (!j.is_object() || !j.contains("repos") || !j["repos"].is_array()) return;
        for (auto const& row : j["repos"]) {
            if (!row.is_object() || row.value("state", std::string{}) != "failed") continue;
            const auto why = row.value("reason", std::string{});
            auto at = std::ranges::find(unrefreshed_, why, &std::pair<std::string, std::string>::first);
            if (at == unrefreshed_.end()) at = unrefreshed_.emplace(at, why, std::string{});
            at->second += (at->second.empty() ? "" : ", ") + row.value("name", std::string{});
        }
    }

    std::optional<mcpp::ui::ProgressBar> bar_;
    std::vector<std::pair<std::string, std::string>> unrefreshed_;   // a reason, and the indexes it holds for
    std::string                          error_;
    bool                                 failed_ = false;
    mcpp::ui::DownloadProgress           download_;
    int                                  resultExit_ = -1;
};
} // namespace

void InstallDeadline::observe(std::string_view line, std::chrono::steady_clock::time_point now) {
    const auto event = parse_event_line(line);
    if (!event) return; // heartbeats and unknown events never renew a budget
    if (const auto* progress = std::get_if<ProgressEvent>(&*event)) {
        if (progress->phase == "extract" || progress->phase == "hook" || progress->phase == "configure")
            localWork_ = true;
    } else if (const auto* data = std::get_if<DataEvent>(&*event);
               data && data->dataKind == "download_progress") {
        if (const auto p = download_progress_of(*data)) {
            downloads_.observe(*p, now);
            downloadSeen_ |= std::ranges::any_of(p->files, [](const auto& f) { return f.started; });
        }
    }
}

mcpp::provider::NetworkReport network_check(const Env& env, std::chrono::milliseconds budget) {
    using namespace std::chrono;
    using json = nlohmann::json;
    if (mcpp::effects::offline_mode()) return {"offline", {}};
    std::error_code fileError;
    const bool inProcess = env.binary.empty();
    // The sources are the registry's; one not made yet is checked when it is made.
    if (inProcess && !inprocess::holds_home(env.home)) return {"skipped until the registry is made", {}};
    if (!inProcess && !std::filesystem::is_regular_file(env.binary, fileError)) return {"unavailable", {}};
    const auto deadline = steady_clock::now() + budget;
    auto run = [&](std::vector<std::string> args) -> std::optional<std::string> {
        const auto remaining = duration_cast<milliseconds>(deadline - steady_clock::now());
        if (remaining <= milliseconds::zero()) return std::nullopt;
        auto inv = invocation(env, std::move(args));
        inv.argv.front() = mcpp::home::spelling(env.binary);
        // In mcpp's working directory, not the home: started in the home,
        // xlings reads the home's `.xlings.json` as a project's and leaves
        // the configured official index out of the endpoints it names.
        inv.options.cwd.clear();
        inv.options.total = remaining;
        inv.options.report_spawn_failure = false;
        const auto r = execute_(env, inv);
        if (r.timed_out || r.exit_code != 0) return std::nullopt;
        return r.output;
    };
    // Do not run an unknown capability on an older provider: its generic CLI
    // may journal or initialize an operation before returning "unsupported".
    const auto info = inProcess ? inprocess::info()
                                : describe(env.binary, duration_cast<milliseconds>(deadline - steady_clock::now()));
    const auto has = [&](std::string_view feature) {
        return std::ranges::find(info.features, feature) != info.features.end();
    };
    const bool supported = inProcess || (has("network_diagnostics") && has("read_only_queries"));
    if (!supported) return {steady_clock::now() >= deadline ? "timeout" : "unsupported", {}};
    auto call = [&](std::string_view operation, const json& args, std::string_view kind) -> json {
        try {
            if (operation == "probe_url") mcpp::effects::note_network_access();
            const auto output = run({"interface", std::string(operation), "--args", args.dump()});
            if (!output) return nullptr;
            std::istringstream lines(*output);
            std::string line;
            while (std::getline(lines, line)) {
                auto event = json::parse(line, nullptr, false);
                if (event.is_object() && event.value("kind", "") == "data"
                    && event.value("dataKind", "") == kind && event.contains("payload"))
                    return event["payload"];
            }
            return nullptr;
        } catch (const std::exception&) { return nullptr; }
    };
    const auto discovered = call("network_endpoints", json::object(), "network_endpoints");
    if (!discovered.is_object() || !discovered.contains("endpoints")
        || !discovered["endpoints"].is_array())
        return {steady_clock::now() >= deadline ? "timeout" : "unsupported", {}};
    const auto& endpoints = discovered["endpoints"];
    mcpp::provider::NetworkReport report{"checked", {}};
    report.endpoints.resize(endpoints.size());
    std::atomic<std::size_t> next{0};
    auto worker = [&] {
        for (;;) {
            const auto i = next.fetch_add(1);
            if (i >= endpoints.size()) return;
            const auto& e = endpoints[i];
            auto& out = report.endpoints[i];
            try {
                out.resource = e.value("resource", "");
                out.region = e.value("region", "");
                out.status = "timeout";
                if (!e.contains("url") || !e["url"].is_string()) { out.status = "invalid_endpoint"; continue; }
                const auto data = call("probe_url", json{{"url", e["url"]}, {"socket_timeout_ms", 2000}}, "network_probe");
                if (!data.is_object()) continue;
                out.host = data.value("host", "");
                out.status = data.value("status", "unknown");
                out.httpStatus = data.value("http_status", 0);
                out.elapsedSeconds = data.value("elapsed_seconds", 0.0);
                out.reachable = data.value("reachable", false);
                out.proxy = data.value("proxy", false);
            } catch (const std::exception&) { out.status = "invalid_response"; }
        }
    };
    std::vector<std::jthread> workers;
    for (std::size_t i = 0; i < std::min<std::size_t>(4, endpoints.size()); ++i)
        workers.emplace_back(worker);
    for (auto& w : workers) w.join();
    return report;
}

// ─── install_with_progress ──────────────────────────────────────────

int install_with_progress(const Env& env, std::string_view target,
                          const BootstrapProgressCallback& cb,
                          bool quiet)
{
    const auto argsJson = nlohmann::json{{"targets", {std::string(target)}}, {"yes", true}}.dump();

    // One structured install attempt. Repeating a failed direct install through
    // the interface only retries the same operation and hides its first error.
    if (!quiet) print_status("Installing", target);
    mcpp::effects::note_network_access();
    std::optional<mcpp::home::Turn> turn;
    if (!hold_state_turn(turn, env, std::format("installing {}", target))) return 1;
    auto inv = invocation(env, { "interface", "install_packages", "--args", argsJson });

    int resultExitCode = -1;
    std::map<std::string, int> sourceAttempts;
    mcpp::ui::DownloadProgress download;
    InstallDeadline deadline;
    std::string progressDeadlineReason;
    std::vector<std::string> notices;   // `install_notices` payloads, stated after the install
    SlowDownloads slow{env};

    auto handle_line = [&](std::string_view line) {
        namespace jf = mcpp::libs::json_fields;
        deadline.observe(line);
        const auto ev = parse_event_line(line);
        if (!ev) return;
        if (const auto* r = std::get_if<ResultEvent>(&*ev)) {
            resultExitCode = r->exitCode;
            return;
        }
        if (const auto* e = std::get_if<ErrorEvent>(&*ev)) {
            mcpp::log::warn("provider", e->message);
            if (!quiet) print_status("Error", e->message);
            return;
        }
        const auto* data = std::get_if<DataEvent>(&*ev);
        if (!data || data->payloadJson.empty()) return;
        if (data->dataKind == "install_notices") {
            notices.push_back(data->payloadJson);
            return;
        }
        if (data->dataKind == "diagnostic") {
            state_rebuilt_scope(data->payloadJson);
            return;
        }
        // What the provider repaired in the home while it installed (xlings
        // protocol 1.11): a record that pointed at nothing, dropped so that it
        // refuses no install. Said here as an install the user asked for says
        // it (fetcher/progress.cppm): it changed the home, whichever install
        // came upon it -- an upgraded home's first is the pinned ninja.
        if (data->dataKind == "scope_repaired") {
            const auto j = nlohmann::json::parse(data->payloadJson, nullptr, false);
            if (!quiet && j.is_object() && j.contains("repairs") && j["repairs"].is_array())
                for (const auto& r : j["repairs"])
                    print_status("Repaired", std::format(
                        "{}@{} in mcpp's package home had no registration; {}",
                        jf::text(r, "target"), jf::text(r, "version"),
                        jf::text(r, "action") == "deactivated" ? "deactivated" : "dropped"));
            return;
        }
        const auto prog = download_progress_of(*data);
        if (!prog) return;
        slow.observe(*prog);
        for (const auto& file : prog->files) {
            if (!quiet && !file.sourceHost.empty() && sourceAttempts[file.name] != file.sourceAttempt) {
                sourceAttempts[file.name] = file.sourceAttempt;
                print_source(file.name, file.sourceHost, file.sourceAttempt);
            }
        }
        if (cb) cb(*prog);
        else if (!quiet) {
            std::vector<mcpp::ui::DownloadFile> files;
            for (const auto& f : prog->files)
                files.push_back({f.name, static_cast<std::size_t>(std::max(0.0, f.downloadedBytes)),
                    static_cast<std::size_t>(std::max(0.0, f.totalBytes)), f.started, f.finished});
            download.update(files, prog->elapsedSec);
        }
    };

    inv.options.streams = mcpp::run::Streams::output;
    inv.options.on_line = handle_line;
    inv.options.total = std::chrono::duration_cast<std::chrono::milliseconds>(kDirectInstallTimeout);
    inv.options.idle = std::chrono::duration_cast<std::chrono::milliseconds>(kInterfaceIdleTimeout);
    inv.options.should_stop = [&] {
        progressDeadlineReason = deadline.failure_reason();
        return !progressDeadlineReason.empty();
    };
    const auto ran = execute_(env, inv);
    const bool idleTimedOut = ran.timed_out;
    const int closeRc = ran.exit_code;
    if (!cb && !quiet) {
        if (!idleTimedOut && resultExitCode == 0 && closeRc == 0) download.finish();
        else download.finish_failed();
    }
    for (const auto& payload : notices) state_install_notices(payload);
    if (idleTimedOut) {
        const auto reason = progressDeadlineReason.empty() ? "provider process deadline exceeded"
                                                         : progressDeadlineReason;
        mcpp::log::warn("xlings", std::format("package install stopped: {}", reason));
        mcpp::provider::network::trouble("network/unreachable", std::format("download stopped: {}", reason),
                                         configured_mirror(env));
        return resultExitCode > 0 ? resultExitCode : 124;
    }
    return (resultExitCode != -1) ? resultExitCode : closeRc;
}

int install_direct(const Env& env, std::string_view target, bool quiet) {
    // The structured install: its progress is mcpp's to draw on either transport (the in-process
    // one prints nothing of its own).
    return install_with_progress(env, target, {}, quiet);
}

namespace {
// A capability whose lines a person reads: its log lines as the command line showed them, its
// error as one line. Returns the exit code.
int run_capability_shown(const Env& env, std::string_view capability, const nlohmann::json& args) {
    auto inv = capability_invocation(env, capability, args.dump());
    inv.options.streams = mcpp::run::Streams::output_error_shown;
    inv.options.on_line = [](std::string_view line) {
        const auto j = nlohmann::json::parse(line, nullptr, false);
        if (!j.is_object()) return;
        const auto kind = j.value("kind", std::string{});
        if (kind == "log" && j.value("level", std::string{}) != "debug")
            mcpp::ui::block(j.value("message", std::string{}) + "\n");
        else if (kind == "error")
            mcpp::ui::block(std::format("error: {}\n", j.value("message", std::string{})));
    };
    inv.options.total = std::chrono::duration_cast<std::chrono::milliseconds>(kDirectInstallTimeout);
    const auto ran = execute_(env, inv);
    if (ran.timed_out)
        mcpp::log::warn("xlings", std::format("`{}` did not finish within {} hours and was stopped", capability,
                                              kDirectInstallTimeout.count() / 3600));
    return ran.exit_code;
}
}

int download_to(const Env& env, std::span<const std::string> refs, const std::filesystem::path& dir) {
    if (!mcpp::effects::offline_mode()) mcpp::effects::note_network_access();
    return run_capability_shown(env, "download_packages",
                                nlohmann::json{{"targets", std::vector<std::string>(refs.begin(), refs.end())},
                                               {"to", dir.string()}});
}

int install_from(const Env& env, const std::filesystem::path& dir, std::span<const std::string> refs) {
    std::optional<mcpp::home::Turn> turn;
    if (!hold_state_turn(turn, env, std::format("installing from {}", dir.string()))) return 1;
    // BY PATH, AS EVERY PAYLOAD IS USED: the packages of a bundle are of several toolchains, and two of them register one
    // name (binutils' `ar` and llvm's). Asked for in one call, each with its programs in effect, the provider reported
    // that `ar` is not llvm's, and the bundle was refused on a home it had just been installed into.
    return run_capability_shown(env, "install_packages",
                                nlohmann::json{{"targets", std::vector<std::string>(refs.begin(), refs.end())},
                                               {"yes", true}, {"bundle", dir.string()}, {"keepSelection", true}});
}

// THE PROGRAMS A HOME IS SET UP WITH ARE OF THE MACHINE'S SYSTEM. One that starts images itself needs no runner for them
// and has no ELF program whose paths are rewritten, and no ninja is published as an image: nothing there is asked for. A
// build program that drives another build system finds the ninja of its environment.
static bool takes_programs_() { return !mcpp::toolchain::platform::starts_images_alone(); }

// patchelf is of ELF alone; macOS uses Mach-O and Windows uses PE.
static bool takes_patchelf_() { return mcpp::toolchain::platform::starts_programs_of(mcpplibs::os::platform::linux); }

std::vector<std::string> home_tools() {
    if (!takes_programs_()) return {};
    std::vector<std::string> out{std::format("xim:ninja@{}", pinned::kNinjaVersion)};
    if (!pinned::kOkrunVersion.empty()) out.push_back(std::format("xim:okrun@{}", pinned::kOkrunVersion));
    if (takes_patchelf_()) out.push_back(std::format("xim:patchelf@{}", pinned::kPatchelfVersion));
    return out;
}

std::expected<nlohmann::json, std::string>
capability_record(const Env& env, std::string_view capability, const nlohmann::json& args, std::string_view kind) {
    auto r = call(env, capability, args.dump(), nullptr);
    if (!r) return std::unexpected(r.error());
    if (r->exitCode != 0)
        return std::unexpected(r->error ? r->error->message
                                        : std::format("the provider's `{}` ended with {}", capability, r->exitCode));
    for (const auto& d : r->dataEvents) {
        if (d.dataKind != kind) continue;
        auto j = nlohmann::json::parse(d.payloadJson, nullptr, false);
        if (j.is_object()) return j;
    }
    return std::unexpected(std::format("the provider's `{}` answered no `{}` record", capability, kind));
}

std::expected<mcpp::provider::StoreCollection, std::string> collect_store(const Env& env, bool dryRun) {
    // A collection removes payloads an install of another process may be
    // about to name: it holds the turn every writer of the home's state holds.
    std::optional<mcpp::home::Turn> turn;
    if (!dryRun) {
        turn.emplace(state_dir(env), mcpp::provider::kStateTurn,
                     mcpp::home::LockRequest{.resource = "the install state of this home", .doing = "collecting the store"});
        if (auto why = refused_turn(turn); !why.empty()) return std::unexpected(std::move(why));
    }
    const auto record = capability_record(env, "collect_store", nlohmann::json{{"dry_run", dryRun}}, "store_collected");
    if (!record) return std::unexpected(record.error());
    mcpp::provider::StoreCollection out{.bytes = record->value("bytes", std::uintmax_t{0})};
    for (const auto& p : record->value("removed", nlohmann::json::array()))
        out.payloads.push_back({p.value("name", std::string{}), p.value("version", std::string{}), p.value("bytes", std::uintmax_t{0})});
    return out;
}

std::string adopt_index_snapshot(const Env& env, std::string_view name, const std::filesystem::path& snapshot) {
    auto r = capability_record(env, "adopt_index", {{"name", std::string(name)}, {"snapshot", snapshot.string()}},
                               "index_adopted");
    if (!r) return "unknown";
    const auto state = r->value("state", std::string{});
    if (state == "kept" && !r->value("reason", std::string{}).empty())
        mcpp::log::verbose("xlings", std::format("index {} kept: {}", name, r->value("reason", std::string{})));
    return state.empty() ? std::string("kept") : state;
}

// ─── Sandbox lifecycle ──────────────────────────────────────────────

namespace {
// A TOML string: basic, with the escapes TOML defines.
std::string toml_string(std::string_view s) { return mcpp::libs::toml::escape_string(s); }

// A package's key in `[dependencies]` (XT-14): bare for the default index, else `"index:name"`.
std::string dependency_key(std::string_view target) {
    const auto colon = target.find(':');
    if (colon == std::string_view::npos || target.substr(0, colon) == "xim") {
        const auto name = colon == std::string_view::npos ? target : target.substr(colon + 1);
        const bool bare = !name.empty() && std::ranges::all_of(name, [](char c) {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_';
        });
        return bare ? std::string(name) : toml_string(name);
    }
    return toml_string(target);
}

// The project's environment as the second version of the declaration (design 2026-12-18 §5.7):
// what `[xlings]` of mcpp.toml states, generated, never edited by a person. Its state is beside it
// (`.xlings/`), the provider's to write.
std::string project_declaration(std::span<const SeedRepo> repos, const ProjectEnv& penv, bool machineScope) {
    std::string text = machineScope
        ? "# mcpp's scope: what mcpp installs for the machine, by path. Generated from config.toml on every run.\n"
        : "# Generated by mcpp from mcpp.toml ([xlings], [indices]) on every build; edit mcpp.toml.\n";
    if (!penv.subos.empty() && penv.subos != "default")
        text += std::format("\n[subos]\nname = {}\n", toml_string(penv.subos));
    std::vector<std::pair<std::string, std::string>> deps;
    const auto add = [&](std::string_view target, std::string_view version) {
        const auto key = dependency_key(target);
        if (std::ranges::none_of(deps, [&](const auto& d) { return d.first == key; }))
            deps.emplace_back(key, version.empty() ? std::string("latest") : std::string(version));
    };
    // A workspace value is `[<index>:]<version>` beside a bare name (XlingsEntry::pin). The
    // declaration states the index on the key; a value that carries it makes the whole file
    // unreadable, and the provider then knows neither the project's packages nor its indexes.
    // An entry with no version is named, with its index, by `deps`.
    for (const auto& [target, pin] : penv.workspace) {
        if (pin.empty()) continue;
        const auto colon = pin.find(':');
        if (colon == std::string::npos) add(target, pin);
        else add(std::format("{}:{}", pin.substr(0, colon), target), std::string_view(pin).substr(colon + 1));
    }
    for (const auto& address : penv.deps) {
        const auto at = address.rfind('@');
        const auto colon = address.find(':');
        const bool versioned = at != std::string::npos && (colon == std::string::npos || at > colon);
        add(versioned ? std::string_view(address).substr(0, at) : std::string_view(address),
            versioned ? std::string_view(address).substr(at + 1) : std::string_view{});
    }
    if (!deps.empty()) {
        text += "\n[dependencies]\n";
        for (const auto& [key, version] : deps) text += std::format("{} = {}\n", key, toml_string(version));
    }
    for (const auto& r : repos) {
        text += std::format("\n[[index]]\nname = {}\nurl = {}\n", toml_string(r.name), toml_string(r.url));
        if (!r.source.empty()) text += std::format("source = {}\n", toml_string(r.source));
        if (!r.artifact.empty() && !r.artifactCn.empty())
            text += std::format("artifact = {{ GLOBAL = {}, CN = {} }}\n", toml_string(r.artifact), toml_string(r.artifactCn));
        else if (!r.artifact.empty())
            text += std::format("artifact = {}\n", toml_string(r.artifact));
        if (!r.dir.empty()) text += std::format("dir = {}\n", toml_string(r.dir.generic_string()));
        if (!r.store.empty()) text += std::format("store = {}\n", toml_string(r.store.generic_string()));
    }
    return text;
}
}  // namespace

namespace {
// THE BUILTIN REGISTRY IS MADE WHEN AN OPERATION FIRST NEEDS IT, never by reading the
// configuration (design 2026-12-18 §5.13). Making it fetches the index: its default environment's
// runtime is looked up there. A change of configuration needs no network, the mirror above all,
// which decides where that first fetch goes. Until then what mcpp states -- the indexes and the
// mirror -- is its record beside the registry (`kRegistryRecord`), which `declared_indices` reads.
struct Statement_ {
    std::vector<SeedRepo> repos;
    std::string mirror;
    nlohmann::json upstreams = nlohmann::json::array();   // as `set_store_upstreams` takes them
    std::filesystem::path runner;                         // the registry's entry (design 2026-12-18 D3)
    std::string layout;                                   // the library release that laid out its names
};

Statement_ recorded_statement_(const std::filesystem::path& home) {
    Statement_ out;
    std::ifstream in(home / kRegistryRecord, std::ios::binary);
    const auto j = nlohmann::json::parse(in, nullptr, false);
    if (!j.is_object()) return out;
    out.mirror = j.value("mirror", std::string{});
    out.runner = j.value("runner", std::string{});
    out.layout = j.value("layout", std::string{});
    if (j.contains("upstreams") && j["upstreams"].is_array()) out.upstreams = j["upstreams"];
    if (!j.contains("indexes") || !j["indexes"].is_array()) return out;
    for (const auto& e : j["indexes"]) {
        if (!e.is_object()) continue;
        SeedRepo r{.name = e.value("name", std::string{}), .url = e.value("url", std::string{}),
                   .source = e.value("source", std::string{}), .dir = e.value("dir", std::string{}),
                   .store = e.value("store", std::string{})};
        if (e.contains("artifact") && e["artifact"].is_object()) {
            r.artifact = e["artifact"].value("GLOBAL", std::string{});
            r.artifactCn = e["artifact"].value("CN", std::string{});
        }
        out.repos.push_back(std::move(r));
    }
    return out;
}

// Written when it says something else (a reader never sees half of it: write_file replaces);
// whether it did.
bool record_statement_(const std::filesystem::path& home, const Statement_& s) {
    nlohmann::json rows = nlohmann::json::array();
    for (const auto& r : s.repos) {
        nlohmann::json row{{"name", r.name}, {"url", r.url}};
        if (!r.dir.empty()) row["dir"] = r.dir.generic_string();
        if (!r.store.empty()) row["store"] = r.store.generic_string();
        if (!r.source.empty()) row["source"] = r.source;
        if (!r.artifact.empty()) {
            row["artifact"] = nlohmann::json{{"GLOBAL", r.artifact}};
            if (!r.artifactCn.empty()) row["artifact"]["CN"] = r.artifactCn;
        }
        rows.push_back(std::move(row));
    }
    nlohmann::json doc{{"indexes", std::move(rows)}};
    if (!s.mirror.empty()) doc["mirror"] = s.mirror;
    if (!s.upstreams.empty()) doc["upstreams"] = s.upstreams;
    if (!s.runner.empty()) doc["runner"] = s.runner.generic_string();
    if (!s.layout.empty()) doc["layout"] = s.layout;
    const auto text = doc.dump(2) + "\n";
    std::ifstream in(home / kRegistryRecord, std::ios::binary);
    const std::string have{std::istreambuf_iterator<char>(in), {}};
    in.close();
    if (have == text) return false;
    std::error_code ec;
    std::filesystem::create_directories(home, ec);
    write_file(home / kRegistryRecord, text);
    return true;
}

// What the program of the other transport would run under: the run's sources and limits, an
// unreachable network among them.
std::vector<inprocess::Variable> variables_of_(const Env& env) {
    return mcpp::run::started_environment(invocation(env, {"self", "init"}).options);
}

// The entry a statement names, while its program is there: a registry is made before its entry is
// installed, and the bootstrap that installs the entry states it.
std::filesystem::path runner_of_(const Statement_& s) {
    std::error_code ec;
    return !s.runner.empty() && std::filesystem::is_regular_file(s.runner, ec) ? s.runner : std::filesystem::path{};
}
}  // namespace

namespace {
// Makes the registry a statement describes, or brings it forward. What it waits for is said; a warning is the
// log's (a file of the registry it repaired), and the rest is its problem, when it has one.
std::expected<void, std::string> make_as_stated_(const Env& env, const Statement_& statement, const std::filesystem::path& runner,
                                                 const std::filesystem::path& bundle = {}) {
    struct Waits final : EventHandler {
        void on_log(const LogEvent& e) override {
            if (e.passing) (void)mcpp::ui::waiting(e.message);
            else if (e.level == "warn") mcpp::log::verbose("xlings", e.message);
        }
    } waits;
    return inprocess::create(env.home, statement.repos, statement.mirror, variables_of_(env), runner, bundle, waits);
}
}  // namespace

bool make_registry(const Env& env, const std::filesystem::path& bundle) {
    if (!env.binary.empty() || inprocess::stands(env.home)) return true;
    const auto statement = recorded_statement_(env.home);
    if (auto made = make_as_stated_(env, statement, runner_of_(statement), bundle); !made) {
        mcpp::log::warn("xlings", made.error());
        return false;
    }
    if (!statement.upstreams.empty())
        if (auto r = capability_record(env, "set_store_upstreams", {{"upstreams", statement.upstreams}}, "store_upstreams"); !r)
            mcpp::diag::degraded("provider/upstreams", std::format("the upstreams were not stated: {}", r.error()),
                                 "payloads an upstream holds are installed again in this home");
    return true;
}

void seed_xlings_json(const Env& env,
                      std::span<const SeedRepo> repos,
                      std::string_view mirror,
                      const ProjectEnv& penv)
{
    // A project's environment: the declaration beside its state, written when it says something
    // else (a reader never sees half of it: write_file replaces).
    if (!env.projectDir.empty()) {
        const auto file = env.projectDir / "xlings.toml";
        const auto text = project_declaration(repos, penv, env.byPath);
        std::ifstream in(file, std::ios::binary);
        const std::string have{std::istreambuf_iterator<char>(in), {}};
        in.close();
        if (have != text) write_file(file, text);
        return;
    }
    // The builtin registry: mcpp's record of the statement, and the registry brought forward to it
    // when it is made; one not made yet is made from the record when an operation first needs it.
    // A made registry is brought forward when the statement changes, not on every run: that takes
    // the registry's lock and lays it out again, and a build waited for any install in the home.
    // The record follows the registry: one that could not be stated is tried again by the next run.
    if (env.binary.empty()) {
        const auto recorded = recorded_statement_(env.home);
        auto statement = recorded;
        statement.repos.assign(repos.begin(), repos.end());
        if (!mirror.empty()) statement.mirror = std::string(mirror);
        if (!inprocess::holds_home(env.home)) {
            record_statement_(env.home, statement);
            return;
        }
        if (!record_statement_(env.home, statement)) return;
        if (auto made = make_as_stated_(env, statement, runner_of_(statement)); !made) {
            record_statement_(env.home, recorded);
            mcpp::diag::degraded("provider/registry",
                std::format("the registry at {} could not be stated: {}", env.home.string(), made.error()),
                "the indexes and the mirror of config.toml do not reach it");
        }
        return;
    }
    nlohmann::json indexes = nlohmann::json::array();
    for (const auto& r : repos) {
        nlohmann::json row{{"name", r.name}, {"url", r.url}};
        if (!r.dir.empty()) row["dir"] = r.dir.generic_string();
        if (!r.store.empty()) row["store"] = r.store.generic_string();
        if (!r.source.empty()) row["source"] = r.source;
        if (!r.artifact.empty()) {
            row["artifact"] = nlohmann::json{{"GLOBAL", r.artifact}};
            if (!r.artifactCn.empty()) row["artifact"]["CN"] = r.artifactCn;
        }
        indexes.push_back(std::move(row));
    }
    nlohmann::json args{{"indexes", std::move(indexes)}};
    if (!mirror.empty()) args["mirror"] = std::string(mirror);
    if (auto made = capability_record(env, "init_home", args, "home_created"); !made)
        mcpp::diag::degraded("provider/registry",
            std::format("the home at {} could not be stated: {}", env.home.string(), made.error()),
            "the indexes and the mirror of config.toml do not reach it");
}

std::string configured_mirror(const Env& env) {
    // In this process the library's answer as it last read or set it: this is asked while an
    // operation runs (the advice on slow downloads), when the library takes no second call.
    if (env.binary.empty())
        return inprocess::holds_home(env.home) ? inprocess::mirror(env.home) : recorded_statement_(env.home).mirror;
    auto r = capability_record(env, "index_mirror", nlohmann::json::object(), "index_mirror");
    return r ? r->value("mirror", std::string{}) : std::string{};
}

std::expected<void, std::string> config_set_mirror(const Env& env, std::string_view mirror) {
    if (mirror.empty()) return {};
    // A registry not made yet takes the mirror when it is made, and its first fetch goes there.
    if (env.binary.empty() && !inprocess::holds_home(env.home)) {
        auto statement = recorded_statement_(env.home);
        statement.mirror = std::string(mirror);
        record_statement_(env.home, statement);
        return {};
    }
    auto r = capability_record(env, "set_index_mirror", {{"mirror", std::string(mirror)}}, "index_mirror");
    if (!r) return std::unexpected(r.error());
    // The record follows a made registry: a later change of the indexes brings it forward with the
    // mirror it has, not the one recorded before.
    if (env.binary.empty()) {
        auto statement = recorded_statement_(env.home);
        statement.mirror = std::string(mirror);
        record_statement_(env.home, statement);
    }
    return {};
}

void set_upstreams(const Env& env, std::span<const mcpp::provider::Upstream> upstreams) {
    nlohmann::json list = nlohmann::json::array();
    for (const auto& u : upstreams) {
        nlohmann::json e{{"home", u.home.generic_string()}};
        if (!u.store.empty()) e["store"] = u.store.generic_string();
        if (!u.namespaces.empty()) e["namespaces"] = u.namespaces;
        list.push_back(std::move(e));
    }
    // A registry not made yet takes them when it is made.
    if (env.binary.empty() && env.projectDir.empty() && !inprocess::holds_home(env.home)) {
        auto statement = recorded_statement_(env.home);
        statement.upstreams = std::move(list);
        record_statement_(env.home, statement);
        return;
    }
    // Stated on every run, written only when it changes: the write holds the home's state lock, and
    // a build that waited for another home's install to state the same list was told so.
    if (auto have = capability_record(env, "store_upstreams", nlohmann::json::object(), "store_upstreams");
        have && have->value("upstreams", nlohmann::json::array()) == list)
        return;
    if (auto r = capability_record(env, "set_store_upstreams", {{"upstreams", std::move(list)}}, "store_upstreams"); !r)
        mcpp::diag::degraded("provider/upstreams", std::format("the upstreams were not stated: {}", r.error()),
                             "payloads an upstream holds are installed again in this home");
}

std::vector<mcpp::provider::Duplicate> duplicates(const Env& env) {
    std::vector<mcpp::provider::Duplicate> out;
    auto r = capability_record(env, "store_duplicates", nlohmann::json::object(), "store_duplicates");
    if (!r || !r->contains("duplicates") || !(*r)["duplicates"].is_array()) return out;
    for (const auto& row : (*r)["duplicates"])
        if (row.is_object())
            out.push_back({row.value("local", std::string{}), row.value("upstream", std::string{})});
    return out;
}

std::string link_to_upstream(const Env& env, const mcpp::provider::Duplicate& d) {
    auto r = capability_record(env, "link_to_upstream",
                               {{"local", d.local.string()}, {"upstream", d.upstream.string()}}, "store_linked");
    return r ? std::string{} : r.error();
}

void ensure_init(const Env& env, bool quiet) {
    auto marker = paths::sandbox_init_marker(env);
    if (std::filesystem::exists(marker)) return;

    // Ensure the home directory exists before cd'ing into it.
    std::error_code ec;
    std::filesystem::create_directories(env.home, ec);

    if (!quiet)
        print_status("Initializing", "mcpp's registry (one-time)");
    mcpp::log::ScopedTimer _t_init("init", "sandbox layout (xlings self init)");
    // `self init` initialises the global sandbox, so it runs in global mode
    // whatever the caller's project directory is.
    Env globalEnv = env;
    globalEnv.projectDir.clear();
    std::optional<mcpp::home::Turn> turn;
    if (!hold_state_turn(turn, globalEnv, "initialising the sandbox")) return;
    int rc = 0;
    if (globalEnv.binary.empty()) {
        // The builtin registry: made (or brought forward) by the linked library.
        if (!make_registry(globalEnv)) rc = 1;
    } else {
        auto inv = invocation(globalEnv, { "self", "init" });
        inv.options.streams = mcpp::run::Streams::discard;
        inv.options.total = std::chrono::seconds{120};
        rc = execute_(globalEnv, inv).exit_code;
    }
    if (rc != 0 && !quiet) {
        mcpp::diag::degraded("provider/sandbox-init",
            std::format("`xlings self init` failed for the sandbox at '{}'", env.home.string()),
            "packages that are installed into the sandbox may fail to install");
    }

    // The first real `xlings install` (the next bootstrap step) triggers
    // xlings to fetch its package index — a one-time, network-bound step
    // with no output of its own. Announce it so the user knows the silent
    // wait that follows is expected. This runs once: ensure_init is gated
    // by the sandbox-init marker above.
    if (!quiet)
        print_status("Fetching", "package index (one-time)");
}

void ensure_patchelf(const Env& env, bool quiet,
                     const BootstrapProgressCallback& cb)
{
    if (!takes_patchelf_()) return;
    auto toolDir = paths::xim_tool(env, "patchelf", pinned::kPatchelfVersion);
    auto binary  = toolDir / "bin" / "patchelf";
    if (std::filesystem::exists(binary)) return;

    // Clean up incomplete installation residue (e.g. from Ctrl+C interrupt).
    if (std::filesystem::exists(toolDir)) {
        if (!quiet)
            print_status("Repairing", "patchelf (incomplete installation, cleaning up)");
        std::error_code ec;
        std::filesystem::remove_all(toolDir, ec);
    }

    if (!quiet)
        print_status("Installing", "patchelf into mcpp's registry (one-time)");
    mcpp::log::ScopedTimer _t_pe("init", std::format("bootstrap patchelf@{}", pinned::kPatchelfVersion));
    int rc = install_with_progress(env,
        std::format("xim:patchelf@{}", pinned::kPatchelfVersion), cb, quiet);
    if (rc != 0 && !quiet) {
        mcpp::diag::degraded("provider/patchelf-bootstrap",
            "patchelf could not be installed into mcpp's sandbox",
            "later installs may skip rewriting the interpreter and search paths of ELF files");
    }
}

// Whether a registry's entry, `.../xim-x-okrun/<version>/...`, is there and of a release mcpp goes on with.
static bool okrun_serves_(const std::filesystem::path& entry) {
    std::error_code ec;
    const std::vector<std::filesystem::path> parts(entry.begin(), entry.end());
    const auto at = std::ranges::find(parts, std::filesystem::path("xim-x-okrun"));
    return std::distance(at, parts.end()) > 2 && std::filesystem::is_regular_file(entry, ec)
        && mcpp::xpkg_version::compare_keys(std::next(at)->string(), pinned::kOkrunFloor) >= 0;
}

void ensure_runner(const Env& env, bool quiet, const BootstrapProgressCallback& cb) {
    // THE BUILTIN REGISTRY'S ENTRY IS THE PINNED OKRUN (design 2026-12-18 D3): every name an
    // environment of the registry provides is a link to it with a launch record beside it, which
    // okrun reads when it is started under that name. A reused home's entry is its xlings'.
    if (!env.binary.empty() || pinned::kOkrunVersion.empty() || !takes_programs_()) return;
    const auto dir = paths::xim_tool(env, "okrun", pinned::kOkrunVersion);
    // A POSIX payload holds the program in bin/, a Windows one at its root.
    const auto program = [&] {
        for (const auto* place : {"bin/okrun", "okrun"}) {
            std::error_code ec;
            if (auto p = dir / (std::string(place) + std::string(mcpplibs::os::conventions().exe_suffix));
                std::filesystem::is_regular_file(p, ec))
                return p;
        }
        return std::filesystem::path{};
    };
    auto statement = recorded_statement_(env.home);
    auto runner = program();
    // An entry at or above the floor serves: an upgrade of mcpp installs no okrun for a registry that has one.
    if (runner.empty() && okrun_serves_(statement.runner)) runner = statement.runner;
    // The names are laid out by the library this mcpp links, so a registry an earlier release of it
    // laid out is laid out again; what a release at least this one's laid out stands, with the entry
    // it took, so two mcpp sharing the registry do not take turns. Measured: a registry whose entry
    // an mcpp linking xlings 2026.12.21.1 moved to okrun 0.8.4 kept its names on okrun 0.8.1, which that
    // release read as another program's, and no later run with the entry unchanged mended it.
    const auto layout = inprocess::info().version;
    if (okrun_serves_(statement.runner) && mcpp::xpkg_version::compare_keys(statement.layout, layout) >= 0) return;
    // UPKEEP WAITS FOR NOBODY (mcpp#1130). The registry has an entry, and another command is changing it:
    // an install holds its lock for as long as it downloads. A later run brings the entry forward.
    std::error_code gone;
    if (!runner.empty() && std::filesystem::is_regular_file(statement.runner, gone) && inprocess::holds_home(env.home)
        && !mcpp::home::FileLock::try_acquire(env.home, ".xlings.lock"))
        return;
    if (runner.empty()) {
        // THE PIN MOVED, AND THE ENTRY THE REGISTRY HAS STILL SERVES. Where the home's index does not
        // list the new version yet, the entry stays until an update of the index brings it: the first
        // run after an upgrade fetches no index. Where it is listed and cannot be installed, it is
        // asked for again after a day, as ninja's pin is (mcpp#945). Every command after an upgrade
        // reported an error and that no program would start, though each did.
        std::error_code ec;
        const auto text_of = [](const std::filesystem::path& p) {
            std::ifstream in(p);
            return std::string{std::istreambuf_iterator<char>(in), {}};
        };
        const auto kept = std::filesystem::is_regular_file(statement.runner, ec) ? std::filesystem::path(statement.runner)
                                                                                 : std::filesystem::path{};
        const auto attempt = dir.parent_path() / ".pinned-attempt";
        const auto at = std::filesystem::last_write_time(attempt, ec);
        const bool asked = !ec && text_of(attempt) == pinned::kOkrunVersion
            && std::filesystem::file_time_type::clock::now() - at < std::chrono::hours(24);
        const bool listed = text_of(official_package_file(env, "okrun"))
            .contains(std::format("[\"{}\"]", pinned::kOkrunVersion));
        int rc = 1;
        if (kept.empty() || (listed && !asked)) {
            if (!quiet) print_status("Installing", "okrun, the entry of mcpp's registry (one-time)");
            mcpp::log::ScopedTimer _t("init", std::format("bootstrap okrun@{}", pinned::kOkrunVersion));
            rc = install_with_progress(env, std::format("xim:okrun@{}", pinned::kOkrunVersion), cb, quiet);
            runner = program();
            if (runner.empty()) std::ofstream(attempt) << pinned::kOkrunVersion;
        }
        if (runner.empty()) {
            if (kept.empty()) {
                if (!quiet)
                    mcpp::diag::degraded("provider/runner",
                        std::format("okrun {}, the entry of mcpp's registry, could not be installed (exit {})",
                                    pinned::kOkrunVersion, rc),
                        "a program an environment of the registry provides by name does not start; builds use "
                        "their payloads by path and are unaffected");
                return;
            }
            mcpp::log::info("provider", std::format("okrun {} is not to be had now; the registry keeps {}",
                                                    pinned::kOkrunVersion, kept.string()));
            runner = kept;
        }
        if (statement.runner == runner && mcpp::xpkg_version::compare_keys(statement.layout, layout) >= 0) return;
    }
    const auto recorded = statement;
    statement.runner = runner;
    statement.layout = layout;
    record_statement_(env.home, statement);
    // A registry not made yet is made with it.
    if (!inprocess::holds_home(env.home)) return;
    if (auto made = make_as_stated_(env, statement, runner); !made) {
        record_statement_(env.home, recorded);
        if (!quiet)
            mcpp::diag::degraded("provider/runner",
                std::format("the registry at {} could not take okrun as its entry: {}", env.home.string(), made.error()),
                "a program an environment of the registry provides by name does not start");
        return;
    }
    mcpp::compat::retire_registry_entry(env.home);
}

void ensure_ninja(const Env& env, bool quiet,
                  const BootstrapProgressCallback& cb)
{
    if (!takes_programs_()) return;
    auto root = paths::xim_tool_root(env, "ninja");
    auto ninja_name = std::string("ninja") + std::string(mcpplibs::os::conventions().exe_suffix);
    // THE PINNED VERSION, NOT ANY VERSION (mcpp#945). A home that holds
    // another ninja installs the pinned one beside it: the pin is what carries
    // a correction, and "some ninja exists" kept every home made before the
    // pin moved on the version it had. Where the install fails (no network),
    // the home keeps the ninja it has and the build says which it runs; the
    // install is asked again after a day, not on every run.
    std::string other;
    const auto attempt = root / ".pinned-attempt";
    if (std::filesystem::exists(root)) {
        std::error_code ec;
        if (std::filesystem::exists(root / std::string(pinned::kNinjaVersion) / ninja_name, ec)) return;
        for (auto& v : std::filesystem::directory_iterator(root, ec)) {
            if (std::filesystem::exists(v.path() / ninja_name)) other = v.path().filename().string();
        }
        if (other.empty()) {
            // Directory exists but no version has a working binary — residue.
            if (!quiet)
                print_status("Repairing", "ninja (incomplete installation, cleaning up)");
            std::filesystem::remove_all(root, ec);
        } else if (auto at = std::filesystem::last_write_time(attempt, ec);
                   !ec && std::filesystem::file_time_type::clock::now() - at < std::chrono::hours(24)) {
            return;
        }
    }
    // A HOME THAT HAS A NINJA IS TOLD IN ONE LINE. It is the program build
    // programs are told of (mcpp runs its own graphs): the pin that moved is taken
    // through xlings as every payload is, beside the version the home has,
    // and the run names what it replaces. In a reused home the other ninja is
    // its owner's, selected in its environment, which the pin installed beside
    // it leaves as it is (design 2026-12-18 §5.13): nothing is replaced.
    const bool owners = !env.binary.empty();
    if (!quiet)
        print_status(other.empty() || owners ? "Installing" : "Updating",
            other.empty() ? std::string("ninja into mcpp's registry (one-time)")
            : owners      ? std::format("ninja {} (for build programs) beside the home's ninja {}, whose selection stays",
                                        pinned::kNinjaVersion, other)
                          : std::format("ninja {} -> {} (for build programs, through xlings)", other, pinned::kNinjaVersion));
    mcpp::log::ScopedTimer _t_ninja("init", std::format("bootstrap ninja@{}", pinned::kNinjaVersion));
    int rc = install_with_progress(env,
        std::format("xim:ninja@{}", pinned::kNinjaVersion), cb, quiet);
    if (rc != 0 && !other.empty()) {
        std::ofstream(attempt) << pinned::kNinjaVersion << "\n";
        if (!quiet)
            mcpp::diag::degraded("provider/ninja-pin",
                std::format("ninja {} could not be installed (exit {})", pinned::kNinjaVersion, rc),
                std::format("build programs are told of ninja {}, which lacks the correction of ninja-build/ninja#2662", other));
        return;
    }
    if (rc != 0) {
        // AN INDEX THAT DOES NOT LIST THE PIN YET (a mirror behind, a cached
        // index) still lists the version the pin is a correction of: a fresh
        // home takes that one and says what it lacks, and the pin is asked
        // again after a day.
        if (!quiet)
            mcpp::diag::degraded("provider/ninja-pin",
                std::format("ninja {} could not be installed (exit {}); installing ninja {}",
                            pinned::kNinjaVersion, rc, pinned::kNinjaBaseVersion),
                std::format("build programs are told of ninja {}, which lacks the correction of ninja-build/ninja#2662",
                            pinned::kNinjaBaseVersion));
        rc = install_with_progress(env,
            std::format("xim:ninja@{}", pinned::kNinjaBaseVersion), cb, quiet);
        std::error_code ec;
        if (rc == 0 && std::filesystem::exists(root, ec)) std::ofstream(attempt) << pinned::kNinjaVersion << "\n";
    }
    if (rc != 0 && !quiet) {
        mcpp::diag::degraded("provider/ninja-bootstrap",
            std::format("ninja could not be installed into mcpp's sandbox (exit {})", rc),
            "a build program that drives another build system finds a ninja on PATH only");
    }
}

namespace {

// "NASM version 2.16.03 compiled on ..." → true iff ≥ 2.16. A binary that
// fails to run or reports something unparseable is unusable — false.
bool nasm_version_ok(const std::filesystem::path& bin) {
    auto r = mcpp::run::capture_exec({bin.string(), "-v"});
    if (r.exit_code != 0) return false;
    auto pos = r.output.find("version ");
    if (pos == std::string::npos) return false;
    int major = 0, minor = 0;
    const char* p = r.output.c_str() + pos + 8;
    while (*p >= '0' && *p <= '9') major = major * 10 + (*p++ - '0');
    if (*p++ != '.') return false;
    while (*p >= '0' && *p <= '9') minor = minor * 10 + (*p++ - '0');
    return major > 2 || (major == 2 && minor >= 16);
}

} // namespace

std::optional<std::filesystem::path> find_sandbox_nasm(const Env& env) {
    auto root = paths::xim_tool_root(env, "nasm");
    auto nasm_name = std::string("nasm") + std::string(mcpplibs::os::conventions().exe_suffix);
    std::error_code ec;
    if (!std::filesystem::exists(root, ec)) return std::nullopt;
    for (auto& v : std::filesystem::directory_iterator(root, ec)) {
        for (auto cand : { v.path() / nasm_name, v.path() / "bin" / nasm_name }) {
            if (std::filesystem::exists(cand, ec) && nasm_version_ok(cand))
                return cand;
        }
    }
    return std::nullopt;
}

// THE ECOSYSTEM COPY IS TRIED FIRST, AND IT USED TO BE TRIED SECOND.
//
// This function answered `which("nasm")` before looking in the sandbox, so a
// machine with an assembler on PATH assembled with that one and a machine
// without downloaded the pinned `xim:nasm`. Three machines could produce three
// different objects from one source tree with nothing in the build saying so,
// which is the property every other tool in this engine is arranged to avoid:
// the compiler, the linker, ninja and patchelf all come from the graph or the
// sandbox, and none of them asks PATH first.
//
// The host copy is kept, and only as a last resort: a machine that is offline
// and already has a usable assembler can still build, which is the one case
// the sandbox route cannot serve. When it is the one used, the caller says so
// in the build report rather than leaving it silent --- `nasm_is_from_host`
// below is how the caller tells the two apart.
std::optional<std::filesystem::path> find_usable_nasm(const Env& env) {
    if (auto sandboxed = find_sandbox_nasm(env)) return sandboxed;
    auto nasm_name = std::string("nasm") + std::string(mcpplibs::os::conventions().exe_suffix);
    if (auto sys = mcpp::invocation::which(nasm_name);
        sys && nasm_version_ok(*sys)) {
        return sys;
    }
    return std::nullopt;
}

// Whether a path `find_usable_nasm` returned is the host's rather than the
// sandbox's. Asked by the caller so that a host tool reaching a build is
// NAMED there; a host tool that reaches a build silently is the defect, not
// the host tool.
//
// Judged LEXICALLY, as the build cache judges a store: a payload installed by
// link from an upstream home is this home's, and resolving the link names the
// upstream's directory, which read as the host's.
bool nasm_is_from_host(const Env& env, const std::filesystem::path& bin) {
    const auto rel = bin.lexically_normal().lexically_relative(paths::xim_tool_root(env, "nasm").lexically_normal());
    return rel.empty() || *rel.begin() == "..";
}

// ─── Index freshness ────────────────────────────────────────────────

bool is_index_fresh(const Env& env, std::int64_t ttlSeconds) {
    return is_index_dir_fresh(default_index_dir(env), ttlSeconds);
}

bool is_official_index_fresh(const Env& env, std::int64_t ttlSeconds) {
    return is_index_dir_fresh(official_index_dir(env), ttlSeconds);
}

IndexStatus default_index_status(const Env& env, std::int64_t ttlSeconds) {
    return index_status_for(default_index_dir(env), ttlSeconds);
}

IndexStatus official_index_status(const Env& env, std::int64_t ttlSeconds) {
    return index_status_for(official_index_dir(env), ttlSeconds);
}

bool is_official_package_index_fresh(const Env& env,
                                     std::string_view packageName,
                                     std::int64_t ttlSeconds) {
    if (!is_official_index_fresh(env, ttlSeconds)) return false;
    auto pkg = official_package_file(env, packageName);
    return !pkg.empty()
        && std::filesystem::exists(pkg)
        && official_index_cache_matches_package_file(env, packageName);
}

// The one entry point every refresh in this process passes through.
//
//   an index-side change must never take mcpp from "works" to "does not work"
//
// A published index can raise its client-version floor (index.toml
// min_mcpp). An index mcpp owns (one whose data directory mcpp declared,
// design 2026-10-16 §6) is therefore fetched into a staging directory beside
// it (xlings' `sync_index` with a destination, X1), judged there, and swapped
// in only when this mcpp can read it -- or when the copy in use is no better.
// The rest (the provider's own indexes, which carry no floor of mcpp's) are
// refreshed by the provider in place; it leaves an owned index that is there
// to its owner.
namespace {
std::atomic<long long> g_index_refresh_timeout_s{kDefaultIndexRefreshTimeout.count()};

struct StagedOutcome {
    std::vector<std::filesystem::path> kept;        // the refreshed copy needs a newer mcpp; the old one stays
    std::vector<std::filesystem::path> unusable;    // no copy this mcpp can read
    std::map<std::filesystem::path, std::string> requiredMcpp;
};

// One owned index: <dir>.staging-<n> fetched, judged, then exchanged with
// <dir> (or renamed onto it when there is none yet); the staging directory
// holds the old copy afterwards and is removed.
std::expected<void, std::string> refresh_owned(const Env& env, const paths::DeclaredIndex& d, StagedOutcome& out) {
    std::error_code ec;
    auto staging = d.dir;
    staging += std::format(".staging-{:x}", std::random_device{}());
    std::filesystem::create_directories(d.dir.parent_path(), ec);
    const auto args = nlohmann::json{{"name", d.name}, {"dest", staging.generic_string()}}.dump();
    auto r = call(env, "sync_index", args, nullptr);
    if (!r || r->exitCode != 0 || !std::filesystem::is_directory(staging, ec)) {
        std::filesystem::remove_all(staging, ec);
        return std::unexpected(std::format("{}: {}", d.name, !r ? r.error()
                                                             : r->error ? r->error->message : std::string("no source gave it")));
    }
    const bool present = std::filesystem::exists(d.dir, ec);
    const bool before = present && mcpp::pm::index_usable(d.dir);
    if (!mcpp::pm::index_usable(staging)) {
        if (auto c = mcpp::pm::read_index_contract(staging)) out.requiredMcpp[d.dir] = c->minMcpp;
        if (before) {
            std::filesystem::remove_all(staging, ec);
            out.kept.push_back(d.dir);
            return {};
        }
        out.unusable.push_back(d.dir);
    }
    auto swapped = present ? mcpplibs::os::fs::exchange(staging, d.dir)
                           : mcpplibs::os::fs::place(staging, d.dir);
    std::filesystem::remove_all(staging, ec);
    if (!swapped) {
        return std::unexpected(std::format("{}: the refreshed copy could not replace the one in use: {}",
                                           d.name, swapped.error().message()));
    }
    mark_index_refreshed(d.dir);
    return {};
}

// The raw sync. Everything that makes a refresh SAFE lives in the wrapper
// below; this function's only job is to run the provider's refresh and report.
std::expected<void, std::string> update_index_unguarded(const Env& env, bool quiet);
} // namespace

void set_index_refresh_timeout(std::chrono::seconds timeout) {
    g_index_refresh_timeout_s.store(
        timeout.count() > 0 ? timeout.count() : kDefaultIndexRefreshTimeout.count(),
        std::memory_order_relaxed);
}

std::chrono::seconds index_refresh_timeout() {
    return std::chrono::seconds{g_index_refresh_timeout_s.load(std::memory_order_relaxed)};
}

std::expected<void, std::string> update_index(const Env& env, bool quiet) {
    return update_index_unguarded(env, quiet);
}

namespace {
// Every index a reader of this home reads, as it judges one: the provider's own and each declared.
bool every_index_present(const Env& env) {
    return index_present(official_index_dir(env))
        && std::ranges::all_of(paths::declared_indices(env),
                               [](const auto& d) { return index_present(d.dir); });
}

std::expected<void, std::string> update_index_unguarded(const Env& env, bool quiet) {
    // Offline is absolute: no caller gets to reach the network by going around
    // the decision layer. Reported as success so a build that can still resolve
    // everything locally proceeds — the caller that genuinely needed the data
    // fails on its own missing answer, with a message that says so.
    if (mcpp::effects::offline_mode()) {
        mcpp::log::verbose("index", "offline mode: skipping index update");
        return {};
    }

    // Cross-process mutex. The sync rewrites a tree several concurrent mcpp
    // processes read (parallel CI jobs on one MCPP_HOME, two terminals, a
    // workspace fan-out), and it also writes the refresh markers. The BMI cache
    // has had this guard for a while; the index never did.
    //
    // NON-BLOCKING BY DESIGN: whoever holds the lock is already doing the exact
    // work we wanted, so waiting buys nothing and a queue of stalled builds is
    // precisely the symptom this whole change exists to remove. Skipping is
    // also why this must not be reported as failure.
    std::error_code lockEc;
    std::filesystem::create_directories(paths::index_data(env), lockEc);
    auto lock = mcpp::home::FileLock::try_acquire(paths::index_data(env));
    if (!lock) {
        // UNLESS THERE IS NO INDEX TO READ (mcpp#927, 2026-11-12 §18 P3). A
        // process that skipped the refresh then read an index another process
        // was still fetching, or exchanging on a volume without an atomic
        // exchange, and reported "no local package index" for a home that had
        // one a moment later. Such a reader waits for the refresh it skipped;
        // one with every index skips as before. Every index is the provider's
        // own (xim) and each the home declares, judged as a reader judges one
        // (`index_present`): the declared directories alone, by existence,
        // let a reader skip beside a first fetch of xim, and beside a declared
        // directory made and not yet filled.
        if (every_index_present(env)) {
            mcpp::log::verbose("index",
                "another process is refreshing the index — skipping this one");
            return {};
        }
        auto waited = mcpp::home::FileLock::acquire(
            paths::index_data(env), ".lock",
            {.resource = "the package index another mcpp is refreshing", .doing = "refreshing the package index"});
        if (!waited)
            return std::unexpected(waited.error().message() + std::format(" [{}]", waited.error().token()));
        return {};
    }

    // The indices mcpp owns, each staged and judged before it replaces the
    // copy in use. A floor is not an error of the run (an index is data;
    // mcpp is the program): each case is one closing notice, printed after
    // the command's own output, and only because this run refreshed.
    StagedOutcome staged;
    std::string unrefreshed;   // each index that was not refreshed, with its reason
    const auto note = [&](std::string_view why) { unrefreshed += (unrefreshed.empty() ? "" : "; ") + std::string(why); };
    for (const auto& d : paths::declared_indices(env))
        if (!d.owned) continue;
        else if (const auto made = refresh_owned(env, d, staged); !made) note(made.error());
    auto advice = [&](const std::filesystem::path& dir) {
        auto it = staged.requiredMcpp.find(dir);
        return mcpp::pm::index_floor_upgrade_advice(
            it == staged.requiredMcpp.end() ? std::string_view{} : std::string_view{it->second});
    };
    for (auto& dir : staged.kept)
        mcpp::diag::closing("index/requires-newer-mcpp", std::format(
            "the refreshed package index `{}` requires a newer mcpp; this run "
            "used the previous index. {}", dir.filename().string(), advice(dir)));
    for (auto& dir : staged.unusable)
        mcpp::diag::closing("index/requires-newer-mcpp", std::format(
            "the package index `{}` requires a newer mcpp and no earlier copy is "
            "usable; packages it serves cannot be resolved. {}", dir.filename().string(), advice(dir)));

    // Through the NDJSON interface, as installs are (W11): the refresh reports
    // its steps as events and is drawn by the same renderer, instead of the
    // bare CLI's terminal text, which was either reprinted verbatim or, for
    // the automatic refresh, discarded, so a refresh of many seconds showed
    // nothing. The interface's `update_packages` and the CLI's `update` are
    // one function in xlings (xim::cmd_update).
    auto inv = invocation(env, { "interface", "update_packages", "--args", "{}" });
    inv.options.streams = mcpp::run::Streams::output;
    inv.options.total = std::chrono::duration_cast<std::chrono::milliseconds>(index_refresh_timeout());
    mcpp::effects::note_network_access();
    // The index sync is a network git operation; a single transient blip (DNS,
    // TLS reset, a mirror hiccup) otherwise fails a cold `mcpp self env` /
    // first-run init outright (e.g. CI's index/sandbox bootstrap). Retry with
    // linear backoff. The success path returns on the FIRST attempt — zero
    // added latency in steady state; only a genuine failure pays the backoff.
    constexpr int kMaxAttempts = 3;
    int rc = 0;
    std::string reason;
    const auto refreshBound = index_refresh_timeout();
    for (int attempt = 1; attempt <= kMaxAttempts; ++attempt) {
        bool timedOut = false;
        {
            IndexRefreshRenderer renderer;
            inv.options.on_line = [&renderer](std::string_view line) { renderer.line(line); };
            const auto ran = execute_(env, inv);
            rc = ran.exit_code;
            timedOut = ran.timed_out;
            if (rc == 0 && renderer.result_exit() > 0) rc = renderer.result_exit();
            if (rc != 0 || timedOut) renderer.fail();
            reason = renderer.reason();
        }
        if (rc == 0 && !timedOut) {
            mark_known_indexes_refreshed(env);
            // What this run fetched is what a newer mcpp is read from at its end (§5.15).
            mcpp::upgrade::note_index_synced();
            if (!unrefreshed.empty()) return std::unexpected(unrefreshed);
            return {};
        }
        // A refresh that exceeded its bound is not retried: the retries exist for
        // a transient failure that ends, and a connection that never answers
        // would only be waited on three times. The caller treats the refresh as
        // failed and resolves from the local index, as it does for any failure.
        if (timedOut) {
            mcpp::diag::degraded("index/refresh-timeout",
                std::format("the package index refresh did not finish within {} seconds and was stopped",
                            refreshBound.count()),
                "the build continues with the local index, which may not have the newest versions",
                "the bound is [index] refresh_timeout in mcpp's config.toml");
            note(std::format("not finished within {} seconds", refreshBound.count()));
            return std::unexpected(unrefreshed);
        }
        if (attempt < kMaxAttempts) {
            int delay = attempt * 2;  // 2s, then 4s
            mcpp::log::verbose("index", std::format(
                "index update attempt {}/{} failed (rc {}); retrying in {}s",
                attempt, kMaxAttempts, rc, delay));
            std::this_thread::sleep_for(std::chrono::seconds(delay));
        }
    }
    // Said, not only logged, to a caller that refreshes on its own (`quiet`:
    // the TTL refresh before a build), which continues with the local index;
    // `mcpp index update` reports the failure itself.
    if (quiet)
        mcpp::diag::degraded("index/refresh-failed",
            std::format("the package index refresh failed after {} attempts ({})", kMaxAttempts,
                        reason.empty() ? std::format("exit {}", rc) : reason),
            "the build continues with the local index, which may not have the newest versions");
    note(reason.empty() ? std::format("exit {}", rc) : reason);
    return std::unexpected(unrefreshed);
}
} // namespace

void ensure_index_fresh(const Env& env, std::int64_t ttlSeconds, bool quiet) {
    if (is_index_fresh(env, ttlSeconds)) return;
    if (!quiet)
        print_status("Updating", "package index (auto-refresh)");
    (void)update_index(env, /*quiet=*/true);   // said there: the caller goes on with the index there is
}

bool official_package_present(const Env& env, std::string_view packageName) {
    auto pkg = official_package_file(env, packageName);
    std::error_code ec;
    return !pkg.empty() && std::filesystem::exists(pkg, ec);
}

} // namespace mcpp::provider::xlings
