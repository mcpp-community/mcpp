// mcpp.build.test_select — the patterns that select test programs and their
// parts (SPEC-017 P4.4, docs/08 "Selecting tests").
//
// A PATTERN selects, in this order of reading:
//
//   * a program whose name it is: that program and its parts, and no other. A
//     suite with a program `io` ran 46 of them under `mcpp test io`, each whose
//     name held the two letters (mcpp#1137);
//   * with `*` or `?`, the programs and parts whose whole name it matches, as
//     `--case` reads its patterns;
//   * otherwise, the programs and parts whose name contains it.
//
// A pattern that begins with `!` leaves out what the rest of it would select
// (mcpp#1087), as a `!` glob of `[test] discover` leaves out files. Beside
// other patterns it narrows what they select; alone it selects everything else.
//
// The first rule needs the names of the programs, so the patterns of a command
// are SETTLED once, where the programs are known: a pattern that is a name is
// written `=name` from there on. A settled list is a list of patterns, and
// settling it again changes nothing.
export module mcpp.build.test_select;

import std;

export namespace mcpp::build::test_select {

// `patterns`, each that names one of `programs` marked as that name.
std::vector<std::string> settled(std::vector<std::string> patterns, std::span<const std::string> programs);
// The names as patterns that select those programs alone.
std::vector<std::string> exactly(std::span<const std::string> programs);

bool excludes(std::string_view pattern);
// Whether a `!` pattern leaves `name` out.
bool left_out(std::span<const std::string> patterns, std::string_view name);
// Whether a selecting pattern names it; with none, every name is.
bool named(std::span<const std::string> patterns, std::string_view name);
// Both: whether `name` is selected.
bool selects(std::span<const std::string> patterns, std::string_view name);

// The patterns as a command line wrote them, for a message and the store's record.
std::string text(std::span<const std::string> patterns);

} // namespace mcpp::build::test_select

module :private;

import mcpp.build.test_protocol;   // matches: the one reading of `*` and `?` in a test's name

namespace mcpp::build::test_select {

namespace {

std::string_view body(std::string_view pattern) { return excludes(pattern) ? pattern.substr(1) : pattern; }

bool reads(std::string_view pattern, std::string_view name) {
    if (pattern.starts_with('=')) {
        const auto program = pattern.substr(1);
        return name == program || (name.starts_with(program) && name[program.size()] == '/');
    }
    if (pattern.find_first_of("*?") != std::string_view::npos) return mcpp::build::test_protocol::matches(name, pattern);
    return name.contains(pattern);
}

} // namespace

std::vector<std::string> settled(std::vector<std::string> patterns, std::span<const std::string> programs) {
    for (auto& p : patterns) {
        const auto named = body(p);
        if (std::ranges::find(programs, named) == programs.end()) continue;
        p = std::format("{}={}", excludes(p) ? "!" : "", named);
    }
    return patterns;
}

std::vector<std::string> exactly(std::span<const std::string> programs) {
    std::vector<std::string> out;
    for (auto const& p : programs) out.push_back("=" + p);
    return out;
}

bool excludes(std::string_view pattern) { return pattern.size() > 1 && pattern.front() == '!'; }

bool left_out(std::span<const std::string> patterns, std::string_view name) {
    return std::ranges::any_of(patterns, [&](const std::string& p) { return excludes(p) && reads(body(p), name); });
}

bool named(std::span<const std::string> patterns, std::string_view name) {
    bool any = false;
    for (auto const& p : patterns) {
        if (excludes(p)) continue;
        any = true;
        if (reads(p, name)) return true;
    }
    return !any;
}

bool selects(std::span<const std::string> patterns, std::string_view name) {
    return !left_out(patterns, name) && named(patterns, name);
}

std::string text(std::span<const std::string> patterns) {
    std::string out;
    for (auto const& p : patterns) {
        const auto b = body(p);
        out += std::format("{}{}{}", out.empty() ? "" : " ", excludes(p) ? "!" : "", b.starts_with('=') ? b.substr(1) : b);
    }
    return out;
}

} // namespace mcpp::build::test_select
