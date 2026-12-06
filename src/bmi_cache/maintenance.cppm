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
export nlohmann::json cache_list_json();

export int cache_list(bool asJson);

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

} // namespace mcpp::bmi_cache

module :private;

import mcpp.home;
import mcpp.home.files;   // mark_used
import mcpp.libs.toml;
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

// Verify a package entry's file list against the disk.
void check_pkg_files(Entry& e, const nlohmann::json& j) {
    std::error_code ec;
    auto missing = [&](const std::filesystem::path& p) {
        return !std::filesystem::exists(p, ec);
    };
    if (auto it = j.find("bmi"); it != j.end() && it->is_array()) {
        for (auto& v : *it) {
            if (!v.is_string()) continue;
            if (missing(e.dir / "bmi" / v.get<std::string>())) {
                e.complete = false;
                e.problem = std::format("missing bmi/{}", v.get<std::string>());
                return;
            }
        }
    }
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
            if (missing(e.dir / "obj" / rel)) {
                e.complete = false;
                e.problem = std::format("missing obj/{}", rel);
                return;
            }
        }
    }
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
        std::println("(build cache is empty)");
        return 0;
    }
    std::println("{:<16}  {:<6}  {:>10}  {:>14}  {}",
                 "key", "kind", "size", "last used", "package");
    std::uintmax_t total = 0;
    for (auto* set : {&stds, &entries}) {
        for (auto& e : *set) {
            total += e.size;
            std::println("{:<16}  {:<6}  {:>10}  {:>14}  {}{}",
                         e.key.substr(0, 16), e.kind, human_bytes(e.size),
                         format_age(e.accessed), e.label,
                         e.complete ? "" : "  (incomplete)");
        }
    }
    std::println("");
    std::println("{} entries, {}", entries.size() + stds.size(), human_bytes(total));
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
    if (olderThan)
        for (auto& e : walk_std_entries()) entries.push_back(std::move(e));
    std::ranges::sort(entries, [](const Entry& a, const Entry& b) {
        return a.accessed < b.accessed;      // oldest first
    });

    int removed = 0;
    std::uintmax_t freed = 0;
    std::uintmax_t live = 0;
    for (auto& e : entries) if (e.kind != "std") live += e.size;

    auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    for (auto& e : entries) {
        bool tooOld = olderThan && e.accessed != 0
                                && (now - e.accessed) > *olderThan;
        bool overBudget = maxSize && live > *maxSize && e.kind != "std";
        if (!tooOld && !overBudget) continue;
        if (!dryRun) remove_entry(e);
        ++removed;
        freed += e.size;
        if (e.kind != "std") live -= e.size;
        mcpp::ui::status(dryRun ? "Would collect" : "Collected",
            std::format("{} ({}, last used {})",
                        e.label, human_bytes(e.size), format_age(e.accessed)));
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
    std::int64_t days = 30;
    std::error_code ec;
    const auto config = mcpp::home::root() / "config.toml";
    if (std::filesystem::exists(config, ec))
        if (auto doc = mcpp::libs::toml::parse_file(config, {.duplicates = mcpp::libs::toml::Duplicates::last}))
            days = doc->get_int("cache.unused_days").value_or(days);
    if (days <= 0) return;
    const auto stamp = mcpp::home::cache_root() / ".collected";
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    if (std::filesystem::exists(stamp, ec) && now - dir_mtime_seconds(stamp) < 86400) return;
    std::filesystem::create_directories(stamp.parent_path(), ec);
    std::ofstream(stamp, std::ios::trunc) << now << '\n';
    const auto cutoff = now - days * 86400;
    auto entries = walk_collectable();
    for (auto& e : walk_std_entries()) entries.push_back(std::move(e));
    std::size_t removed = 0;
    std::uintmax_t freed = 0;
    for (auto const& e : entries) {
        if (e.accessed == 0 || e.accessed >= cutoff) continue;
        remove_entry(e);
        ++removed;
        freed += e.size;
    }
    if (removed)
        mcpp::ui::status("Collected", std::format(
            "{} cache entr{} unused for {} days ({}; [cache] unused_days in config.toml)",
            removed, removed == 1 ? "y" : "ies", days, human_bytes(freed)));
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

} // namespace mcpp::bmi_cache

