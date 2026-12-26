// mcpp.bmi_cache.maintenance — inspection and pruning of the global build
// cache, plus the shared fs-size/byte-formatting helpers they are built on.
//
// Layout walked here (see bmi_cache.cppm):
//   $MCPP_HOME/build-cache/v1/pkg/<index>/<pkg>@<ver>/<key16>/entry.json
//   $MCPP_HOME/build-cache/v1/std/<identity>/std-module.json
//   $MCPP_HOME/build-cache/v1/tool/<index>/<pkg>@<ver>/<key>/entry.json
//     (a host tool, mcpp.build.tool_store; last use = the record's time)
//   $MCPP_HOME/cache/{build-database,pack-formats,publish-plan}/<key>/.mcpp-plan
//     (the work directory of a plan that describes; last use = the record's time)
//
// Two things this file did wrong before the layout change and that the new
// entry.json fixes:
//
//   * pruning ranked entries by the DIRECTORY's mtime, which only ever recorded
//     when an entry was written. A dependency that hit on every single build
//     looked as stale as one nobody had touched in a month, so `prune` was
//     "drop what was populated long ago", not an LRU. entry.json carries an
//     `accessed` stamp that bmi_cache::touch_accessed refreshes on every hit.
//   * `clean` began with remove_all(<root>/"deps"), a path that never existed
//     (dep entries lived at <root>/<fp>/deps) — dead code in front of the loop
//     that actually did the work.

export module mcpp.bmi_cache.maintenance;

import std;
import nlohmann.json;

namespace mcpp::bmi_cache {

export std::uintmax_t dir_size(const std::filesystem::path& p);

export std::string human_bytes(std::uintmax_t n);

// Parse `<N>{s,m,h,d}` into seconds.
export std::optional<std::int64_t> parse_duration(std::string_view v);

// Parse `<N>{B,KiB,MiB,GiB,TiB}` (suffix optional, case-insensitive, bare
// number = bytes) into bytes.
export std::optional<std::uintmax_t> parse_size(std::string_view v);

// THE WORK DIRECTORIES OF PLANS THAT DESCRIBE (mcpp#969). `mcpp emit
// build-database`, `mcpp pack --list-formats` and the pin check of `mcpp
// publish` plan a project without writing into it (PrepareIntent::Describe),
// each in a directory of the home, `cache/<area>/<key>`, one per project.
// Nothing removed one: a home measured on 2026-11-19 held 626 of them, 3.4 GB,
// most of them for projects that no longer existed. A plan states its use on
// the directory's record, and `cache list`, `gc`, `prune` and the collection
// after a build treat each directory as an entry. Removing one costs nothing
// but the next plan's writing it again (SPEC-005 R2.1).
export enum class PlanArea { BuildDatabase, PackFormats, PublishPlan };

// The work directory of a plan of `area` named `key`, created, with its use
// stated: the record is written when the directory is new and its time set to
// now otherwise. `project` is what `cache list` names the directory by.
export std::filesystem::path plan_work_dir(PlanArea area, std::string_view key,
                                           const std::filesystem::path& project);

// How long ago `stampSeconds` was, as the commands here word it ("3d ago").
export std::string age_text(std::int64_t stampSeconds);

// `mcpp cache dir` — where IS the cache? Before this, `cache *`, `doctor` and
// `clean --bmi-cache` each resolved the root themselves while config.cppm's
// reset path used GlobalConfig::bmiCacheDir, and the copies could disagree.
export int cache_dir();

// `mcpp cache list [--json]`.
// The legacy `--json` payload, as a value.
//
// Split out so `--format json` can put the SAME object inside an envelope
// without the two drifting. The two spellings are not the same output --
// `--json` has shipped with `{root, entries}` at the top level and this
// repository's e2e asserts those keys, so it keeps that shape for ever --
// but they must always describe the same cache.
export nlohmann::json cache_list_json(std::string_view sort = {}, std::string_view kind = {});

export int cache_list(bool asJson, std::string_view sort = {}, std::string_view kind = {});

// `mcpp cache info <pkg>@<ver>`.
export int cache_info(const std::string& needle);

// `mcpp cache prune --older-than <N>{s,m,h,d}` — kept as the age-only form.
export int cache_prune(const std::string& v);

// `mcpp cache gc [--max-size N] [--older-than N]` — real LRU, driven by
// entry.json's `accessed` stamp.
export int cache_gc(const std::string& maxSizeArg, const std::string& olderThanArg, bool dryRun = false);

// `mcpp cache clean [--deps] [--std] [--all] [--legacy]`.
export int cache_clean(bool deps, bool stds, bool tools, bool all, bool legacy);

// COLLECTION BY LAST USE, AFTER A BUILD (mcpp#874). Nothing collected the
// cache unless a user ran `gc`: superseded package versions, every std
// module a toolchain ever built and every variant of every host tool stayed.
// After a successful build, at most once a day, an entry of any kind not used
// for `[cache] unused_days` (config.toml; default 30, 0 turns it off) is
// removed -- the same entries `cache prune --older-than <N>d` removes, std
// modules included, each of which a hit marks used.
export void collect_unused_entries();

// `mcpp cache verify` — entry.json against the disk, for every entry.
export int cache_verify();

// `mcpp cache stats [--json] [--format json]` — logical and physical
// occupancy, deduplication savings, toolchain generations and what collection
// would consider reclaimable (mcpp#1153).
export std::expected<nlohmann::json, std::string> cache_stats_json(int top = 10);
export int cache_stats(bool asJson, int top = 10);

// `mcpp cache explain <key | pkg@ver>` — how one entry was addressed, what it
// depends on and what it would cost to rebuild.
export int cache_explain(const std::string& needle);

// `mcpp cache dedup [--dry-run]` — link the payload files already in the cache
// to their content blobs, reclaiming duplicates written before blobs existed.
export int cache_dedup(bool dryRun);

// `mcpp cache compress [--older-than N] [--dry-run]` — zstd-compress the cold
// payloads of package and unit entries; a hit expands them before use.
export int cache_compress(const std::string& olderThanArg, bool dryRun = false);

} // namespace mcpp::bmi_cache

module :private;

import mcpp.home;
import mcpp.home.files;   // mark_used
import mcpp.libs.blob_store;
import mcpp.libs.cache_size;
import mcpp.libs.entry_sizes;
import mcpp.libs.toml;
import mcpp.toolchain.fingerprint;   // hash_string
import mcpp.ui;
import mcpp.diag;
import mcpplibs.os.fs;
import mcpplibs.os.process;

namespace mcpp::bmi_cache {

std::uintmax_t dir_size(const std::filesystem::path& p) {
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) return 0;
    std::uintmax_t total = 0;
    for (auto& e : std::filesystem::recursive_directory_iterator(p, ec)) {
        if (ec) break;
        std::error_code ec2;
        if (e.is_regular_file(ec2) && !ec2) {
            total += e.file_size(ec2);
        }
    }
    return total;
}

std::string human_bytes(std::uintmax_t n) {
    constexpr const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double v = static_cast<double>(n);
    int u = 0;
    while (v >= 1024.0 && u < 4) { v /= 1024.0; ++u; }
    return std::format("{:.1f} {}", v, units[u]);
}

std::optional<std::int64_t> parse_duration(std::string_view v) {
    if (v.size() < 2) return std::nullopt;
    char unit = v.back();
    std::int64_t n = 0;
    try { n = std::stoll(std::string(v.substr(0, v.size() - 1))); }
    catch (...) { return std::nullopt; }
    switch (unit) {
        case 's': return n;
        case 'm': return n * 60;
        case 'h': return n * 3600;
        case 'd': return n * 86400;
        default:  return std::nullopt;
    }
}

std::optional<std::uintmax_t> parse_size(std::string_view v) {
    std::size_t digits = 0;
    while (digits < v.size() && std::isdigit(static_cast<unsigned char>(v[digits])))
        ++digits;
    if (digits == 0) return std::nullopt;
    std::uintmax_t n = 0;
    try { n = std::stoull(std::string(v.substr(0, digits))); }
    catch (...) { return std::nullopt; }
    std::string suffix;
    for (auto c : v.substr(digits))
        if (!std::isspace(static_cast<unsigned char>(c)))
            suffix.push_back(static_cast<char>(std::tolower(
                static_cast<unsigned char>(c))));
    if (suffix.empty() || suffix == "b")   return n;
    if (suffix == "k" || suffix == "kib" || suffix == "kb") return n * 1024ull;
    if (suffix == "m" || suffix == "mib" || suffix == "mb") return n * 1024ull * 1024;
    if (suffix == "g" || suffix == "gib" || suffix == "gb") return n * 1024ull * 1024 * 1024;
    if (suffix == "t" || suffix == "tib" || suffix == "tb")
        return n * 1024ull * 1024 * 1024 * 1024;
    return std::nullopt;
}

namespace {

struct PlanAreaInfo {
    PlanArea         area;
    std::string_view dir;       // under `<home>/cache/`
    std::string_view command;   // what plans there, as `cache list` names it
};

constexpr std::array<PlanAreaInfo, 3> kPlanAreas{{
    {PlanArea::BuildDatabase, "build-database", "emit build-database"},
    {PlanArea::PackFormats,   "pack-formats",   "pack --list-formats"},
    {PlanArea::PublishPlan,   "publish-plan",   "publish"},
}};

// The record whose time is the directory's last use (mcpp::home::mark_used);
// its one line is the project root the directory plans.
constexpr std::string_view kPlanRecord = ".mcpp-plan";

std::filesystem::path plan_area_root(const PlanAreaInfo& area) {
    return mcpp::home::root() / "cache" / area.dir;
}

} // namespace

std::filesystem::path plan_work_dir(PlanArea area, std::string_view key,
                                           const std::filesystem::path& project) {
    const auto& info = *std::ranges::find(kPlanAreas, area, &PlanAreaInfo::area);
    const auto dir = plan_area_root(info) / std::string(key);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto record = dir / kPlanRecord;
    if (std::filesystem::exists(record, ec))
        mcpp::home::mark_used(record);
    else
        std::ofstream(record, std::ios::binary) << mcpplibs::os::fs::generic_utf8(project) << '\n';
    return dir;
}

namespace {

std::filesystem::path pkg_root()    { return mcpp::home::cache_root() / "pkg"; }
std::filesystem::path std_root()    { return mcpp::home::cache_root() / "std"; }
std::filesystem::path tool_root()   { return mcpp::home::cache_root() / "tool"; }

struct Entry {
    std::filesystem::path dir;
    std::string           kind;        // "pkg" | "std" | "tool" | "unit" | ...
    std::string           label;       // "<index>/<pkg>@<ver>" | "std"
    std::string           key;
    std::string           toolchain;   // generation word; empty when unknown
    std::filesystem::path sourceProject;   // unit entries: project root when written
    std::uintmax_t        size = 0;
    std::int64_t          accessed = 0; // seconds since epoch; 0 = unknown
    std::size_t           fileCount = 0;
    bool                  complete = true;
    bool                  compressed = false;   // holds a cold-compressed payload
    std::string           problem;
};

// The generation word for a package entry's `inputs.toolchain`, or its recorded
// `toolchain` field. Entries written before the field existed derive the same
// word from the inputs they do carry.
std::string toolchain_of_inputs(const nlohmann::json& j) {
    if (j.contains("toolchain") && j["toolchain"].is_string()) return j["toolchain"].get<std::string>();
    if (!j.contains("inputs") || !j["inputs"].is_object()) return {};
    const auto it = j["inputs"].find("toolchain");
    if (it == j["inputs"].end() || !it->is_object()) return {};
    return mcpp::toolchain::hash_string(it->dump());
}

std::string toolchain_of_std(const nlohmann::json& j) {
    return mcpp::toolchain::hash_string(
        j.value("compiler", std::string{}) + '\x1f' +
        j.value("compiler_version", std::string{}) + '\x1f' +
        j.value("driver_identity", std::string{}));
}

struct CacheSettings {
    mcpp::libs::cache_size::Kind limit = mcpp::libs::cache_size::Kind::Limited;
    std::uintmax_t maxSize = 20ull * 1024 * 1024 * 1024;
    double         highWatermark = 0.90;
    double         lowWatermark = 0.80;
    std::int64_t   unusedDays = 30;
    bool           compress = false;
    std::int64_t   compressAfterDays = 14;
};

std::expected<CacheSettings, std::string> cache_settings() {
    CacheSettings s;
    std::error_code ec;
    const auto config = mcpp::home::root() / "config.toml";
    if (!std::filesystem::exists(config, ec)) return s;
    auto doc = mcpp::libs::toml::parse_file(config, {.duplicates = mcpp::libs::toml::Duplicates::last});
    if (!doc) return s;
    s.unusedDays = doc->get_int("cache.unused_days").value_or(s.unusedDays);
    if (doc->contains("cache.max_size")) {
        const auto* value = doc->get("cache.max_size");
        if (!value || !value->is_string())
            return std::unexpected(std::format(
                "{}: [cache] max_size must be a string: \"Infinity\", \"None\", or a size such as \"20GiB\"",
                config.string()));
        const auto policy = mcpp::libs::cache_size::parse(value->as_string());
        if (!policy) return std::unexpected(std::format("{}: {}", config.string(), policy.error()));
        s.limit = policy->kind;
        if (policy->kind == mcpp::libs::cache_size::Kind::Limited) s.maxSize = policy->bytes;
    }
    if (auto v = doc->get_double("cache.high_watermark"); v && *v > 0.0 && *v <= 1.0)
        s.highWatermark = *v;
    if (auto v = doc->get_double("cache.low_watermark"); v && *v >= 0.0 && *v < s.highWatermark)
        s.lowWatermark = *v;
    if (auto v = doc->get_bool("cache.compress")) s.compress = *v;
    if (auto v = doc->get_int("cache.compress_after_days"); v && *v >= 0)
        s.compressAfterDays = *v;
    return s;
}

// The most recently used toolchain generation of each kind. Collection protects
// it: a fresh toolchain's entries are what the next build is about to read.
std::map<std::string, std::string, std::less<>>
newest_generations(const std::vector<Entry>& entries) {
    std::map<std::string, std::string, std::less<>> out;
    std::map<std::string, std::int64_t, std::less<>> when;
    for (const auto& e : entries) {
        if (e.toolchain.empty()) continue;
        auto it = when.find(e.kind);
        if (it == when.end() || e.accessed > it->second) {
            when[e.kind] = e.accessed;
            out[e.kind] = e.toolchain;
        }
    }
    return out;
}

// Eviction order: incomplete entries first, then entries of another toolchain
// generation, then the least recently used.
int eviction_rank(const Entry& e, const std::map<std::string, std::string, std::less<>>& current) {
    if (!e.complete) return 0;
    const auto it = current.find(e.kind);
    if (it != current.end() && (e.toolchain.empty() || it->second != e.toolchain)) return 1;
    return 2;
}

// Whether collection should keep the entry: it belongs to the most recently
// used toolchain generation of its kind.
bool current_generation(const Entry& e, const std::map<std::string, std::string, std::less<>>& current) {
    const auto it = current.find(e.kind);
    return it != current.end() && !e.toolchain.empty() && it->second == e.toolchain;
}

std::optional<nlohmann::json> read_json(const std::filesystem::path& p) {
    std::ifstream is(p);
    if (!is) return std::nullopt;
    nlohmann::json j;
    try { is >> j; } catch (...) { return std::nullopt; }
    return j;
}

std::int64_t stamp_of(const nlohmann::json& j, const char* field) {
    auto it = j.find(field);
    if (it == j.end()) return 0;
    if (it->is_number_integer()) return it->get<std::int64_t>();
    if (it->is_string()) {
        try { return std::stoll(it->get<std::string>()); } catch (...) {}
    }
    return 0;
}

// mtime fallback for entries with no `accessed` stamp (std entries, and package
// entries written by an mcpp that predates the field).
//
// file_time_type is std::chrono::file_clock, whose epoch is NOT the Unix epoch —
// reading time_since_epoch() and comparing it against system_clock produced ages
// like "74509d ago". `clock_cast` would be the standard answer but libc++ does
// not provide it, so measure the mtime as an OFFSET FROM NOW in the file clock
// and apply that offset to the system clock. That needs no shared epoch and no
// conversion trait — and "how long ago" is all any caller wants anyway.
std::int64_t dir_mtime_seconds(const std::filesystem::path& p) {
    std::error_code ec;
    auto t = std::filesystem::last_write_time(p, ec);
    if (ec) return 0;
    auto age = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::file_clock::now() - t);
    auto nowSys = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch());
    return (nowSys - age).count();
}

// Bytes and regular files under the entry, entry.json excepted -- the same
// two numbers bmi_cache's record_footprint stores when it writes an entry.
void measure(Entry& e) {
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(e.dir, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code fe;
        if (!it->is_regular_file(fe) || fe || it->path().filename() == "entry.json") continue;
        e.size += it->file_size(fe);
        ++e.fileCount;
    }
}

// Verify a package entry's file list against the disk: each file there, and of the size the entry
// states for it.
void check_pkg_files(Entry& e, const nlohmann::json& j) {
    std::vector<std::string> files;
    if (auto it = j.find("bmi"); it != j.end() && it->is_array())
        for (auto& v : *it)
            if (v.is_string()) files.push_back("bmi/" + v.get<std::string>());
    if (auto it = j.find("obj"); it != j.end() && it->is_array()) {
        for (auto& v : *it) {
            if (!v.is_string()) continue;
            auto rel = v.get<std::string>();
            // mcpp#344: an entry's obj addresses must be package-internal —
            // downward, relative, no drive letter. An address that escapes the
            // entry is one that was derived from some consumer's build tree,
            // which is precisely the defect that made two consumers of one key
            // disagree about the layout. Report it here so the invariant is
            // auditable offline rather than only observable as a build that
            // dies in ninja's graph phase.
            if (rel.empty() || rel.starts_with("/") || rel.starts_with("..")
                || rel.find(':') != std::string::npos) {
                e.complete = false;
                e.problem = std::format(
                    "obj address is not package-internal: '{}'", rel);
                return;
            }
            files.push_back("obj/" + rel);
        }
    }
    // A cold-compressed payload has a sidecar in place of the named file; the
    // sidecar is the file this verification is about.
    std::erase_if(files, [&](const std::string& rel) {
        return mcpp::libs::blob_store::is_compressed(e.dir / rel);
    });
    const auto damaged = mcpp::libs::entry_sizes::damaged(e.dir, files);
    if (damaged.empty()) return;
    std::error_code ec;
    e.complete = false;
    e.problem = std::format("{} {}", std::filesystem::exists(e.dir / damaged.front(), ec) ? "cut short:" : "missing",
                            damaged.front());
}

bool holds_compressed(const std::filesystem::path& entry) {
    std::error_code ec;
    return std::filesystem::exists(entry / std::string(mcpp::libs::blob_store::kCompressedMarker), ec);
}

// The payload files of an entry, as its `sizes` statement names them; an entry
// from before that statement derives the list from `entry.json`.
std::vector<std::string> payload_names(const Entry& e) {
    std::vector<std::string> names;
    {
        std::ifstream in(e.dir / "sizes");
        for (std::string line; std::getline(in, line);) {
            const auto tab = line.rfind('\t');
            if (tab != std::string::npos) names.push_back(line.substr(0, tab));
        }
    }
    if (!names.empty()) return names;
    if (auto j = read_json(e.dir / "entry.json")) {
        if (j->contains("bmi") && (*j)["bmi"].is_array())
            for (const auto& v : (*j)["bmi"]) if (v.is_string()) names.push_back("bmi/" + v.get<std::string>());
        if (j->contains("obj") && (*j)["obj"].is_array())
            for (const auto& v : (*j)["obj"]) if (v.is_string()) names.push_back("obj/" + v.get<std::string>());
        if (!names.empty()) return names;
    }
    // Entries written by an earlier mcpp may have neither `sizes` nor `entry.json`
    // (units and std modules): every regular file except the entry's own records
    // is a payload.
    static constexpr std::array<std::string_view, 8> kRecords{
        "entry.json", "manifest.tsv", "meta.json", "sizes", "payloads",
        "std-module.json", ".lock", ".mcpp-compressed"};
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(e.dir, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code fe;
        if (!it->is_regular_file(fe) || fe) continue;
        const auto name = it->path().filename().string();
        if (name.starts_with('.') || name.ends_with(mcpp::libs::blob_store::kCompressedSuffix)
            || std::ranges::contains(kRecords, std::string_view(name)))
            continue;
        names.push_back(it->path().lexically_relative(e.dir).generic_string());
    }
    return names;
}

// Update a package entry's recorded footprint after compression or expansion;
// `cache list` and `cache stats` read those numbers instead of walking it.
void refresh_pkg_footprint(const Entry& e) {
    auto j = read_json(e.dir / "entry.json");
    if (!j) return;
    std::uintmax_t bytes = 0, files = 0;
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(e.dir, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code fe;
        if (!it->is_regular_file(fe) || fe || it->path().filename() == "entry.json") continue;
        bytes += it->file_size(fe);
        ++files;
    }
    (*j)["size"] = bytes;
    (*j)["files"] = files;
    auto tmp = e.dir / "entry.json";
    tmp += std::format(".tmp.{:x}", std::random_device{}());
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return;
        out << j->dump(2) << "\n";
        if (!out) return;
    }
    std::filesystem::rename(tmp, e.dir / "entry.json", ec);
    if (ec) std::filesystem::remove(tmp, ec);
}

std::vector<Entry> walk_pkg_entries(bool verify = false) {
    std::vector<Entry> out;
    std::error_code ec;
    auto root = pkg_root();
    if (!std::filesystem::exists(root, ec)) return out;
    for (auto& idx : std::filesystem::directory_iterator(root, ec)) {
        if (!idx.is_directory()) continue;
        for (auto& pkg : std::filesystem::directory_iterator(idx.path(), ec)) {
            if (!pkg.is_directory()) continue;
            for (auto& key : std::filesystem::directory_iterator(pkg.path(), ec)) {
                if (!key.is_directory()) continue;
                Entry e;
                e.dir   = key.path();
                e.kind  = "pkg";
                e.key   = key.path().filename().string();
                e.label = idx.path().filename().string() + "/"
                        + pkg.path().filename().string();
                e.compressed = holds_compressed(e.dir);
                auto j = read_json(e.dir / "entry.json");
                if (!j) {
                    e.complete = false;
                    e.problem  = "no readable entry.json";
                } else {
                    e.accessed = stamp_of(*j, "accessed");
                    e.toolchain = toolchain_of_inputs(*j);
                    if (verify) check_pkg_files(e, *j);
                }
                // The later of the stamp an entry was written with and its
                // record's time, which a use sets (mcpp::home::mark_used).
                e.accessed = std::max(e.accessed, dir_mtime_seconds(e.dir / "entry.json"));
                if (e.accessed == 0) e.accessed = dir_mtime_seconds(e.dir);
                // The footprint the entry recorded when it was written (see
                // record_footprint); measured only for an entry from before
                // the field. This command writes nothing, so the answer is not
                // stored back here -- the entry's next use stores it.
                if (j && j->contains("size") && (*j)["size"].is_number_unsigned()
                    && j->contains("files") && (*j)["files"].is_number_unsigned()) {
                    e.size = (*j)["size"].get<std::uintmax_t>();
                    e.fileCount = static_cast<decltype(e.fileCount)>((*j)["files"].get<std::uintmax_t>());
                } else {
                    measure(e);
                }
                out.push_back(std::move(e));
            }
        }
    }
    return out;
}

std::vector<Entry> walk_std_entries() {
    std::vector<Entry> out;
    std::error_code ec;
    auto root = std_root();
    if (!std::filesystem::exists(root, ec)) return out;
    for (auto& d : std::filesystem::directory_iterator(root, ec)) {
        if (!d.is_directory()) continue;
        Entry e;
        e.dir  = d.path();
        e.kind = "std";
        e.key  = d.path().filename().string();
        auto j = read_json(e.dir / "std-module.json");
        if (!j) {
            e.complete = false;
            e.problem  = "no readable std-module.json";
            e.label    = "std";
        } else {
            e.label = std::format("std {}@{} {} {}",
                                  j->value("compiler", std::string{"?"}),
                                  j->value("compiler_version", std::string{"?"}),
                                  j->value("cpp_standard", std::string{"?"}),
                                  j->value("stdlib", std::string{"?"}));
            e.toolchain = toolchain_of_std(*j);
        }
        // A use sets the record's time (mcpp::home::mark_used).
        e.accessed = std::max(dir_mtime_seconds(e.dir), dir_mtime_seconds(e.dir / "std-module.json"));
        measure(e);
        out.push_back(std::move(e));
    }
    return out;
}

// Host tools (mcpp#874). An entry's last use is its record's time, which a
// hit refreshes (tool_store::touch); `.build/` holds the sub-builds in flight.
std::vector<Entry> walk_tool_entries() {
    std::vector<Entry> out;
    std::error_code ec;
    auto root = tool_root();
    if (!std::filesystem::exists(root, ec)) return out;
    for (auto& idx : std::filesystem::directory_iterator(root, ec)) {
        if (!idx.is_directory() || idx.path().filename() == ".build") continue;
        for (auto& pkg : std::filesystem::directory_iterator(idx.path(), ec)) {
            if (!pkg.is_directory()) continue;
            for (auto& key : std::filesystem::directory_iterator(pkg.path(), ec)) {
                if (!key.is_directory()) continue;
                Entry e;
                e.dir   = key.path();
                e.kind  = "tool";
                e.key   = key.path().filename().string();
                e.label = idx.path().filename().string() + "/" + pkg.path().filename().string();
                std::error_code fe;
                if (!std::filesystem::is_regular_file(e.dir / "entry.json", fe)) {
                    e.complete = false;
                    e.problem  = "no entry.json";
                    e.accessed = dir_mtime_seconds(e.dir);
                } else {
                    e.accessed = dir_mtime_seconds(e.dir / "entry.json");
                    if (auto j = read_json(e.dir / "entry.json")) e.toolchain = toolchain_of_inputs(*j);
                }
                measure(e);
                out.push_back(std::move(e));
            }
        }
    }
    return out;
}

// Package and tool entries: what `prune` and `gc` collect by last use.
// THE PATCHED SOURCE TREES OF VARIANTS (design 2026-11-02 §14.1): one per
// package, version and patch set, under the home's `cache/src`, each last used
// when a build last asked for it (its `.mcpp-variant' record is touched then).
// Collected as the cache's entries are: by `gc`, `prune`, and after a build
// once unused for `[cache] unused_days`.
std::vector<Entry> walk_variant_entries() {
    std::vector<Entry> out;
    std::error_code ec;
    const auto root = mcpp::home::root() / "cache" / "src";
    if (!std::filesystem::exists(root, ec)) return out;
    for (auto& pkg : std::filesystem::directory_iterator(root, ec)) {
        if (!pkg.is_directory()) continue;
        for (auto& v : std::filesystem::directory_iterator(pkg.path(), ec)) {
            if (!v.is_directory()) continue;
            Entry e;
            e.dir   = v.path();
            e.kind  = "source";
            e.key   = v.path().filename().string();
            e.label = std::format("{}@{} (patched source)", pkg.path().filename().string(), e.key);
            std::error_code fe;
            if (std::filesystem::is_regular_file(e.dir / ".mcpp-variant", fe)) {
                e.accessed = dir_mtime_seconds(e.dir / ".mcpp-variant");
            } else {
                e.complete = false;
                e.problem  = "no .mcpp-variant record (an interrupted patching)";
                e.accessed = dir_mtime_seconds(e.dir);
            }
            measure(e);
            out.push_back(std::move(e));
        }
    }
    return out;
}

// THE OUTPUTS OF BUILD PROGRAMS IN THE HOME (design 2026-11-20 §5.2): one per
// package, version and contract under `build-cache/v1/out`, each last used when
// a build last ran or replayed the program (its `.mcpp-used` is touched then).
// A directory a build still names is made again by the program's next run.
std::vector<Entry> walk_program_out_entries() {
    std::vector<Entry> out;
    std::error_code ec;
    const auto root = mcpp::home::cache_root() / "out";
    if (!std::filesystem::exists(root, ec)) return out;
    for (auto& pkg : std::filesystem::directory_iterator(root, ec)) {
        if (!pkg.is_directory()) continue;
        for (auto& v : std::filesystem::directory_iterator(pkg.path(), ec)) {
            if (!v.is_directory()) continue;
            Entry e;
            e.dir   = v.path();
            e.kind  = "program-out";
            e.key   = v.path().filename().string();
            e.label = std::format("{} (build program's output, {})", pkg.path().filename().string(), e.key);
            std::error_code fe;
            e.accessed = std::filesystem::is_regular_file(e.dir / ".mcpp-used", fe)
                ? dir_mtime_seconds(e.dir / ".mcpp-used") : dir_mtime_seconds(e.dir);
            measure(e);
            out.push_back(std::move(e));
        }
    }
    return out;
}

// The work directories of plans that describe (plan_work_dir): one per
// project and area, each last used when a plan last ran in it. Collected as
// the cache's entries are; like a build program's outputs and the units, the
// one flag of `cache clean` that removes them is `--all`.
std::vector<Entry> walk_plan_entries() {
    std::vector<Entry> out;
    for (const auto& area : kPlanAreas) {
        std::error_code ec;
        const auto root = plan_area_root(area);
        for (auto& d : std::filesystem::directory_iterator(root, ec)) {
            if (!d.is_directory()) continue;
            Entry e;
            e.dir  = d.path();
            e.kind = "work";
            e.key  = mcpplibs::os::fs::generic_utf8(d.path().filename());
            const auto record = e.dir / kPlanRecord;
            std::string project;
            std::error_code fe;
            if (std::filesystem::is_regular_file(record, fe)) {
                e.accessed = dir_mtime_seconds(record);
                if (std::ifstream is(record, std::ios::binary); is) std::getline(is, project);
            } else {
                // Written by an mcpp before the record: the directory's time is
                // the last plan that wrote or removed a file directly in it.
                e.accessed = dir_mtime_seconds(e.dir);
            }
            e.label = project.empty()
                ? std::format("{} (work directory)", area.command)
                : std::format("{} (work directory of {})", area.command, project);
            measure(e);
            out.push_back(std::move(e));
        }
    }
    return out;
}

// THE UNITS (design 2026-11-20 §5.3): one per compile key and manifest under
// `build-cache/v1/unit/<k>/<key>/<manifest>`, last used when a build last
// placed it (its `manifest.tsv` is touched then).
std::vector<Entry> walk_unit_entries() {
    std::vector<Entry> out;
    std::error_code ec;
    const auto root = mcpp::home::cache_root() / "unit";
    if (!std::filesystem::exists(root, ec)) return out;
    // One walk, its third level the entries: `<shard>/<key>/<manifest>`.
    std::filesystem::recursive_directory_iterator it(root, ec), end;
    for (; it != end; it.increment(ec)) {
        if (ec) break;
        if (it.depth() < 2 || !it->is_directory()) continue;
        it.disable_recursion_pending();
        Entry e;
        e.dir   = it->path();
        e.kind  = "unit";
        e.key   = e.dir.parent_path().filename().string() + "/" + e.dir.filename().string();
        e.label = std::format("unit {}", e.key);
        std::error_code fe;
        e.complete = std::filesystem::is_regular_file(e.dir / "manifest.tsv", fe);
        if (!e.complete) e.problem = "no manifest.tsv (an interrupted publication)";
        e.accessed = dir_mtime_seconds(e.complete ? e.dir / "manifest.tsv" : e.dir);
        if (auto meta = read_json(e.dir / "meta.json")) {
            if (meta->contains("toolchain") && (*meta)["toolchain"].is_string())
                e.toolchain = (*meta)["toolchain"].get<std::string>();
            if (meta->contains("project") && (*meta)["project"].is_string()
                && !(*meta)["project"].get<std::string>().empty())
                e.sourceProject = mcpp::home::from_utf8((*meta)["project"].get<std::string>());
        }
        e.compressed = holds_compressed(e.dir);
        measure(e);
        out.push_back(std::move(e));
    }
    return out;
}

std::vector<Entry> walk_collectable() {
    auto out = walk_pkg_entries();
    for (auto& e : walk_tool_entries()) out.push_back(std::move(e));
    for (auto& e : walk_variant_entries()) out.push_back(std::move(e));
    for (auto& e : walk_program_out_entries()) out.push_back(std::move(e));
    for (auto& e : walk_unit_entries()) out.push_back(std::move(e));
    for (auto& e : walk_plan_entries()) out.push_back(std::move(e));
    return out;
}

std::string format_age(std::int64_t stampSeconds) {
    if (stampSeconds == 0) return "unknown";
    auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    auto diff = now - stampSeconds;
    if (diff < 0)     return "just now";
    if (diff < 60)    return std::format("{}s ago", diff);
    if (diff < 3600)  return std::format("{}m ago", diff / 60);
    if (diff < 86400) return std::format("{}h ago", diff / 3600);
    return std::format("{}d ago", diff / 86400);
}

std::uintmax_t remove_entry(const Entry& e) {
    std::error_code ec;
    std::filesystem::remove_all(e.dir, ec);
    if (ec) return 0;
    // Drop the now-empty <pkg>@<ver> and <index> directories so `cache list`
    // does not accumulate empty shells.
    for (auto p = e.dir.parent_path();
         p != mcpp::home::cache_root() && p.has_parent_path();
         p = p.parent_path()) {
        std::error_code rmEc;
        if (!std::filesystem::remove(p, rmEc)) break;   // non-empty: stop
    }
    return e.size;
}

// Whether a payload file can be compressed without duplicating content another
// entry still reads: it is not linked to a blob at all (one name) or is linked
// to a blob no other entry holds (the blob and this file are its only links).
bool exclusive_payload(const std::filesystem::path& root, const std::filesystem::path& file) {
    std::error_code ec;
    const auto links = std::filesystem::hard_link_count(file, ec);
    if (ec) return false;
    if (links <= 1) return true;
    if (links > 2) return false;
    const auto key = mcpp::libs::blob_store::content_key(file);
    if (key.size() != 64) return false;
    const auto blob = root / "blobs" / key.substr(0, 2) / key.substr(2);
    return std::filesystem::equivalent(file, blob, ec) && !ec;
}

// Physical bytes attributed to one entry and the bytes that removing it frees
// (once orphan blobs are collected).
//
// A payload linked to a blob is one physical copy shared by every entry naming
// it: a blob with m entry links has nlink m+1 (the blob itself is one name),
// and each entry is attributed size/m of it. Removing an entry frees bytes only
// when it is the last holder of an inode: a standalone file (nlink 1) or the
// last entry of a blob (nlink 2, blob + this entry; the blob becomes an orphan
// and is collected). A shared payload with nlink > 2 frees nothing now.
struct EntryWeights {
    std::uintmax_t share = 0;      // physical bytes attributed to the entry
    std::uintmax_t release = 0;    // bytes freed when the entry is removed
};

EntryWeights entry_weights(const Entry& e) {
    EntryWeights out;
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(e.dir, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code fe;
        if (!it->is_regular_file(fe) || fe || it->path().filename() == "entry.json") continue;
        const auto size = it->file_size(fe);
        if (fe) continue;
        const auto links = std::filesystem::hard_link_count(it->path(), fe);
        const std::uintmax_t nlink = fe ? 1 : static_cast<std::uintmax_t>(links);
        const auto divisor = nlink <= 1 ? std::uintmax_t{1} : nlink - 1;
        out.share += size / divisor;
        if (nlink <= 2) out.release += size;
    }
    return out;
}

std::uintmax_t entry_release(const Entry& e) { return entry_weights(e).release; }

struct CompressEntryResult {
    bool           changed = false;
    std::size_t    files = 0;
    std::size_t    sharedFiles = 0;
    std::uintmax_t before = 0;
    std::uintmax_t after = 0;
    std::uintmax_t sharedBytes = 0;
};

// Compress the exclusive payloads of one package or unit entry. Dry-run counts
// what is eligible without reading bytes.
CompressEntryResult compress_entry(const std::filesystem::path& root, const Entry& e, bool dryRun) {
    CompressEntryResult result;
    if (e.kind != "pkg" && e.kind != "unit") return result;
    const bool hadMarker = holds_compressed(e.dir);
    bool markerWritten = hadMarker;
    for (const auto& rel : payload_names(e)) {
        const auto file = e.dir / std::filesystem::path(rel);
        std::error_code ec;
        if (!std::filesystem::is_regular_file(file, ec) || ec) continue;
        if (mcpp::libs::blob_store::is_compressed(file)) continue;
        const auto size = std::filesystem::file_size(file, ec);
        if (ec) continue;
        if (!exclusive_payload(root, file)) {
            ++result.sharedFiles;
            result.sharedBytes += size;
            continue;
        }
        if (dryRun) {
            ++result.files;
            result.before += size;
            result.changed = true;
            continue;
        }
        // The marker precedes the first replacement, so an interruption between
        // the sidecar and the removal still expands on the next read.
        if (!markerWritten) {
            std::ofstream(e.dir / std::string(mcpp::libs::blob_store::kCompressedMarker),
                          std::ios::binary | std::ios::trunc) << "\n";
            markerWritten = true;
        }
        auto compressed = mcpp::libs::blob_store::compress_file(file, 3);
        if (!compressed || !compressed->compressed) continue;
        ++result.files;
        result.before += compressed->before;
        result.after += compressed->after;
        result.changed = true;
    }
    if (result.changed && !dryRun && e.kind == "pkg") refresh_pkg_footprint(e);
    if (!result.changed && markerWritten && !hadMarker) {
        // Every candidate was incompressible; no sidecar remains.
        std::error_code rm;
        std::filesystem::remove(e.dir / std::string(mcpp::libs::blob_store::kCompressedMarker), rm);
    }
    return result;
}

struct CompressReport {
    std::size_t    entries = 0;
    std::size_t    files = 0;
    std::size_t    sharedFiles = 0;
    std::uintmax_t before = 0;
    std::uintmax_t after = 0;
    std::uintmax_t sharedBytes = 0;
};

// Compress the payloads of cold package and unit entries. Dry-run measures what
// is eligible without reading the bytes.
CompressReport compress_cold(const CacheSettings& settings, std::int64_t thresholdSeconds, bool dryRun) {
    (void)settings;
    CompressReport report;
    const auto root = mcpp::home::cache_root();
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    auto entries = walk_collectable();
    for (const auto& e : entries) {
        if (e.kind != "pkg" && e.kind != "unit") continue;
        if (!e.complete) continue;
        if (thresholdSeconds > 0 && (e.accessed == 0 || now - e.accessed <= thresholdSeconds)) continue;
        const auto result = compress_entry(root, e, dryRun);
        if (!result.changed) continue;
        ++report.entries;
        report.files += result.files;
        report.sharedFiles += result.sharedFiles;
        report.before += result.before;
        report.after += result.after;
        report.sharedBytes += result.sharedBytes;
    }
    return report;
}

struct DedupReport {
    std::size_t    files = 0;
    std::size_t    linked = 0;
    std::size_t    errors = 0;
    std::size_t    duplicates = 0;
    std::uintmax_t saved = 0;
};

// Link payload files into the content blobs. In dry-run, a file that is not
// already the same inode as an earlier file of equal content is counted as a
// duplicate. `onlyAppend` limits the pass to files not yet linked to a blob
// (the daily incremental pass over old entries).
DedupReport dedup_payloads(const std::filesystem::path& root,
                           const std::vector<Entry>& entries, bool dryRun,
                           bool onlyUnlinked = false) {
    DedupReport report;
    std::map<std::string, std::filesystem::path, std::less<>> seen;
    for (const auto& e : entries) {
        for (const auto& rel : payload_names(e)) {
            const auto p = e.dir / std::filesystem::path(rel);
            std::error_code ec;
            if (!std::filesystem::is_regular_file(p, ec) || ec) continue;
            if (onlyUnlinked) {
                const auto links = std::filesystem::hard_link_count(p, ec);
                if (!ec && links >= 2) continue;
            }
            ++report.files;
            if (dryRun) {
                const auto key = mcpp::libs::blob_store::content_key(p);
                const auto size = std::filesystem::file_size(p, ec);
                if (key.empty() || ec) continue;
                auto it = seen.find(key);
                if (it == seen.end()) {
                    seen.emplace(key, p);
                    continue;
                }
                std::error_code eqEc;
                if (!std::filesystem::equivalent(p, it->second, eqEc)) {
                    ++report.duplicates;
                    report.saved += size;
                }
                continue;
            }
            if (auto ec2 = mcpp::libs::blob_store::link_into(root, p); ec2) ++report.errors;
            else ++report.linked;
        }
    }
    return report;
}

} // namespace

std::string age_text(std::int64_t stampSeconds) { return format_age(stampSeconds); }

int cache_dir() {
    std::println("{}", mcpp::home::cache_root().string());
    auto legacy = mcpp::home::legacy_bmi_root();
    std::error_code ec;
    if (std::filesystem::exists(legacy, ec)) {
        std::println("legacy (unused, removable with `mcpp cache clean --legacy`): {}",
                     legacy.string());
    }
    return 0;
}

namespace {

void filter_and_sort(std::vector<Entry>& entries, std::string_view kind, std::string_view sort) {
    if (!kind.empty())
        std::erase_if(entries, [&](const Entry& e) { return e.kind != kind; });
    if (sort == "size") {
        std::ranges::stable_sort(entries, [](const Entry& a, const Entry& b) { return a.size > b.size; });
    } else if (sort == "used") {
        std::ranges::stable_sort(entries, [](const Entry& a, const Entry& b) { return a.accessed > b.accessed; });
    } else if (sort == "package") {
        std::ranges::stable_sort(entries, [](const Entry& a, const Entry& b) { return a.label < b.label; });
    } else if (sort == "key") {
        std::ranges::stable_sort(entries, [](const Entry& a, const Entry& b) { return a.key < b.key; });
    }
}

} // namespace

nlohmann::json cache_list_json(std::string_view sort, std::string_view kind) {
    auto entries = walk_collectable();
    for (auto& e : walk_std_entries()) entries.push_back(std::move(e));
    filter_and_sort(entries, kind, sort);
    nlohmann::json j;
    j["root"] = mcpp::home::cache_root().string();
    j["entries"] = nlohmann::json::array();
    for (const auto& e : entries) {
        j["entries"].push_back({
            {"kind",     e.kind},
            {"label",    e.label},
            {"key",      e.key},
            {"dir",      e.dir.string()},
            {"bytes",    e.size},
            {"files",    e.fileCount},
            {"accessed", e.accessed},
            {"complete", e.complete},
        });
    }
    return j;
}

int cache_list(bool asJson, std::string_view sort, std::string_view kind) {
    if (asJson) {
        // The legacy shape, from the same producer as the enveloped one --
        // two spellings of one answer, never two answers.
        mcpp::ui::document(cache_list_json(sort, kind).dump(2) + "\n");
        return 0;
    }
    auto stds = walk_std_entries();
    auto entries = walk_collectable();
    stds.insert(stds.end(), entries.begin(), entries.end());
    filter_and_sort(stds, kind, sort);

    if (stds.empty()) {
        std::println("(build cache is empty)");
        return 0;
    }
    std::println("{:<16}  {:<6}  {:>10}  {:>14}  {}",
                 "key", "kind", "size", "last used", "package");
    std::uintmax_t total = 0;
    for (auto& e : stds) {
        total += e.size;
        std::println("{:<16}  {:<6}  {:>10}  {:>14}  {}{}",
                     e.key.substr(0, 16), e.kind, human_bytes(e.size),
                     format_age(e.accessed), e.label,
                     e.complete ? "" : "  (incomplete)");
    }
    std::println("");
    std::println("{} entries, {}", stds.size(), human_bytes(total));
    return 0;
}

int cache_info(const std::string& needle) {
    auto entries = walk_pkg_entries(/*verify=*/true);
    bool found = false;
    for (auto& e : entries) {
        if (e.label.find(needle) == std::string::npos) continue;
        found = true;
        std::println("dir          = {}", e.dir.string());
        std::println("key          = {}", e.key);
        std::println("package      = {}", e.label);
        std::println("size         = {}", human_bytes(e.size));
        std::println("file count   = {}", e.fileCount);
        std::println("last used    = {}", format_age(e.accessed));
        std::println("complete     = {}{}", e.complete ? "yes" : "no",
                     e.complete ? "" : "  (" + e.problem + ")");
        if (auto j = read_json(e.dir / "entry.json"); j && j->contains("inputs")) {
            std::println("inputs       =");
            mcpp::ui::document((*j)["inputs"].dump(2) + "\n");
        }
        std::println("");
    }
    if (!found) {
        std::println("no cache entry matching '{}'", needle);
        return 1;
    }
    return 0;
}

int cache_prune(const std::string& v) {
    if (v.empty()) {
        mcpp::ui::error("`mcpp cache prune` requires --older-than <N>{s,m,h,d}");
        return 2;
    }
    auto secs = parse_duration(v);
    if (!secs) {
        mcpp::ui::error(std::format(
            "bad --older-than value '{}' (expected <N>{{s,m,h,d}})", v));
        return 2;
    }
    auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    auto cutoff = now - *secs;

    int removed = 0;
    std::uintmax_t freed = 0;
    // Every kind, std modules included: an entry unused for the age asked is
    // unused whatever it costs to build again (the post-build collection takes
    // the same set; mcpp#874).
    auto entries = walk_collectable();
    for (auto& e : walk_std_entries()) entries.push_back(std::move(e));
    for (auto& e : entries) {
        if (e.accessed != 0 && e.accessed >= cutoff) continue;
        auto n = remove_entry(e);
        if (n || !std::filesystem::exists(e.dir)) {
            ++removed;
            freed += e.size;
            mcpp::ui::status("Pruned",
                std::format("{} ({})", e.label, human_bytes(e.size)));
        }
    }
    std::println("");
    std::println("Pruned {} entries, freed {}", removed, human_bytes(freed));
    return 0;
}

// THE RUNNER'S OWN CACHE (design 2026-11-03 part 4 §16): an ok image's
// prepared copies and snapshots for this boot, and the okb members it expanded,
// which okrun keeps beside the user's runtime or cache directory
// (openkal-image 0.4, `okrun cache`). Its layout is the runner's, so the runner
// reclaims it --- what another boot prepared, and snapshots over their bound ---
// and mcpp asks the newest okrun among the host tools it built. Where it built
// none there is nothing of the runner's that mcpp put on this machine.
std::filesystem::path newest_runner() {
    auto parts = [](std::string_view v) {
        std::vector<int> out;
        for (auto part : std::views::split(v, '.')) {
            int n = 0;
            const auto [end, ec] = std::from_chars(part.data(), part.data() + part.size(), n);
            if (ec != std::errc{} || end != part.data() + part.size() || n < 0)
                return std::vector<int>{};
            out.push_back(n);
        }
        return out;
    };
    std::filesystem::path best;
    std::vector<int> bestVersion;
    std::error_code ec;
    for (auto& pkg : std::filesystem::directory_iterator(tool_root() / "mcpplibs", ec)) {
        const auto name = mcpplibs::os::fs::generic_utf8(pkg.path().filename());
        if (!name.starts_with("openkal-tools@")) continue;
        const auto version = parts(std::string_view(name).substr(14));
        if (version.empty()) continue;
        if (!best.empty() && version <= bestVersion) continue;
        std::error_code ke;
        for (auto& key : std::filesystem::directory_iterator(pkg.path(), ke)) {
            const auto programs = {key.path() / "bin" / "okrun", key.path() / "bin" / "okrun.exe"};
            const auto found = std::ranges::find_if(programs, [](const auto& candidate) {
                std::error_code fe;
                return std::filesystem::is_regular_file(candidate, fe);
            });
            if (found != programs.end()) {
                best = *found;
                bestVersion = version;
            }
        }
    }
    return best;
}

void reclaim_runner_cache() {
    const auto okrun = newest_runner();
    if (okrun.empty()) return;
    namespace proc = mcpplibs::os::process;
    proc::spawn_options o;
    o.program = okrun;
    o.args = {"cache", "gc"};
    auto r = proc::run(std::move(o));
    if (!r || !r->status.success()) {
        mcpp::diag::warning("cache", std::format("`{} cache gc` did not reclaim the runner's cache{}",
                                      mcpplibs::os::fs::generic_utf8(okrun), r ? ": " + r->err : std::string()));
        return;
    }
    std::string said = r->out.empty() ? r->err : r->out;
    while (!said.empty() && (said.back() == '\n' || said.back() == '\r')) said.pop_back();
    mcpp::ui::status("Reclaimed", said.empty() ? std::string("the ok-image runner's cache") : said);
}

int cache_gc(const std::string& maxSizeArg, const std::string& olderThanArg, bool dryRun) {
    if (maxSizeArg.empty() && olderThanArg.empty()) {
        mcpp::ui::error("`mcpp cache gc` requires --max-size <N>{MiB,GiB} "
                        "and/or --older-than <N>{s,m,h,d}");
        return 2;
    }
    std::optional<std::uintmax_t> maxSize;
    if (!maxSizeArg.empty()) {
        maxSize = parse_size(maxSizeArg);
        if (!maxSize) {
            mcpp::ui::error(std::format(
                "bad --max-size value '{}' (expected <N>{{B,KiB,MiB,GiB,TiB}})",
                maxSizeArg));
            return 2;
        }
    }
    std::optional<std::int64_t> olderThan;
    if (!olderThanArg.empty()) {
        olderThan = parse_duration(olderThanArg);
        if (!olderThan) {
            mcpp::ui::error(std::format(
                "bad --older-than value '{}' (expected <N>{{s,m,h,d}})", olderThanArg));
            return 2;
        }
    }

    // Package and tool entries for the size budget. A std BMI is shared by
    // every project on the machine and costs ~30 s to rebuild; evicting one to
    // hit a size target trades a lot of time for a little disk. By AGE a std
    // module is collected like any entry (`--older-than`; mcpp#874): one
    // unused that long is unused. `cache clean --std` remains the explicit way.
    auto entries = walk_collectable();
    auto stds = walk_std_entries();
    auto all = entries;
    all.insert(all.end(), stds.begin(), stds.end());
    const auto current = newest_generations(all);
    if (olderThan)
        for (auto& e : stds) entries.push_back(std::move(e));
    std::ranges::sort(entries, [&](const Entry& a, const Entry& b) {
        const auto ra = eviction_rank(a, current);
        const auto rb = eviction_rank(b, current);
        if (ra != rb) return ra < rb;        // incomplete, other toolchain, the rest
        return a.accessed < b.accessed;      // oldest first
    });

    int removed = 0;
    std::uintmax_t freed = 0;
    std::uintmax_t live = 0;
    for (const auto& e : entries) if (e.kind != "std") live += entry_weights(e).share;

    auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto root = mcpp::home::cache_root();

    // Under budget pressure, compress the cold entries before evicting them.
    if (!dryRun && maxSize && *maxSize > 0 && live > *maxSize) {
        std::size_t compressedEntries = 0, compressedFiles = 0;
        std::uintmax_t compressedSaved = 0;
        for (auto& e : entries) {
            if (live <= *maxSize) break;
            if (e.kind == "std" || !e.complete) continue;
            if (olderThan && e.accessed != 0 && (now - e.accessed) > *olderThan) continue;
            const auto result = compress_entry(root, e, false);
            if (!result.changed || result.before <= result.after) continue;
            const auto saved = result.before - result.after;
            live -= std::min(live, saved);
            ++compressedEntries;
            compressedFiles += result.files;
            compressedSaved += saved;
        }
        if (compressedFiles > 0)
            mcpp::ui::status("Compressed", std::format(
                "{} cache payload files in {} entries under budget pressure (saved {})",
                compressedFiles, compressedEntries, human_bytes(compressedSaved)));
    }

    for (auto& e : entries) {
        bool tooOld = olderThan && e.accessed != 0
                                && (now - e.accessed) > *olderThan;
        bool overBudget = maxSize && live > *maxSize && e.kind != "std";
        if (!tooOld && !overBudget) continue;
        const auto release = entry_release(e);
        if (!dryRun) remove_entry(e);
        ++removed;
        freed += release;
        if (e.kind != "std") live -= std::min(live, release);
        mcpp::ui::status(dryRun ? "Would collect" : "Collected",
            std::format("{} ({}, last used {})",
                        e.label, human_bytes(release), format_age(e.accessed)));
    }
    if (!dryRun) {
        const auto orphan = mcpp::libs::blob_store::collect_orphans(root);
        if (orphan > 0) {
            freed += orphan;
            mcpp::ui::status("Collected", std::format("orphan blobs ({})", human_bytes(orphan)));
        }
    }
    std::println("");
    // "package entries", not "cache": `live` only ever counted package entries,
    // because std entries are deliberately out of scope here. Reporting it as
    // the cache size would read as "the cache is now empty" while tens of MB of
    // std BMIs sit right next to it.
    std::println("{} {} entries, {} {} (package and tool entries {} {})",
                 dryRun ? "Would collect" : "Collected", removed, dryRun ? "would free" : "freed",
                 human_bytes(freed), dryRun ? "would be" : "now", human_bytes(live));
    if (!dryRun) reclaim_runner_cache();
    if (maxSize && live > *maxSize) {
        // Say it rather than silently under-delivering: a size target that
        // cannot be met without evicting std BMIs is a real outcome, and a
        // caller that thinks the budget held would be misled.
        mcpp::diag::warning("cache", std::format(
            "still {} over the {} budget: package and tool entries are exhausted. "
            "std BMIs are excluded from gc; use `mcpp cache clean --std`",
            human_bytes(live - *maxSize), human_bytes(*maxSize)));
    }
    return 0;
}

int cache_clean(bool deps, bool stds, bool tools, bool all, bool legacy) {
    if (all) { deps = true; stds = true; tools = true; }
    if (!deps && !stds && !tools && !legacy) deps = true;   // bare `clean` = dep entries

    std::error_code ec;
    if (deps) {
        auto n = dir_size(pkg_root());
        std::filesystem::remove_all(pkg_root(), ec);
        std::println("Cleaned package entries ({})", human_bytes(n));
    }
    if (stds) {
        auto n = dir_size(std_root());
        std::filesystem::remove_all(std_root(), ec);
        std::println("Cleaned std module entries ({})", human_bytes(n));
    }
    if (tools) {
        auto n = dir_size(tool_root());
        std::filesystem::remove_all(tool_root(), ec);
        std::println("Cleaned host tool entries ({})", human_bytes(n));
    }
    if (all) {
        // `--all` is every kind `cache list` shows. The three roots above are
        // gone; what is left are the kinds no flag names: patched variants, the
        // outputs of build programs, the units and the work directories of
        // plans (mcpp#969). Before, `--all` left them and stated nothing.
        std::uintmax_t n = 0;
        for (const auto& e : walk_collectable()) n += remove_entry(e);
        std::println("Cleaned the entries of every other kind ({})", human_bytes(n));
    }
    // Blobs are shared between kinds: only a blob no remaining entry links to
    // goes away, and `--all` removes the store itself.
    const auto root = mcpp::home::cache_root();
    if (all) {
        std::uintmax_t n = dir_size(root / "blobs");
        std::filesystem::remove_all(root / "blobs", ec);
        std::filesystem::remove_all(root / "tmp", ec);
        if (n > 0) std::println("Cleaned content blobs ({})", human_bytes(n));
    } else {
        const auto n = mcpp::libs::blob_store::collect_orphans(root);
        if (n > 0) std::println("Cleaned orphan blobs ({})", human_bytes(n));
    }
    if (legacy) {
        auto legacyRoot = mcpp::home::legacy_bmi_root();
        if (std::filesystem::exists(legacyRoot, ec)) {
            auto n = dir_size(legacyRoot);
            std::filesystem::remove_all(legacyRoot, ec);
            std::println("Removed pre-v1 cache {} ({})", legacyRoot.string(),
                         human_bytes(n));
        } else {
            std::println("No pre-v1 cache at {}", legacyRoot.string());
        }
    }
    return 0;
}

void collect_unused_entries() {
    const auto settingsMaybe = cache_settings();
    if (!settingsMaybe) return;   // the build's config load already refused it
    const auto& settings = *settingsMaybe;
    if (settings.limit == mcpp::libs::cache_size::Kind::Disabled) return;
    const auto days = settings.unusedDays;
    std::error_code ec;
    const auto stamp = mcpp::home::cache_root() / ".collected";
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    if (std::filesystem::exists(stamp, ec) && now - dir_mtime_seconds(stamp) < 86400) return;
    std::filesystem::create_directories(stamp.parent_path(), ec);
    std::ofstream(stamp, std::ios::trunc) << now << '\n';
    const auto cutoff = now - days * 86400;

    auto all = walk_collectable();
    for (auto& e : walk_std_entries()) all.push_back(std::move(e));
    const auto current = newest_generations(all);
    const auto root = mcpp::home::cache_root();
    std::uintmax_t orphanFreed = mcpp::libs::blob_store::collect_orphans(root);

    // 1. Entries unused for `unused_days`, and unit entries of a project tree
    // that is gone (once unused for a day, so a shared home or a temporary
    // unavailability does not delete a tree another machine still builds).
    std::vector<Entry> kept;
    kept.reserve(all.size());
    std::size_t ageRemoved = 0, deadRemoved = 0;
    std::uintmax_t ageFreed = 0, deadFreed = 0;
    for (auto& e : all) {
        const bool ageDue = days > 0 && e.accessed != 0 && e.accessed < cutoff;
        bool deadDue = false;
        if (!ageDue && e.kind == "unit" && !e.sourceProject.empty()
            && e.accessed != 0 && now - e.accessed >= 86400) {
            std::error_code pec;
            deadDue = !std::filesystem::exists(e.sourceProject, pec) && !pec;
        }
        if (ageDue || deadDue) {
            const auto release = entry_release(e);
            remove_entry(e);
            if (deadDue && !ageDue) { ++deadRemoved; deadFreed += release; }
            else { ++ageRemoved; ageFreed += release; }
            continue;
        }
        kept.push_back(std::move(e));
    }
    if (ageRemoved)
        mcpp::ui::status("Collected", std::format(
            "{} cache entr{} unused for {} days ({}; [cache] unused_days in config.toml)",
            ageRemoved, ageRemoved == 1 ? "y" : "ies", days, human_bytes(ageFreed)));
    if (deadRemoved)
        mcpp::ui::status("Collected", std::format(
            "{} cache entr{} of removed project trees ({}; unused for a day)",
            deadRemoved, deadRemoved == 1 ? "y" : "ies", human_bytes(deadFreed)));

    // 2. Old entries written before content blobs existed are linked in
    // incrementally: only files with no second link are examined, so after the
    // first pass the daily check is a stat per file.
    {
        const auto beforeSaved = mcpp::libs::blob_store::stats(root).saved;
        const auto dedup = dedup_payloads(root, kept, false, true);
        if (dedup.linked > 0) {
            const auto afterSaved = mcpp::libs::blob_store::stats(root).saved;
            mcpp::ui::status("Linked", std::format(
                "{} cache payload files into content blobs ({} saved)", dedup.linked,
                human_bytes(afterSaved >= beforeSaved ? afterSaved - beforeSaved : 0)));
        }
    }

    // 3. A physical size budget, with hysteresis: collect when the package and
    // other non-std entries pass `high_watermark * max_size`, and stop at
    // `low_watermark * max_size`. Std BMIs stay out of the budget, as in `gc`.
    // Shared blobs count once across the entries that name them; bytes freed
    // are those that removing an entry really releases.
    if (settings.limit == mcpp::libs::cache_size::Kind::Limited) {
        std::uintmax_t live = 0;
        for (const auto& e : kept) if (e.kind != "std") live += entry_weights(e).share;
        if (static_cast<double>(live) > static_cast<double>(settings.maxSize) * settings.highWatermark) {
            const auto target = static_cast<std::uintmax_t>(
                static_cast<double>(settings.maxSize) * settings.lowWatermark);
            std::vector<Entry*> candidates;
            for (auto& e : kept)
                if (e.kind != "std" && !current_generation(e, current)) candidates.push_back(&e);
            std::ranges::sort(candidates, [&](const Entry* a, const Entry* b) {
                const auto ra = eviction_rank(*a, current);
                const auto rb = eviction_rank(*b, current);
                if (ra != rb) return ra < rb;
                return a->accessed < b->accessed;
            });
            // Under budget pressure, compress the entries that would otherwise
            // be evicted before evicting any of them.
            std::size_t compressedEntries = 0, compressedFiles = 0;
            std::uintmax_t compressedSaved = 0;
            for (auto* e : candidates) {
                if (live <= target) break;
                if (!e->complete) continue;
                const auto result = compress_entry(root, *e, false);
                if (!result.changed || result.before <= result.after) continue;
                const auto saved = result.before - result.after;
                live -= std::min(live, saved);
                ++compressedEntries;
                compressedFiles += result.files;
                compressedSaved += saved;
            }
            if (compressedFiles > 0)
                mcpp::ui::status("Compressed", std::format(
                    "{} cache payload files in {} entries under budget pressure (saved {})",
                    compressedFiles, compressedEntries, human_bytes(compressedSaved)));
            std::size_t budgetRemoved = 0;
            std::uintmax_t budgetFreed = 0;
            for (auto* e : candidates) {
                if (live <= target) break;
                const auto release = entry_release(*e);
                remove_entry(*e);
                ++budgetRemoved;
                budgetFreed += release;
                live -= std::min(live, release);
            }
            if (budgetRemoved)
                mcpp::ui::status("Collected", std::format(
                    "{} cache entr{} to stay under the {} budget ({}; [cache] max_size)",
                    budgetRemoved, budgetRemoved == 1 ? "y" : "ies",
                    human_bytes(settings.maxSize), human_bytes(budgetFreed)));
            if (static_cast<double>(live) > static_cast<double>(settings.maxSize) * settings.highWatermark)
                mcpp::diag::warning("cache", std::format(
                    "the build cache still holds {} of non-std entries against a {} budget: "
                    "the remaining entries belong to the current toolchain generation",
                    human_bytes(live), human_bytes(settings.maxSize)),
                    "raise [cache] max_size, remove old toolchains or run `mcpp cache clean`");
        }
    }
    if (settings.compress) {
        const auto report = compress_cold(settings, settings.compressAfterDays * 86400, false);
        if (report.files > 0)
            mcpp::ui::status("Compressed", std::format(
                "{} cache payload files older than {} days ({} -> {}, saved {})",
                report.files, settings.compressAfterDays,
                human_bytes(report.before), human_bytes(report.after),
                human_bytes(report.before >= report.after ? report.before - report.after : 0)));
    }
    orphanFreed += mcpp::libs::blob_store::collect_orphans(root);
    if (orphanFreed > 0)
        mcpp::ui::status("Collected", std::format("orphan blobs ({})", human_bytes(orphanFreed)));
}

int cache_verify() {
    auto entries = walk_pkg_entries(/*verify=*/true);
    for (auto& e : walk_tool_entries()) entries.push_back(std::move(e));
    for (auto& e : walk_variant_entries()) entries.push_back(std::move(e));
    for (auto& e : walk_program_out_entries()) entries.push_back(std::move(e));
    for (auto& e : walk_unit_entries()) entries.push_back(std::move(e));
    for (auto& e : walk_plan_entries()) entries.push_back(std::move(e));
    auto stds    = walk_std_entries();
    int bad = 0;
    for (auto* set : {&entries, &stds}) {
        for (auto& e : *set) {
            if (e.complete) continue;
            ++bad;
            mcpp::ui::error(std::format("{}  [{}]  {}",
                                        e.label, e.key, e.problem));
            std::println("       {}", e.dir.string());
        }
    }
    auto total = entries.size() + stds.size();
    if (bad == 0) {
        std::println("{} entries verified, all complete", total);
        return 0;
    }
    std::println("");
    std::println("{} of {} entries are incomplete. They are treated as misses "
                 "and rebuilt; `mcpp cache gc --older-than 0s` or "
                 "`mcpp cache clean` reclaims them.", bad, total);
    return 1;
}

std::expected<nlohmann::json, std::string> cache_stats_json(int top) {
    const auto settingsMaybe = cache_settings();
    if (!settingsMaybe) return std::unexpected(settingsMaybe.error());
    const auto& settings = *settingsMaybe;
    auto entries = walk_collectable();
    for (auto& e : walk_std_entries()) entries.push_back(std::move(e));
    const auto root = mcpp::home::cache_root();
    const auto blob = mcpp::libs::blob_store::stats(root);
    const auto current = newest_generations(entries);

    std::uintmax_t logical = 0;
    struct KindTotal { std::uintmax_t entries = 0, bytes = 0, files = 0; };
    std::map<std::string, KindTotal, std::less<>> kinds;
    struct GenerationTotal { std::uintmax_t entries = 0, bytes = 0; };
    std::map<std::pair<std::string, std::string>, GenerationTotal> generations;
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto cutoff = settings.unusedDays > 0 ? now - settings.unusedDays * 86400 : 0;
    constexpr std::uintmax_t kLargeEntry = 256ull * 1024 * 1024;
    std::uintmax_t incompleteBytes = 0, expiredBytes = 0, largeBytes = 0;
    std::size_t incompleteCount = 0, expiredCount = 0, largeCount = 0, compressedCount = 0;
    std::vector<const Entry*> largest;
    for (const auto& e : entries) {
        largest.push_back(&e);
        logical += e.size;
        auto& k = kinds[e.kind];
        ++k.entries;
        k.bytes += e.size;
        k.files += e.fileCount;
        if (!e.toolchain.empty()) {
            auto& g = generations[{e.kind, e.toolchain}];
            ++g.entries;
            g.bytes += e.size;
        }
        if (e.compressed) ++compressedCount;
        if (!e.complete) { ++incompleteCount; incompleteBytes += e.size; }
        if (cutoff > 0 && e.accessed != 0 && e.accessed < cutoff) {
            ++expiredCount;
            expiredBytes += e.size;
        }
        if (e.size >= kLargeEntry) {
            ++largeCount;
            largeBytes += e.size;
        }
    }
    std::ranges::sort(largest, [](const Entry* a, const Entry* b) { return a->size > b->size; });

    const char* mode = settings.limit == mcpp::libs::cache_size::Kind::Limited ? "limited"
                     : settings.limit == mcpp::libs::cache_size::Kind::Unlimited ? "unlimited"
                                                                                 : "disabled";
    nlohmann::json j;
    j["root"] = root.string();
    j["settings"] = {
        {"max_size_mode", mode},
        {"max_size", settings.limit == mcpp::libs::cache_size::Kind::Limited
                         ? nlohmann::json(settings.maxSize) : nlohmann::json(nullptr)},
        {"high_watermark", settings.highWatermark},
        {"low_watermark", settings.lowWatermark},
        {"unused_days", settings.unusedDays},
        {"compress", settings.compress},
        {"compress_after_days", settings.compressAfterDays},
    };
    j["logical_bytes"] = logical;
    j["compressed_entries"] = compressedCount;
    j["dedup_saved_bytes"] = blob.saved;
    j["physical_bytes"] = logical >= blob.saved ? logical - blob.saved + blob.orphanBytes
                                                 : logical + blob.orphanBytes;
    j["blobs"] = {
        {"count", blob.blobs},
        {"bytes", blob.bytes},
        {"orphan_bytes", blob.orphanBytes},
    };
    j["kinds"] = nlohmann::json::array();
    std::vector<std::pair<std::string, KindTotal>> sortedKinds(kinds.begin(), kinds.end());
    std::ranges::sort(sortedKinds, [](const auto& a, const auto& b) { return a.second.bytes > b.second.bytes; });
    for (const auto& [kind, t] : sortedKinds)
        j["kinds"].push_back({
            {"kind", kind}, {"entries", t.entries}, {"bytes", t.bytes}, {"files", t.files},
        });
    j["toolchains"] = nlohmann::json::array();
    for (const auto& [key, g] : generations) {
        const auto& [kind, toolchain] = key;
        const auto cur = current.find(kind);
        j["toolchains"].push_back({
            {"kind", kind},
            {"toolchain", toolchain},
            {"entries", g.entries},
            {"bytes", g.bytes},
            {"current", cur != current.end() && cur->second == toolchain},
        });
    }
    j["reclaimable"] = {
        {"incomplete_entries", incompleteCount},
        {"incomplete_bytes", incompleteBytes},
        {"expired_entries", expiredCount},
        {"expired_bytes", expiredBytes},
        {"orphan_blob_bytes", blob.orphanBytes},
        {"large_entry_threshold_bytes", kLargeEntry},
        {"large_entries", largeCount},
        {"large_bytes", largeBytes},
        {"largest", nlohmann::json::array()},
    };
    const auto limit = top < 0 ? std::size_t{0} : static_cast<std::size_t>(top);
    for (std::size_t i = 0; i < largest.size() && i < limit; ++i) {
        const auto& e = *largest[i];
        j["reclaimable"]["largest"].push_back({
            {"kind", e.kind}, {"label", e.label}, {"key", e.key},
            {"bytes", e.size}, {"toolchain", e.toolchain},
        });
    }
    return j;
}

int cache_stats(bool asJson, int top) {
    auto stats = cache_stats_json(top);
    if (!stats) {
        mcpp::ui::error(stats.error());
        return 1;
    }
    auto j = std::move(*stats);
    if (asJson) {
        mcpp::ui::document(j.dump(2) + "\n");
        return 0;
    }
    const auto& s = j["settings"];
    const auto maxText = s["max_size_mode"] == "limited"
        ? human_bytes(s["max_size"].get<std::uintmax_t>())
        : s["max_size_mode"] == "unlimited" ? std::string("Infinity (unlimited)")
                                            : std::string("None (cache disabled)");
    std::uintmax_t entryCount = 0;
    for (const auto& k : j["kinds"]) entryCount += k["entries"].get<std::uintmax_t>();
    std::println("root        {}", j["root"].get<std::string>());
    std::println("logical     {} in {} entries", human_bytes(j["logical_bytes"].get<std::uintmax_t>()), entryCount);
    std::println("physical    {} (deduplication saves {}, orphan blobs {})",
                 human_bytes(j["physical_bytes"].get<std::uintmax_t>()),
                 human_bytes(j["dedup_saved_bytes"].get<std::uintmax_t>()),
                 human_bytes(j["reclaimable"]["orphan_blob_bytes"].get<std::uintmax_t>()));
    if (s["max_size_mode"] == "limited")
        std::println("budget      max_size {}, collect above {}%, down to {}%; unused_days = {}",
                     maxText,
                     static_cast<int>(std::lround(s["high_watermark"].get<double>() * 100)),
                     static_cast<int>(std::lround(s["low_watermark"].get<double>() * 100)),
                     s["unused_days"].get<std::int64_t>());
    else
        std::println("budget      max_size {}; unused_days = {}",
                     maxText, s["unused_days"].get<std::int64_t>());
    std::println("compression {}{}{}; {} compressed entries",
                 s["compress"].get<bool>() ? "on" : "off",
                 s["compress"].get<bool>() ? " after " : "",
                 s["compress"].get<bool>()
                     ? std::format("{} days", s["compress_after_days"].get<std::int64_t>())
                     : std::string{},
                 j["compressed_entries"].get<std::uintmax_t>());
    std::println("");
    std::println("{:<16} {:>8} {:>10} {:>8}", "kind", "entries", "size", "files");
    for (const auto& k : j["kinds"])
        std::println("{:<16} {:>8} {:>10} {:>8}", k["kind"].get<std::string>(),
                     k["entries"].get<std::uintmax_t>(), human_bytes(k["bytes"].get<std::uintmax_t>()),
                     k["files"].get<std::uintmax_t>());
    if (!j["toolchains"].empty()) {
        std::println("");
        std::println("{:<10} {:<18} {:>8} {:>10}  {}", "kind", "toolchain", "entries", "size", "current");
        for (const auto& g : j["toolchains"])
            std::println("{:<10} {:<18} {:>8} {:>10}  {}", g["kind"].get<std::string>(),
                         g["toolchain"].get<std::string>().substr(0, 16),
                         g["entries"].get<std::uintmax_t>(), human_bytes(g["bytes"].get<std::uintmax_t>()),
                         g["current"].get<bool>() ? "yes" : "");
    }
    const auto& r = j["reclaimable"];
    std::println("");
    std::println("reclaimable: {} incomplete ({}), {} expired ({}), {} large entries >= {} ({})",
                 r["incomplete_entries"].get<std::uintmax_t>(), human_bytes(r["incomplete_bytes"].get<std::uintmax_t>()),
                 r["expired_entries"].get<std::uintmax_t>(), human_bytes(r["expired_bytes"].get<std::uintmax_t>()),
                 r["large_entries"].get<std::uintmax_t>(),
                 human_bytes(r["large_entry_threshold_bytes"].get<std::uintmax_t>()),
                 human_bytes(r["large_bytes"].get<std::uintmax_t>()));
    if (!r["largest"].empty()) {
        std::println("");
        std::println("largest entries:");
        for (const auto& e : r["largest"])
            std::println("  {:>10}  {:<8} {}", human_bytes(e["bytes"].get<std::uintmax_t>()),
                         e["kind"].get<std::string>(), e["label"].get<std::string>());
    }
    return 0;
}

int cache_explain(const std::string& needle) {
    auto entries = walk_collectable();
    for (auto& e : walk_std_entries()) entries.push_back(std::move(e));
    const Entry* found = nullptr;
    for (const auto& e : entries)
        if (e.key == needle || e.key.starts_with(needle) || e.label.find(needle) != std::string::npos) {
            found = &e;
            break;
        }
    if (!found) {
        mcpp::ui::error(std::format("no cache entry matching '{}'", needle));
        return 1;
    }
    const auto& e = *found;
    std::println("dir          = {}", e.dir.string());
    std::println("kind         = {}", e.kind);
    std::println("key          = {}", e.key);
    std::println("label        = {}", e.label);
    std::println("size         = {} in {} files", human_bytes(e.size), e.fileCount);
    std::println("last used    = {}", format_age(e.accessed));
    std::println("complete     = {}{}", e.complete ? "yes" : "no",
                 e.complete ? "" : "  (" + e.problem + ")");
    std::println("toolchain    = {}", e.toolchain.empty() ? "(unknown)" : e.toolchain);
    if (e.kind == "pkg") {
        if (auto j = read_json(e.dir / "entry.json")) {
            if (j->contains("inputs")) {
                std::println("inputs       =");
                mcpp::ui::document((*j)["inputs"].dump(2) + "\n");
            }
            if (j->contains("imports") && !(*j)["imports"].empty()) {
                std::println("imports      =");
                mcpp::ui::document((*j)["imports"].dump(2) + "\n");
            }
        }
    } else if (e.kind == "std") {
        if (auto j = read_json(e.dir / "std-module.json")) {
            std::println("compiler     = {} {}",
                         j->value("compiler", std::string{"?"}),
                         j->value("compiler_version", std::string{"?"}));
            std::println("standard     = {}", j->value("cpp_standard", std::string{"?"}));
        }
    } else if (e.kind == "unit") {
        std::ifstream in(e.dir / "manifest.tsv");
        std::size_t reads = 0;
        for (std::string line; std::getline(in, line);) if (!line.empty()) ++reads;
        std::println("reads        = {} files", reads);
    }
    return 0;
}

int cache_dedup(bool dryRun) {
    const auto root = mcpp::home::cache_root();
    auto entries = walk_collectable();
    for (auto& e : walk_std_entries()) entries.push_back(std::move(e));
    const auto before = mcpp::libs::blob_store::stats(root).saved;
    const auto report = dedup_payloads(root, entries, dryRun);
    if (dryRun) {
        std::println("Would deduplicate {} payload files: {} duplicate files would share content ({})",
                     report.files, report.duplicates, human_bytes(report.saved));
    } else {
        const auto after = mcpp::libs::blob_store::stats(root).saved;
        std::println("Deduplicated {} payload files ({} linked, {} failed); dedup saved {} more",
                     report.files, report.linked, report.errors,
                     human_bytes(after >= before ? after - before : 0));
    }
    return 0;
}

int cache_compress(const std::string& olderThanArg, bool dryRun) {
    const auto settingsMaybe = cache_settings();
    if (!settingsMaybe) {
        mcpp::ui::error(settingsMaybe.error());
        return 1;
    }
    const auto& settings = *settingsMaybe;
    std::int64_t threshold = settings.compressAfterDays * 86400;
    if (!olderThanArg.empty()) {
        const auto parsed = parse_duration(olderThanArg);
        if (!parsed) {
            mcpp::ui::error(std::format(
                "bad --older-than value '{}' (expected <N>{{s,m,h,d}})", olderThanArg));
            return 2;
        }
        threshold = *parsed;
    }
    const auto report = compress_cold(settings, threshold, dryRun);
    if (dryRun) {
        std::println("Would compress {} payload files in {} cache entries ({}); skipped {} shared files ({})",
                     report.files, report.entries, human_bytes(report.before),
                     report.sharedFiles, human_bytes(report.sharedBytes));
        return 0;
    }
    const auto orphan = mcpp::libs::blob_store::collect_orphans(mcpp::home::cache_root());
    std::println("Compressed {} payload files in {} cache entries: {} -> {} (saved {}); skipped {} shared files ({}; {} orphan blob bytes released)",
                 report.files, report.entries, human_bytes(report.before), human_bytes(report.after),
                 human_bytes(report.before >= report.after ? report.before - report.after : 0),
                 report.sharedFiles, human_bytes(report.sharedBytes), human_bytes(orphan));
    return 0;
}

} // namespace mcpp::bmi_cache

