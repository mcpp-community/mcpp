// mcpp.bmi_cache.maintenance — inspection and pruning of the global build
// cache, plus the shared fs-size/byte-formatting helpers they are built on.
//
// Layout walked here (see bmi_cache.cppm):
//   $MCPP_HOME/build-cache/v1/pkg/<index>/<pkg>@<ver>/<key16>/entry.json
//   $MCPP_HOME/build-cache/v1/std/<identity>/std-module.json
//   $MCPP_HOME/build-cache/v1/tool/<index>/<pkg>@<ver>/<key>/entry.json
//     (a host tool, mcpp.build.tool_store; last use = the record's time)
//   $MCPP_HOME/build-cache/v1/unit/<shard>/<key>/<manifest>/manifest.tsv
//     (a compile's outputs, mcpp.build.unit_cache; last use = the record's time)
//   $MCPP_HOME/build-cache/v1/blob/<shard>/<hash>-<size>
//     (the bytes the entries above share, mcpp.build.cache_blobs; not an entry)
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

// The limits of `[cache]` in config.toml, `unused_days` and `max_size` ("50GiB",
// or bytes); 0 is no limit. A size it cannot read is reported and the default holds.
export struct Limits {
    std::int64_t   unusedDays = 30;
    std::uintmax_t maxSize    = std::uintmax_t{50} << 30;
};
export Limits limits();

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
export nlohmann::json cache_list_json();

export int cache_list(bool asJson);

// `mcpp cache info <name or key>`: the entries of any kind it names, each with
// what it was keyed by, what it shares, and what will collect it.
export int cache_info(const std::string& needle);

// `mcpp cache stats`: what the cache holds, what that occupies, and its limits.
export nlohmann::json cache_stats_json();
export int cache_stats();

// `mcpp cache prune --older-than <N>{s,m,h,d}` — kept as the age-only form.
export int cache_prune(const std::string& v);

// `mcpp cache gc [--max-size N] [--older-than N]` — by last use, the oldest
// first. With neither, the limits of config.toml, now and to the end.
export int cache_gc(const std::string& maxSizeArg, const std::string& olderThanArg, bool dryRun = false);

// `mcpp cache clean [--deps] [--std] [--all] [--legacy]`.
export int cache_clean(bool deps, bool stds, bool tools, bool all, bool legacy);

// COLLECTION AFTER A BUILD, at most every three hours (mcpp#874, mcpp#1153), by the two
// limits of `[cache]` in config.toml:
//
//   * `unused_days` (30; 0: none): an entry of any kind not used for so long
//     goes, std modules included, each of which a hit marks used -- what
//     `cache prune --older-than <N>d` removes;
//   * `max_size` (50 GiB; 0: none): while the cache occupies more, the entry
//     used least recently goes. An entry of the last three hours stays, since a
//     build that goes on may stage it, and so does a std module, which every
//     project of the machine reads.
//
// THREE HOURS, NOT A DAY. A limit that spares what a day used holds nothing on
// a machine that writes more than the limit in a day: 132 GiB were measured
// where 50 are the limit, 104 of them unused for three hours and all used
// within the day (2026-12-29).
//
// What a cache occupies counts each content once (mcpp.build.cache_blobs). The
// entries from before contents were shared are shared here, two seconds each time.
export void collect_unused_entries();

// `mcpp cache verify` — entry.json against the disk, for every entry.
export int cache_verify();

} // namespace mcpp::bmi_cache

module :private;

import mcpp.build.cache_blobs;
import mcpp.home;
import mcpp.home.files;   // mark_used
import mcpp.libs.entry_sizes;
import mcpp.libs.path_identity;
import mcpp.libs.toml;
import mcpp.ui;
import mcpplibs.cliui;
import mcpp.diag;
import mcpplibs.os.fs;
import mcpplibs.os.process;

namespace mcpp::bmi_cache {

using namespace mcpplibs::cliui;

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
    std::string           kind;        // "pkg" | "std" | "tool"
    std::string           label;       // "<index>/<pkg>@<ver>" | "std"
    std::string           key;
    std::uintmax_t        size = 0;
    std::int64_t          accessed = 0; // seconds since epoch; 0 = unknown
    std::size_t           fileCount = 0;
    bool                  complete = true;
    std::string           problem;
};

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
    const auto damaged = mcpp::libs::entry_sizes::damaged(e.dir, files);
    if (damaged.empty()) return;
    std::error_code ec;
    e.complete = false;
    e.problem = std::format("{} {}", std::filesystem::exists(e.dir / damaged.front(), ec) ? "cut short:" : "missing",
                            damaged.front());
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
                auto j = read_json(e.dir / "entry.json");
                if (!j) {
                    e.complete = false;
                    e.problem  = "no readable entry.json";
                } else {
                    e.accessed = stamp_of(*j, "accessed");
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

// WHAT ENTRIES OCCUPY, each content counted once however many entries name it.
// A file the entry shares with a project's `target/` is the cache's all the same.
class Census {
public:
    void add(const Entry& e) {
        for (auto const& f : files_of(e)) {
            auto& held = files_[f.id];
            if (held.names++ == 0) occupied_ += f.size;
            held.size = f.size;
        }
    }
    // The bytes that go with `e`: those of the files no other entry names.
    std::uintmax_t release(const Entry& e) {
        std::uintmax_t freed = 0;
        for (auto const& f : files_of(e)) {
            const auto held = files_.find(f.id);
            if (held == files_.end() || --held->second.names != 0) continue;
            freed += held->second.size;
            files_.erase(held);
        }
        occupied_ -= freed;
        return freed;
    }
    // The bytes of `e` that other entries name too.
    std::uintmax_t shared(const Entry& e) const {
        std::uintmax_t n = 0;
        for (auto const& f : files_of(e))
            if (const auto held = files_.find(f.id); held != files_.end() && held->second.names > 1) n += f.size;
        return n;
    }
    std::uintmax_t occupied() const { return occupied_; }

private:
    struct File { mcpp::libs::path_identity::Object id; std::uintmax_t size = 0; };
    struct Held { std::uintmax_t size = 0; std::size_t names = 0; };
    static std::vector<File> files_of(const Entry& e) {
        std::vector<File> out;
        std::error_code ec;
        for (auto it = std::filesystem::recursive_directory_iterator(e.dir, ec);
             !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            std::error_code fe;
            if (!it->is_regular_file(fe) || fe) continue;
            if (const auto id = mcpp::libs::path_identity::object(it->path()))
                out.push_back({*id, it->file_size(fe)});
        }
        return out;
    }
    std::map<mcpp::libs::path_identity::Object, Held> files_;
    std::uintmax_t occupied_ = 0;
};

std::int64_t now_seconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

constexpr std::int64_t kDay = 86400;
// How often a build collects, and how long an entry's last use spares it.
constexpr std::int64_t kCollection = 3 * 3600;

} // namespace

Limits limits() {
    Limits out;
    std::error_code ec;
    const auto config = mcpp::home::root() / "config.toml";
    if (!std::filesystem::exists(config, ec)) return out;
    const auto doc = mcpp::libs::toml::parse_file(config, {.duplicates = mcpp::libs::toml::Duplicates::last});
    if (!doc) return out;
    out.unusedDays = std::max<std::int64_t>(doc->get_int("cache.unused_days").value_or(out.unusedDays), 0);
    std::optional<std::string> stated = doc->get_string("cache.max_size");
    if (const auto n = doc->get_int("cache.max_size"); n && *n >= 0) stated = std::to_string(*n);
    if (!stated) return out;
    if (const auto n = parse_size(*stated)) out.maxSize = *n;
    else
        mcpp::diag::degraded("cache", std::format("config.toml: [cache] max_size = \"{}\" is no size (\"50GiB\"; 0 for none)", *stated),
                             std::format("the cache is held to {}", human_bytes(out.maxSize)));
    return out;
}

namespace {

// The entries used least recently go until `census` occupies no more than `most`,
// each told to `gone`; std modules and entries used after `spared` stay.
void collect_by_size(std::vector<Entry>& entries, Census& census, std::uintmax_t most, std::int64_t spared,
                     bool dryRun, const std::function<void(const Entry&, std::uintmax_t freed)>& gone) {
    std::ranges::sort(entries, {}, &Entry::accessed);
    for (auto const& e : entries) {
        if (census.occupied() <= most) return;
        if (e.kind == "std" || e.accessed > spared) continue;
        const auto freed = census.release(e);
        if (!dryRun) remove_entry(e);
        gone(e, freed);
    }
}

std::vector<Entry> walk_all() {
    auto out = walk_collectable();
    for (auto& e : walk_std_entries()) out.push_back(std::move(e));
    return out;
}

// Whether the payloads of a kind are shared by content.
bool shares(const Entry& e) { return e.kind == "pkg" || e.kind == "unit" || e.kind == "std"; }

// The payloads of `entries` that have no blob yet; false when `until` came first.
bool share_payloads(const std::vector<Entry>& entries, std::chrono::steady_clock::time_point until) {
    for (auto const& e : entries)
        if (shares(e) && e.complete && !mcpp::build::cache_blobs::share_tree(mcpp::home::cache_root(), e.dir, until))
            return false;
    return true;
}

} // namespace

std::string age_text(std::int64_t stampSeconds) { return format_age(stampSeconds); }

int cache_dir() {
    mcpp::ui::document(mcpp::home::cache_root().string() + "\n");
    auto legacy = mcpp::home::legacy_bmi_root();
    std::error_code ec;
    if (std::filesystem::exists(legacy, ec)) {
        mcpp::diag::note("cache", std::format("{} is of an earlier mcpp and unused\n  help: `mcpp cache clean --legacy` removes it",
                                             legacy.string()));
    }
    return 0;
}

nlohmann::json cache_list_json() {
    auto entries = walk_collectable();
    auto stds    = walk_std_entries();
    nlohmann::json j;
    j["root"] = mcpp::home::cache_root().string();
    j["entries"] = nlohmann::json::array();
    for (auto* set : {&entries, &stds}) {
        for (auto const& e : *set) {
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
    }
    return j;
}

int cache_list(bool asJson) {
    if (asJson) {
        // The legacy shape, from the same producer as the enveloped one --
        // two spellings of one answer, never two answers.
        mcpp::ui::document(cache_list_json().dump(2) + "\n");
        return 0;
    }
    auto entries = walk_collectable();
    auto stds    = walk_std_entries();

    if (entries.empty() && stds.empty()) {
        mcpp::ui::concluded("The build cache is empty");
        return 0;
    }
    Rows table{.columns = {{}, {.rank = 2}, {.right = true}, {.right = true, .rank = 1}, {Overflow::Wrap}},
               .header = {"key", "kind", "size", "last used", "package"}};
    std::uintmax_t total = 0;
    for (auto* set : {&stds, &entries}) {
        for (auto& e : *set) {
            total += e.size;
            Text package{{e.label}};
            if (!e.complete) package.push_back({"  incomplete", Role::Warn});
            table.rows.push_back({.cells = {{{e.key.substr(0, 16), Role::Muted, false, true}}, {{e.kind}}, {{human_bytes(e.size)}},
                                            {{format_age(e.accessed)}}, std::move(package)}});
        }
    }
    show(table, screen::Kind::Rows);
    show(Result{.text = {{std::format("{} entries, {}", entries.size() + stds.size(), human_bytes(total)), Role::Muted}}},
         screen::Kind::Total);
    return 0;
}

int cache_info(const std::string& needle) {
    auto entries = walk_pkg_entries(/*verify=*/true);
    for (auto& e : walk_all())
        if (e.kind != "pkg") entries.push_back(std::move(e));
    const auto named = [&](const Entry& e) { return e.key.starts_with(needle) || e.label.contains(needle); };
    if (std::ranges::none_of(entries, named)) {
        mcpp::ui::error(std::format("no cache entry matches '{}'\n  help: `mcpp cache list` lists them", needle));
        return 1;
    }
    const auto limit = limits();
    Census census;
    for (auto const& e : entries)
        if (shares(e)) census.add(e);
    for (auto const& e : entries | std::views::filter(named)) {
        const auto field = [](std::string label, std::string value) { return Field{.label = std::move(label), .value = {{std::move(value)}}}; };
        std::vector<Field> what{field("package", e.label), field("kind", e.kind), field("key", e.key),
                                field("directory", mcpplibs::os::fs::generic_utf8(e.dir))};
        std::vector<Field> state{field("size", human_bytes(e.size)), field("files", std::to_string(e.fileCount))};
        if (const auto n = shares(e) ? census.shared(e) : 0)
            state.front().remark = {{std::format("{} shared with other entries of the same bytes", human_bytes(n)), Role::Muted}};
        std::string when = limit.unusedDays ? std::format("once unused for {} days", limit.unusedDays) : "";
        if (limit.maxSize && e.kind != "std")
            when += std::format("{}as the least recently used over {}", when.empty() ? "" : ", or ", human_bytes(limit.maxSize));
        state.push_back(field("last used", format_age(e.accessed)));
        state.push_back(field("collected", when.empty() ? "never ([cache] states no limit)" : when));
        state.push_back(field("complete", e.complete ? "yes" : "no"));
        if (!e.complete) {
            state.back().mark = Mark::Warn;
            state.back().remark = {{e.problem, Role::Muted}};
        }
        show(Fields{.groups = {std::move(what), std::move(state)}}, screen::Kind::Fields);
        const auto j = read_json(e.dir / (e.kind == "std" ? "std-module.json" : "entry.json"));
        if (j && (e.kind == "std" || j->contains("inputs"))) {
            const auto room = screen::room();
            screen::write(screen::Stream::Out, screen::Kind::Text,
                          heading({{"inputs"}}, room)
                              + draw_lines(Mark::None, (e.kind == "std" ? *j : (*j)["inputs"]).dump(2), room));
        }
    }
    return 0;
}

nlohmann::json cache_stats_json() {
    const auto entries = walk_all();
    const auto limit = limits();
    Census census;
    std::uintmax_t bytes = 0;
    struct Kind { std::size_t entries = 0; std::uintmax_t bytes = 0; };
    std::map<std::string, Kind> kinds;
    for (auto const& e : entries) {
        census.add(e);
        bytes += e.size;
        auto& kind = kinds[e.kind];
        ++kind.entries;
        kind.bytes += e.size;
    }
    nlohmann::json j;
    j["root"]     = mcpp::home::cache_root().string();
    j["entries"]  = entries.size();
    j["bytes"]    = bytes;
    j["occupied"] = census.occupied();
    j["limits"]   = {{"max_size", limit.maxSize}, {"unused_days", limit.unusedDays}};
    j["kinds"]    = nlohmann::json::array();
    for (auto const& [name, kind] : kinds)
        j["kinds"].push_back({{"kind", name}, {"entries", kind.entries}, {"bytes", kind.bytes}});
    return j;
}

int cache_stats() {
    const auto j = cache_stats_json();
    const auto bytes = j["bytes"].get<std::uintmax_t>(), occupied = j["occupied"].get<std::uintmax_t>();
    const auto maxSize = j["limits"]["max_size"].get<std::uintmax_t>();
    const auto days = j["limits"]["unused_days"].get<std::int64_t>();
    const auto field = [](std::string label, std::string value, std::string remark = {}) {
        return Field{.label = std::move(label), .value = {{std::move(value)}}, .remark = {{std::move(remark), Role::Muted}}};
    };
    show(Fields{.groups = {{field("directory", j["root"].get<std::string>()),
                            field("entries", std::format("{}, {}", j["entries"].get<std::size_t>(), human_bytes(bytes))),
                            field("occupied", human_bytes(occupied),
                                  occupied < bytes ? std::format("{} shared by content", human_bytes(bytes - occupied)) : "")},
                           {field("max_size", maxSize ? human_bytes(maxSize) : "none", "[cache] of config.toml"),
                            field("unused_days", days ? std::to_string(days) : "none", "[cache] of config.toml")}}},
         screen::Kind::Fields);
    Rows table{.columns = {{}, {.right = true}, {.right = true}}, .header = {"kind", "entries", "size"}};
    for (const auto& kind : j["kinds"])
        table.rows.push_back({.cells = {{{kind["kind"].get<std::string>()}}, {{std::to_string(kind["entries"].get<std::size_t>())}},
                                        {{human_bytes(kind["bytes"].get<std::uintmax_t>())}}}});
    show(table, screen::Kind::Rows);
    return 0;
}

// The entries a collection took or would take, one row each.
Rows collected_rows() { return {.columns = {{Overflow::Wrap}, {.right = true}, {.right = true}}}; }
void add_collected(Rows& rows, const Entry& e) {
    rows.rows.push_back({.cells = {{{e.label}}, {{human_bytes(e.size)}}, {{std::format("last used {}", format_age(e.accessed)), Role::Muted}}}});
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
    auto gone = collected_rows();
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
            add_collected(gone, e);
        }
    }
    mcpp::build::cache_blobs::collect(mcpp::home::cache_root());
    if (!mcpp::ui::is_quiet()) show(gone, screen::Kind::Rows, screen::Stream::Err);
    mcpp::ui::concluded(std::format("Pruned {} entries, freed {}", removed, human_bytes(freed)));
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
    mcpp::ui::done("Reclaimed the ok-image runner's cache", {}, said.empty() ? std::vector<std::string>{} : std::vector{said});
}

int cache_gc(const std::string& maxSizeArg, const std::string& olderThanArg, bool dryRun) {
    // Without a limit on the command line, the ones of config.toml: what a build
    // does by itself, to the end.
    const bool stated = !maxSizeArg.empty() || !olderThanArg.empty();
    std::optional<std::uintmax_t> maxSize;
    std::optional<std::int64_t> olderThan;
    if (!stated) {
        const auto limit = limits();
        if (limit.maxSize) maxSize = limit.maxSize;
        if (limit.unusedDays) olderThan = limit.unusedDays * kDay;
    }
    if (!maxSizeArg.empty()) {
        maxSize = parse_size(maxSizeArg);
        if (!maxSize) {
            mcpp::ui::error(std::format(
                "bad --max-size value '{}' (expected <N>{{B,KiB,MiB,GiB,TiB}})",
                maxSizeArg));
            return 2;
        }
    }
    if (!olderThanArg.empty()) {
        olderThan = parse_duration(olderThanArg);
        if (!olderThan) {
            mcpp::ui::error(std::format(
                "bad --older-than value '{}' (expected <N>{{s,m,h,d}})", olderThanArg));
            return 2;
        }
    }

    auto entries = walk_all();
    if (!stated && !dryRun) share_payloads(entries, std::chrono::steady_clock::time_point::max());
    Census census;
    for (auto const& e : entries) census.add(e);

    int removed = 0;
    std::uintmax_t freed = 0;
    auto listed = collected_rows();
    const auto gone = [&](const Entry& e, std::uintmax_t bytes) {
        ++removed;
        freed += bytes;
        add_collected(listed, e);
    };

    // By age every kind, std modules too: one unused that long is unused
    // (mcpp#874). By size they stay, being shared by every project of the machine
    // and costing ~30 s each; `cache clean --std` is the explicit way.
    const auto now = now_seconds();
    std::vector<Entry> left;
    std::ranges::sort(entries, {}, &Entry::accessed);
    for (auto& e : entries) {
        if (!olderThan || e.accessed == 0 || now - e.accessed <= *olderThan) { left.push_back(std::move(e)); continue; }
        const auto bytes = census.release(e);
        if (!dryRun) remove_entry(e);
        gone(e, bytes);
    }
    // An entry in use is spared by the limit of config.toml, and not by
    // one the command line states.
    const auto spared = stated ? std::numeric_limits<std::int64_t>::max() : now - kCollection;
    if (maxSize) collect_by_size(left, census, *maxSize, spared, dryRun, gone);
    if (!dryRun) mcpp::build::cache_blobs::collect(mcpp::home::cache_root());

    if (!mcpp::ui::is_quiet()) show(listed, screen::Kind::Rows, screen::Stream::Err);
    mcpp::ui::concluded(std::format("{} {} entries, {} {}", dryRun ? "Would collect" : "Collected", removed,
                                    dryRun ? "would free" : "freed", human_bytes(freed)),
                        std::format("the cache {} {}", dryRun ? "would occupy" : "occupies", human_bytes(census.occupied())));
    if (!dryRun) reclaim_runner_cache();
    // Said rather than left to be found: what stays is excluded by a rule, and a
    // caller that thinks the limit held would be misled.
    if (maxSize && census.occupied() > *maxSize)
        mcpp::diag::warning("cache", std::format(
            "still {} over {}: what is left is std modules{}; `mcpp cache clean --std` removes those",
            human_bytes(census.occupied() - *maxSize), human_bytes(*maxSize),
            stated ? "" : " and entries used in the last three hours"));
    return 0;
}

int cache_clean(bool deps, bool stds, bool tools, bool all, bool legacy) {
    if (all) { deps = true; stds = true; tools = true; }
    if (!deps && !stds && !tools && !legacy) deps = true;   // bare `clean` = dep entries

    std::error_code ec;
    if (deps) {
        auto n = dir_size(pkg_root());
        std::filesystem::remove_all(pkg_root(), ec);
        mcpp::ui::concluded("Cleaned the package entries", human_bytes(n));
    }
    if (stds) {
        auto n = dir_size(std_root());
        std::filesystem::remove_all(std_root(), ec);
        mcpp::ui::concluded("Cleaned the std module entries", human_bytes(n));
    }
    if (tools) {
        auto n = dir_size(tool_root());
        std::filesystem::remove_all(tool_root(), ec);
        mcpp::ui::concluded("Cleaned the host tool entries", human_bytes(n));
    }
    if (deps || stds || tools) mcpp::build::cache_blobs::collect(mcpp::home::cache_root());
    if (all) {
        // `--all` is every kind `cache list` shows. The three roots above are
        // gone; what is left are the kinds no flag names: patched variants, the
        // outputs of build programs, the units and the work directories of
        // plans (mcpp#969). Before, `--all` left them and stated nothing.
        std::uintmax_t n = 0;
        for (const auto& e : walk_collectable()) n += remove_entry(e);
        mcpp::ui::concluded("Cleaned the entries of every other kind", human_bytes(n));
        mcpp::build::cache_blobs::collect(mcpp::home::cache_root());
    }
    if (legacy) {
        auto legacyRoot = mcpp::home::legacy_bmi_root();
        if (std::filesystem::exists(legacyRoot, ec)) {
            auto n = dir_size(legacyRoot);
            std::filesystem::remove_all(legacyRoot, ec);
            mcpp::ui::concluded(std::format("Removed the pre-v1 cache {}", legacyRoot.string()), human_bytes(n));
        } else {
            mcpp::ui::concluded(std::format("There is no pre-v1 cache at {}", legacyRoot.string()));
        }
    }
    return 0;
}

void collect_unused_entries() {
    const auto stamp = mcpp::home::cache_root() / ".collected";
    const auto now = now_seconds();
    std::error_code ec;
    if (std::filesystem::exists(stamp, ec) && now - dir_mtime_seconds(stamp) < kCollection) return;
    std::filesystem::create_directories(stamp.parent_path(), ec);
    std::ofstream(stamp, std::ios::trunc) << now << '\n';
    const auto limit = limits();

    std::size_t removed = 0;
    std::uintmax_t freed = 0;
    const auto report = [&](std::string_view why) {
        if (removed)
            mcpp::ui::status("Collected", std::format("{} cache entr{} {} ({})", removed,
                                                      removed == 1 ? "y" : "ies", why, human_bytes(freed)));
        removed = 0;
        freed = 0;
    };
    std::vector<Entry> left;
    std::uintmax_t bytes = 0;
    for (auto& e : walk_all()) {
        if (limit.unusedDays == 0 || e.accessed == 0 || e.accessed >= now - limit.unusedDays * kDay) {
            bytes += e.size;
            left.push_back(std::move(e));
            continue;
        }
        remove_entry(e);
        ++removed;
        freed += e.size;
    }
    report(std::format("unused for {} days; [cache] unused_days in config.toml", limit.unusedDays));

    share_payloads(left, std::chrono::steady_clock::now() + std::chrono::seconds(2));
    // What the entries state is no less than what they occupy: only a cache that
    // may be over its limit is measured.
    if (limit.maxSize && bytes > limit.maxSize) {
        Census census;
        for (auto const& e : left) census.add(e);
        collect_by_size(left, census, limit.maxSize, now - kCollection, /*dryRun=*/false,
                        [&](const Entry&, std::uintmax_t n) { ++removed; freed += n; });
        report(std::format("used least recently, over {}; [cache] max_size in config.toml", human_bytes(limit.maxSize)));
        if (census.occupied() > limit.maxSize)
            mcpp::diag::note("cache", std::format(
                "the cache occupies {}, over the {} of [cache] max_size: what is left was used in the last three hours or is a std module",
                human_bytes(census.occupied()), human_bytes(limit.maxSize)));
    }
    mcpp::build::cache_blobs::collect(mcpp::home::cache_root());
}

int cache_verify() {
    auto entries = walk_pkg_entries(/*verify=*/true);
    for (auto& e : walk_tool_entries()) entries.push_back(std::move(e));
    auto stds    = walk_std_entries();
    int bad = 0;
    for (auto* set : {&entries, &stds}) {
        for (auto& e : *set) {
            if (e.complete) continue;
            ++bad;
            mcpp::ui::error(std::format("{}  [{}]  {}\n  {}", e.label, e.key, e.problem, e.dir.string()));
        }
    }
    auto total = entries.size() + stds.size();
    if (bad == 0) {
        mcpp::ui::concluded(std::format("{} entries verified, all complete", total));
        return 0;
    }
    show(Message{.mark = Mark::Failed, .summary = std::format("{} of {} entries are incomplete; a build takes them as misses and makes them again", bad, total),
                 .next = {{"mcpp cache gc --older-than 0s", "reclaims them"}, {"mcpp cache clean", "drops every package entry"}}},
         screen::Kind::Message);
    return 1;
}

} // namespace mcpp::bmi_cache

