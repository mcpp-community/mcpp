// mcpp.build.graph_shape — what kind of graph a build.ninja holds, written
// into the file and read back out of it.
//
// `target/<triple>/<fp>/build.ninja` is SHARED MUTABLE STATE. Three modes
// write it — `mcpp build`, `mcpp test`, `mcpp build --configure-only` — and
// they land in the same directory because the fingerprint covers neither
// dev-dependencies nor test targets. But `emit_ninja_string`'s `default` line
// lists every link unit in the plan, and in test mode that is ONLY the test
// binaries: the package's own target is not in the graph at all.
//
// The fast path used to compare build.ninja's mtime against the SOURCES and
// nothing else, so `build → test → build` replayed the test graph, linked the
// tests, never linked the target, and printed `Finished`. Breaking a test file
// then failed a plain `mcpp build` with `src/` untouched.
//
// WHY THE FILE AND NOT THE CACHE. The first repair for this (mcpp#387) was on
// the WRITE side: the mode that rewrites the graph drops the fast-path entry
// afterwards. That works, and it has to be repeated by every future mode that
// rewrites build.ninja — the same decision derived in a new place each time,
// which is how the `mcpp test` half stayed broken after the `--configure-only`
// half was fixed. A READ-side invariant only has to hold once: the fast path
// checks the graph it is about to replay.
//
// Putting the shape in build.ninja rather than in `.build_cache` is the same
// argument one level down. Two files can disagree; a file that describes
// itself cannot. The single producer of build.ninja is also the single writer
// of this line.

export module mcpp.build.graph_shape;

import std;
import mcpp.buildopt.registry;

export namespace mcpp::build {

enum class GraphShape {
    // What a plain `mcpp build` generates: the package's own targets.
    Normal,
    // Dev-dependencies and synthetic test targets are in the plan, so `default`
    // names the test binaries. Produced by `mcpp test` and by
    // `mcpp build --configure-only`.
    WithTests,
};

std::string_view to_string(GraphShape shape);

// The marker line, without its newline. A ninja comment, so it costs nothing
// and older ninja versions do not care.
// `scheduleTag` names the SHAPE OF THE MODULE EDGES (see
// mcpp.build.schedule.policy): "none", "two-phase", "detach-codegen". It rides
// the same line for the same reason the shape does — build.ninja is shared
// mutable state and the fast path replays it, so a graph built under one
// schedule must not be replayed under another. Flipping the switch has to
// invalidate the graph, and the only way that cannot be forgotten is if the
// graph says which schedule produced it.
// `accelOverridden` records whether `--accel` / `--no-accel` chose the device
// variant. That variant is in the fingerprint, so the two builds land in
// different directories -- which is exactly why the fast path cannot tell
// them apart: it replays the directory built LAST, before any plan exists to
// say which directory a plain build would choose. Measured: `mcpp build`,
// `mcpp build --no-accel`, `mcpp build` -- the third reported "Finished in
// 0.00s" and `mcpp run` executed the CPU variant. A graph an override chose
// says so, and the fast paths, which run only without overrides, decline it.
// `packFormat` records the DISTRIBUTION FORMAT this graph was generated for,
// and empty means "none" -- an ordinary build. It rides this line for exactly
// the reason the other two fields do, and it is the third instance of one
// failure: `mcpp pack --format appimage` makes a build program submit an
// artifact action a plain build must not have, and the two graphs land in the
// same directory because the format is deliberately NOT in the fingerprint
// (putting it there would cost a full recompile to package an already-built
// tree). So `pack --format X` then `build` would replay a graph carrying a dist
// edge, which is the `A then B then A` shape both other fields exist to stop.
// `requestTag` records what the graph was planned for beyond its directory's
// name: a workspace plan's members and the requested features (`request_tag`).
// A build directory is one configuration (workspace design 2026-09-29 §3), so
// `-p a`, `-p b`, `--workspace` and a `--features` build all write their
// graphs into one directory, and the fast paths replay a graph only when its
// tag is the one the request computes.
std::string header_line(GraphShape shape, std::string_view scheduleTag,
                        bool accelOverridden = false,
                        std::string_view packFormat = {},
                        std::string_view requestTag = {});

// The tag of a request: the workspace members of the plan (their paths joined
// by a unit separator; empty outside a workspace) and the requested features,
// normalised so that spelling and order do not change it. And what the
// invocation states of the build-optimization register's entries that are
// decided when the graph is written (SPEC-019 §9 item 5): a graph written under
// `MCPP_PRIVATE_FRAGMENT=conservative` holds other units than the one a plain
// build writes. It is the graph that says so, not the record of the build:
// the record is written by a build that succeeded, and the statement is made
// to check a build that fails (measured: after one that failed, a plain build
// replayed its graph and failed the same way). Stated by none, the tag is the
// one it was.
std::string request_tag(std::string_view group, std::string_view features);

// The request tag this graph was written for; empty when the file predates
// the field, which the fast paths treat as a miss.
std::string read_request(const std::filesystem::path& ninjaPath);

// The engine this graph runs as `$mcpp`, the binding every graph carries (see
// the emitter in ninja_backend.cppm), unescaped and in generic form; empty when
// the file cannot be read or binds no engine. The record of a build names the
// engine that wrote the record, and that is not always the one that wrote the
// graph: another engine's `--configure-only` rewrites build.ninja and leaves the
// record as it was. The graph is the authority on what it will run.
std::string read_engine_binding(const std::filesystem::path& ninjaPath);

// Read the shape back. `nullopt` means "this file does not say" — a build.ninja
// written before this line existed, an unreadable file, or something that is
// not a mcpp graph at all. Callers must treat that as a MISS, never as
// `Normal`: the whole point is that an unlabelled graph is exactly the case
// that used to be replayed blind.
std::optional<GraphShape> read_shape(const std::filesystem::path& ninjaPath);

// The schedule tag this graph was written with. Empty means the file predates
// the field — which is NOT the same as "none": an unlabelled graph is exactly
// the case that must not be replayed blind, so callers compare and miss.
std::string read_schedule(const std::filesystem::path& ninjaPath);

// The one question every fast path asks.
//
// It deliberately does NOT compare the schedule tag. The fast paths run BEFORE
// a plan exists, so they have no toolchain to derive the expected schedule
// from — and passing one in would mean deriving the same decision a second
// time, in a place that cannot see the compiler.
//
// Instead the schedule SWITCH is part of the toolchain fingerprint, so flipping
// it lands in a different build directory: a graph written under one schedule
// is structurally unreachable from a build configured with another. The tag on
// the line is then for humans and for `mcpp explain`, not for invalidation.
// The device-variant selection this graph was written under: "default" for
// `[build] accel` as the manifest states it, "override" for a `--accel` or
// `--no-accel` build. Empty when the file predates the field, which callers
// treat as a miss for the reason read_shape gives.
std::string read_accel_selection(const std::filesystem::path& ninjaPath);

// The distribution format this graph was generated for, or "none". Empty when
// the file predates the field, which callers treat as a miss for the reason
// read_shape gives.
std::string read_pack_format(const std::filesystem::path& ninjaPath);

// A graph the fast paths may replay: the package's own targets, the device
// variant the manifest names rather than one a flag chose, and no distribution
// edge. All three fast-path callers run only for a plain build, so a graph any
// of the three axes was pointed at is never the graph a plain build would
// produce.
bool is_plain_build_graph(const std::filesystem::path& ninjaPath);

} // namespace mcpp::build

module :private;

namespace mcpp::build {

std::string_view to_string(GraphShape shape) {
    return shape == GraphShape::WithTests ? "test" : "normal";
}

std::string header_line(GraphShape shape, std::string_view scheduleTag,
                        bool accelOverridden,
                        std::string_view packFormat,
                        std::string_view requestTag) {
    return std::format("# mcpp:graph={};schedule={};accel={};dist={};request={}",
                       to_string(shape), scheduleTag,
                       accelOverridden ? "override" : "default",
                       packFormat.empty() ? std::string_view("none") : packFormat,
                       requestTag);
}

std::string request_tag(std::string_view group, std::string_view features) {
    std::vector<std::string> toks;
    for (std::size_t i = 0; i < features.size();) {
        auto c = features.find_first_of(", ", i);
        auto t = features.substr(i, c == std::string_view::npos ? c : c - i);
        if (!t.empty()) toks.emplace_back(t);
        if (c == std::string_view::npos) break;
        i = c + 1;
    }
    std::ranges::sort(toks);
    toks.erase(std::unique(toks.begin(), toks.end()), toks.end());
    std::string key(group);
    key += '\x1f';
    for (auto const& t : toks) { key += t; key += ','; }
    if (const auto shape = mcpp::buildopt::registry::stated_shape(); !shape.empty()) {
        key += '\x1f';
        key += shape;
    }
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (unsigned char c : key) { h ^= c; h *= 0x100000001b3ull; }
    return std::format("{:016x}", h);
}

std::string read_request(const std::filesystem::path& ninjaPath) {
    std::ifstream input(ninjaPath);
    if (!input) return {};
    std::string line;
    for (int i = 0; i < 8 && std::getline(input, line); ++i) {
        constexpr std::string_view prefix = "# mcpp:graph=";
        if (!line.starts_with(prefix)) continue;
        auto value = std::string_view(line).substr(prefix.size());
        while (!value.empty() && (value.back() == '\r' || value.back() == ' '))
            value.remove_suffix(1);
        constexpr std::string_view key = ";request=";
        const auto at = value.find(key);
        if (at == std::string_view::npos) return {};
        auto rest = value.substr(at + key.size());
        if (const auto semi = rest.find(';'); semi != std::string_view::npos)
            rest = rest.substr(0, semi);
        return std::string(rest);
    }
    return {};
}

std::string read_engine_binding(const std::filesystem::path& ninjaPath) {
    std::ifstream input(ninjaPath);
    if (!input) return {};
    std::string line;
    while (std::getline(input, line)) {
        if (!line.starts_with("mcpp ") && !line.starts_with("mcpp=")) continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string_view value = std::string_view(line).substr(eq + 1);
        while (!value.empty() && value.front() == ' ') value.remove_prefix(1);
        while (!value.empty() && (value.back() == '\r' || value.back() == ' '))
            value.remove_suffix(1);
        // The first word is the engine's program: an ok image's engine is two words, its
        // runner and the image (design 2026-12-21 D10). A word ends at a space that is
        // neither ninja-escaped (`$ `) nor quoted.
        {
            char quote = 0;
            for (std::size_t i = 0; i < value.size(); ++i) {
                if (value[i] == '$') { ++i; continue; }
                if (quote) { if (value[i] == quote) quote = 0; continue; }
                if (value[i] == '\'' || value[i] == '"') { quote = value[i]; continue; }
                if (value[i] == ' ') { value = value.substr(0, i); break; }
            }
        }
        // The inverse of the emitter's `ninja_tool_word`: ninja's `$` escape,
        // then the host's quoting. A graph written before the word was quoted
        // used `$ ` and `$:`, which the first step reads as well.
        std::string word;
        for (std::size_t i = 0; i < value.size(); ++i) {
            if (value[i] == '$' && i + 1 < value.size()) { word += value[++i]; continue; }
            word += value[i];
        }
        std::string out;
        if (word.size() >= 2 && word.front() == '"' && word.back() == '"') {
            // A Windows word: a generic path carries no `"` and no `\`.
            out = word.substr(1, word.size() - 2);
        } else {
            // A POSIX word: single quotes, an embedded `'` written `'\''`.
            bool quoted = false;
            for (std::size_t i = 0; i < word.size(); ++i) {
                if (word[i] == '\'') { quoted = !quoted; continue; }
                if (!quoted && word[i] == '\\' && i + 1 < word.size()) { out += word[++i]; continue; }
                out += word[i];
            }
        }
        return out;
    }
    return {};
}

std::optional<GraphShape> read_shape(const std::filesystem::path& ninjaPath) {
    std::ifstream input(ninjaPath);
    if (!input) return std::nullopt;
    // The marker is written first, but read a few lines anyway so a future
    // banner above it does not silently turn every build into a full prepare.
    std::string line;
    for (int i = 0; i < 8 && std::getline(input, line); ++i) {
        constexpr std::string_view prefix = "# mcpp:graph=";
        if (!line.starts_with(prefix)) continue;
        auto value = std::string_view(line).substr(prefix.size());
        while (!value.empty() && (value.back() == '\r' || value.back() == ' '))
            value.remove_suffix(1);
        // `graph=<shape>[;schedule=<tag>]`. Split before comparing, so adding
        // the schedule field does not turn every existing graph into "unknown".
        if (const auto semi = value.find(';'); semi != std::string_view::npos)
            value = value.substr(0, semi);
        if (value == "normal") return GraphShape::Normal;
        if (value == "test")   return GraphShape::WithTests;
        // A shape this binary does not know is not `Normal`. An older mcpp
        // meeting a newer graph must fall back, not guess.
        return std::nullopt;
    }
    return std::nullopt;
}

std::string read_schedule(const std::filesystem::path& ninjaPath) {
    std::ifstream input(ninjaPath);
    if (!input) return {};
    std::string line;
    for (int i = 0; i < 8 && std::getline(input, line); ++i) {
        constexpr std::string_view prefix = "# mcpp:graph=";
        if (!line.starts_with(prefix)) continue;
        auto value = std::string_view(line).substr(prefix.size());
        while (!value.empty() && (value.back() == '\r' || value.back() == ' '))
            value.remove_suffix(1);
        const auto semi = value.find(';');
        if (semi == std::string_view::npos) return {};
        auto rest = value.substr(semi + 1);
        constexpr std::string_view schedPrefix = "schedule=";
        if (!rest.starts_with(schedPrefix)) return {};
        rest = rest.substr(schedPrefix.size());
        // Cut at the next field: the selection rides the same line.
        if (const auto next = rest.find(';'); next != std::string_view::npos)
            rest = rest.substr(0, next);
        return std::string(rest);
    }
    return {};
}

std::string read_accel_selection(const std::filesystem::path& ninjaPath) {
    std::ifstream input(ninjaPath);
    if (!input) return {};
    std::string line;
    for (int i = 0; i < 8 && std::getline(input, line); ++i) {
        constexpr std::string_view prefix = "# mcpp:graph=";
        if (!line.starts_with(prefix)) continue;
        auto value = std::string_view(line).substr(prefix.size());
        while (!value.empty() && (value.back() == '\r' || value.back() == ' '))
            value.remove_suffix(1);
        constexpr std::string_view key = ";accel=";
        const auto at = value.find(key);
        if (at == std::string_view::npos) return {};
        auto rest = value.substr(at + key.size());
        if (const auto semi = rest.find(';'); semi != std::string_view::npos)
            rest = rest.substr(0, semi);
        return std::string(rest);
    }
    return {};
}

std::string read_pack_format(const std::filesystem::path& ninjaPath) {
    std::ifstream input(ninjaPath);
    if (!input) return {};
    std::string line;
    for (int i = 0; i < 8 && std::getline(input, line); ++i) {
        constexpr std::string_view prefix = "# mcpp:graph=";
        if (!line.starts_with(prefix)) continue;
        auto value = std::string_view(line).substr(prefix.size());
        while (!value.empty() && (value.back() == '\r' || value.back() == ' '))
            value.remove_suffix(1);
        constexpr std::string_view key = ";dist=";
        const auto at = value.find(key);
        if (at == std::string_view::npos) return {};
        auto rest = value.substr(at + key.size());
        if (const auto semi = rest.find(';'); semi != std::string_view::npos)
            rest = rest.substr(0, semi);
        return std::string(rest);
    }
    return {};
}

bool is_plain_build_graph(const std::filesystem::path& ninjaPath) {
    return read_shape(ninjaPath) == GraphShape::Normal
        && read_accel_selection(ninjaPath) == "default"
        && read_pack_format(ninjaPath) == "none";
}

} // namespace mcpp::build

