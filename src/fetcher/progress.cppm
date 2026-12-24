// mcpp.fetcher.progress — xlings NDJSON install events -> ui renderer
// adapters, plus the path-shortening context used in status output.
// Bodies moved verbatim from the CLI layer. Zero behavior change
// (InstallProgressHandler was renamed InstallProgressHandler for its new home).

export module mcpp.fetcher.progress;

import std;
import mcpp.config;
import mcpp.fetcher;
import nlohmann.json;
import mcpp.log;
import mcpp.ui;

namespace mcpp::fetcher {

// ─── Install-time progress display ───────────────────────────────────
//
// xlings emits NDJSON events on stdout via `xlings interface install_packages
// --args ...` (see fetcher.cppm). The events we care about for UX are:
//
//   {"kind":"data","dataKind":"download_progress","payload":{
//     "elapsedSec": 2.0,
//     "files": [{"name":"...", "downloadedBytes":..., "totalBytes":..., "finished":bool, ...}],
//     ...
//   }}
//
// We parse the first file in the `files` array (xlings serializes the
// currently-active download first) and feed (current, total) to a
// ui::ProgressBar so the user sees a "Downloading <pkg> [====   ]
// 45 MB / 110 MB" line.

struct InstallProgressFile {
    std::string name;
    double      downloaded = 0;
    double      total      = 0;
    bool        started    = false;
    bool        finished   = false;
};

// Parse every entry in the payload's `files` array. xlings emits an
// array-of-files for download_progress events even when only one is
// active, and during multi-package installs (gcc → glibc / binutils /
// linux-headers / gcc-runtime / gcc) the order of entries shifts as
// each file starts and finishes. Reading just the first one would
// flicker between names and re-emit the static "Downloading <pkg>"
// line every time the first slot rotates.
std::vector<InstallProgressFile>
parse_all_install_files(std::string_view payload);

// Pull a top-level numeric field out of a payload JSON string. Cheap;
// only used for `elapsedSec` which we trust to be a plain number.
double extract_payload_number(std::string_view payload, std::string_view key);

// Build the PathContext used to shorten user-visible paths in status
// output. project_root may be empty (for verbs that don't need it).
export mcpp::ui::PathContext make_path_ctx(const mcpp::config::GlobalConfig* cfg,
                                    std::filesystem::path project_root = {});

// Map a decoded NDJSON `download_progress` files[] snapshot onto the neutral
// `mcpp::ui::DownloadFile` the centralized renderer consumes.
template <class File>
std::vector<mcpp::ui::DownloadFile> to_ui_download_files(const std::vector<File>& files) {
    std::vector<mcpp::ui::DownloadFile> out;
    out.reserve(files.size());
    for (auto& f : files) {
        if constexpr (requires { f.downloadedBytes; }) {
            out.push_back({ f.name,
                            static_cast<std::size_t>(f.downloadedBytes),
                            static_cast<std::size_t>(f.totalBytes),
                            f.started, f.finished, {} });
        } else {
            out.push_back({ f.name,
                            static_cast<std::size_t>(f.downloaded),
                            static_cast<std::size_t>(f.total),
                            f.started, f.finished, {} });
        }
    }
    return out;
}

// How a dependency is named on its line: the identity and version the user
// wrote in the manifest (`compat.pugixml v1.16`), not the address the provider
// is asked for (`compat:pugixml@1.16`), which -v and errors show. One spelling
// of a dependency in every line about it (design 2026-11-27 §3.11.2, point 7).
export struct DownloadLabel {
    std::string text;
    std::string verb;   // empty: Downloading
};

// One line of git's `--progress` output: the phase and its percentage.
// `remote: Counting objects:  40% (2/5)` and `Receiving objects: 100% (5/5),
// 1.20 MiB | 800.00 KiB/s, done.` both parse; the phase has no `remote: `
// prefix. Any other line (`Cloning into ...`, an error) yields nullopt.
export struct GitProgress {
    std::string phase;
    std::size_t percent = 0;
};
export std::optional<GitProgress> parse_git_progress(std::string_view line);

// Adapter from `mcpp::config::BootstrapProgress` (xlings download_progress
// event) to the centralized download renderer. Used by load_or_init() during
// the one-time sandbox bootstrap (xim:patchelf, xim:ninja + transitive deps).
export mcpp::config::BootstrapProgressCallback make_bootstrap_progress_callback();

// Adds a cause to the text of a failure, where the text does not hold it yet: a
// failed operation is told by its log, by its error event and by the answer of
// the call, in the same words.
export void add_cause(std::string& causes, std::string_view cause) {
    if (cause.empty() || causes.contains(cause)) return;
    if (!causes.empty()) causes += "; ";
    causes += cause;
}

// EventHandler that forwards xlings `download_progress` events to the same
// centralized renderer. Used for toolchain, builtin-index and custom-index
// installs alike, so all three show identical UI.
export struct InstallProgressHandler : mcpp::fetcher::EventHandler {
    mcpp::ui::DownloadProgress progress_;
    // Provider address (`ns:name@version`) -> the line's name and verb.
    std::map<std::string, DownloadLabel, std::less<>> labels;

    // #238: retain any error/warn text the child DID emit so the caller can
    // fold it into the install_packages failure diagnostic. The known
    // multi-repo failure mode emits {"exitCode":1} with no error event, so
    // this is usually empty — but when xlings does say something, we must not
    // discard it (the whole point of the diagnostics work).
    std::vector<std::string> errors_, warnings_;

    // What the operation said of its failure, for one line: its errors, and its
    // warnings only where it named no error. A failed extraction was told behind
    // two warnings of fifty names each.
    std::string captured_error() const {
        std::string out;
        for (const auto& said : errors_.empty() ? warnings_ : errors_) add_cause(out, said);
        return out;
    }

    void on_data(const mcpp::fetcher::DataEvent& d) override {
        // What the provider repaired in the home it keeps for mcpp while it
        // installed (xlings protocol 1.11, design 2026-10-17 X2): a record
        // that pointed at nothing, dropped so it no longer refuses an install.
        // Said, because it changed the home, and it is not the package asked.
        if (d.dataKind == "scope_repaired") {
            auto j = nlohmann::json::parse(d.payloadJson, nullptr, false);
            if (j.is_object() && j.contains("repairs") && j["repairs"].is_array())
                for (const auto& r : j["repairs"])
                    mcpp::ui::status("Repaired", std::format(
                        "{}@{} in mcpp's package home had no registration; {}",
                        r.value("target", std::string{}), r.value("version", std::string{}),
                        r.value("action", std::string{}) == "deactivated" ? "deactivated" : "dropped"));
            return;
        }
        if (d.dataKind != "download_progress") return;
        auto files = parse_all_install_files(d.payloadJson);
        if (files.empty()) return;
        double elapsed = extract_payload_number(d.payloadJson, "elapsedSec");
        auto ui_files = to_ui_download_files(files);
        for (auto& f : ui_files)
            if (const auto it = labels.find(f.name); it != labels.end()) {
                f.name = it->second.text;
                f.verb = it->second.verb;
            }
        progress_.update(ui_files, elapsed);
    }

    void on_log(const mcpp::fetcher::LogEvent& e) override {
        if (e.level == "error") {
            mcpp::log::error("xlings", e.message);
            errors_.push_back(std::format("[error] {}", e.message));
        } else if (e.level == "warn") {
            mcpp::log::warn("xlings", e.message);
            warnings_.push_back(std::format("[warn] {}", e.message));
        } else if (!e.passing || !mcpp::ui::waiting(e.message)) {
            mcpp::log::info("xlings", e.message);
        }
        mcpp::log::verbose("xlings", std::format("[{}] {}", e.level, e.message));
    }

    void on_error(const mcpp::fetcher::ErrorEvent& e) override {
        mcpp::log::error("xlings", std::format("{}: {}", e.code, e.message));
        if (!e.hint.empty())
            mcpp::log::info("xlings", std::format("hint: {}", e.hint));
        std::string blob = e.code.empty() ? e.message
                                          : std::format("{}: {}", e.code, e.message);
        if (!e.hint.empty()) blob += std::format(" (hint: {})", e.hint);
        errors_.push_back(std::move(blob));
    }

    // D23: WHAT XLINGS IS DOING, WHILE IT DOES IT. A toolchain install runs
    // inside `Planning`, and an archive being unpacked or a hook running for
    // half an hour on a phone showed nothing but the clock (design 2026-10-10
    // §13, R4). xlings reports both (`extract` per percent of the archive,
    // `hook` after 10 s and then every 30 s; interface 1.7). A hook line is
    // shown as it comes; an extraction once it has run 10 s, then every 10 s,
    // so a quick one prints nothing. Every event is in the log.
    struct Shown {
        std::chrono::steady_clock::time_point first, last;
    };
    std::map<std::string, Shown> shown_;

    void on_progress(const mcpp::fetcher::ProgressEvent& e) override {
        mcpp::log::verbose("xlings", std::format("[{}] {}", e.phase, e.message));
        if (e.phase != "extract" && e.phase != "hook") return;
        const auto now = std::chrono::steady_clock::now();
        const auto subject = e.phase + ":" + e.message.substr(0, e.message.find(' '));
        auto it = shown_.try_emplace(subject, Shown{now, {}}).first;
        if (e.phase == "extract") {
            if (now - it->second.first < std::chrono::seconds(10)) return;
            if (it->second.last != std::chrono::steady_clock::time_point{}
                && now - it->second.last < std::chrono::seconds(10)) return;
        }
        it->second.last = now;
        mcpp::ui::status("Installing", e.message);
    }

    // progress_'s own destructor finishes the active bar.
    ~InstallProgressHandler() override = default;
};

} // namespace mcpp::fetcher

module :private;

import mcpp.invocation;

namespace mcpp::fetcher {

namespace {

// Extract one `{ ... }` object starting at payload[*pos], moving *pos past
// the closing `}`. Returns the slice or empty when no object is here.
std::string_view scan_one_object(std::string_view payload, std::size_t* pos) {
    auto p = *pos;
    while (p < payload.size() && (payload[p] == ' ' || payload[p] == '\n')) ++p;
    if (p >= payload.size() || payload[p] != '{') { *pos = p; return {}; }
    auto start = p;
    int depth = 0;
    bool in_string = false;
    for (; p < payload.size(); ++p) {
        char c = payload[p];
        if (in_string) {
            if (c == '\\' && p + 1 < payload.size()) { ++p; continue; }
            if (c == '"') in_string = false;
            continue;
        }
        if (c == '"')      in_string = true;
        else if (c == '{') ++depth;
        else if (c == '}') { if (--depth == 0) { ++p; break; } }
    }
    *pos = p;
    return payload.substr(start, (p == payload.size() ? p : p) - start);
}

InstallProgressFile parse_one_install_file(std::string_view obj) {
    auto get_str = [&](std::string_view key) -> std::string {
        std::string n = std::format("\"{}\":\"", key);
        auto q = obj.find(n);
        if (q == std::string_view::npos) return "";
        q += n.size();
        std::string out;
        while (q < obj.size() && obj[q] != '"') {
            if (obj[q] == '\\' && q + 1 < obj.size()) { out.push_back(obj[q+1]); q += 2; continue; }
            out.push_back(obj[q++]);
        }
        return out;
    };
    auto get_num = [&](std::string_view key) -> double {
        std::string n = std::format("\"{}\":", key);
        auto q = obj.find(n);
        if (q == std::string_view::npos) return 0;
        q += n.size();
        auto e = q;
        while (e < obj.size()
            && (std::isdigit(static_cast<unsigned char>(obj[e]))
                || obj[e] == '.' || obj[e] == '-' || obj[e] == '+'
                || obj[e] == 'e' || obj[e] == 'E')) ++e;
        try { return std::stod(std::string(obj.substr(q, e - q))); }
        catch (...) { return 0; }
    };
    auto get_bool = [&](std::string_view key) -> bool {
        std::string n = std::format("\"{}\":", key);
        auto q = obj.find(n);
        if (q == std::string_view::npos) return false;
        q += n.size();
        return obj.size() - q >= 4 && obj.substr(q, 4) == "true";
    };

    InstallProgressFile f;
    f.name       = get_str("name");
    f.downloaded = get_num("downloadedBytes");
    f.total      = get_num("totalBytes");
    f.started    = get_bool("started");
    f.finished   = get_bool("finished");
    return f;
}

} // namespace

std::vector<InstallProgressFile>
parse_all_install_files(std::string_view payload)
{
    std::vector<InstallProgressFile> out;
    constexpr std::string_view kKey{"\"files\":["};
    auto p = payload.find(kKey);
    if (p == std::string_view::npos) return out;
    p += kKey.size();
    while (p < payload.size()) {
        while (p < payload.size() && (payload[p] == ' ' || payload[p] == '\n'
                                      || payload[p] == ',')) ++p;
        if (p >= payload.size() || payload[p] == ']') break;
        if (payload[p] != '{') break;
        auto obj = scan_one_object(payload, &p);
        if (obj.empty()) break;
        auto f = parse_one_install_file(obj);
        if (!f.name.empty()) out.push_back(std::move(f));
    }
    return out;
}

double extract_payload_number(std::string_view payload, std::string_view key) {
    std::string n = std::format("\"{}\":", key);
    auto q = payload.find(n);
    if (q == std::string_view::npos) return 0;
    q += n.size();
    auto e = q;
    while (e < payload.size()
        && (std::isdigit(static_cast<unsigned char>(payload[e]))
            || payload[e] == '.' || payload[e] == '-' || payload[e] == '+'
            || payload[e] == 'e' || payload[e] == 'E')) ++e;
    try { return std::stod(std::string(payload.substr(q, e - q))); }
    catch (...) { return 0; }
}

mcpp::ui::PathContext make_path_ctx(const mcpp::config::GlobalConfig* cfg,
                                    std::filesystem::path project_root)
{
    mcpp::ui::PathContext ctx;
    ctx.project_root = std::move(project_root);
    if (cfg) ctx.mcpp_home = cfg->mcppHome;
    if (auto h = mcpp::invocation::get("HOME")) ctx.home = *h;
    return ctx;
}

std::optional<GitProgress> parse_git_progress(std::string_view line) {
    if (line.starts_with("remote: ")) line.remove_prefix(8);
    const auto colon = line.find(':');
    if (colon == std::string_view::npos || colon == 0) return std::nullopt;
    const auto pct = line.find('%', colon);
    if (pct == std::string_view::npos) return std::nullopt;
    auto begin = pct;
    while (begin > colon + 1 && line[begin - 1] >= '0' && line[begin - 1] <= '9') --begin;
    if (begin == pct) return std::nullopt;
    GitProgress g;
    g.phase = std::string(line.substr(0, colon));
    std::from_chars(line.data() + begin, line.data() + pct, g.percent);
    if (g.percent > 100) g.percent = 100;
    return g;
}

mcpp::config::BootstrapProgressCallback make_bootstrap_progress_callback() {
    auto progress = std::make_shared<mcpp::ui::DownloadProgress>();
    return [progress](const mcpp::config::BootstrapProgress& ev) {
        auto files = to_ui_download_files(ev.files);
        progress->update(files, ev.elapsedSec);
    };
}

} // namespace mcpp::fetcher

