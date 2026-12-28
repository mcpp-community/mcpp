// mcpp.build.reproducibility — how much of what a build reads is held fixed
// (design 2026-12-28 §2.6, SPEC-004 §9).
//
//   strict    every input comes from the ecosystem and is the recorded one: the
//             sources `--managed-only` accepts, the versions of mcpp.lock,
//             warnings that are errors, no absolute path in a product, and a
//             directory for each exact set of inputs;
//   default   the ecosystem first, each other source reported; a configuration
//             keeps one directory over time;
//   relaxed   the default, and of each target and profile only the directory
//             its last build used is kept.
//
// A level decides which inputs are accepted and which of the engine's
// directories are kept. It never decides what is compiled -- a changed flag
// compiles what it reaches under all three -- nor where a product is placed.
export module mcpp.build.reproducibility;

import std;
import mcpp.manifest;

export namespace mcpp::build::reproducibility {

enum class Level { Strict, Default, Relaxed };
std::string_view name(Level level);

// The level of a build whose root is `root`, from the first tier that states
// one (SPEC-004 §2): `--reproducibility` or MCPP_REPRODUCIBILITY, `[build]
// reproducibility` of the project, that of config.toml, the engine's
// `default`. A word that names no level is refused, naming where it stands.
std::expected<Level, std::string> choose(const mcpp::manifest::Manifest& root);

} // namespace mcpp::build::reproducibility

module :private;

import mcpp.home;
import mcpp.invocation;
import mcpp.libs.toml;

namespace mcpp::build::reproducibility {

std::string_view name(Level level) {
    switch (level) {
        case Level::Strict:  return "strict";
        case Level::Relaxed: return "relaxed";
        case Level::Default: break;
    }
    return "default";
}

namespace {

// What config.toml states; empty for nothing.
std::string machine() {
    std::error_code ec;
    const auto file = mcpp::home::root() / "config.toml";
    if (!std::filesystem::exists(file, ec)) return {};
    auto doc = mcpp::libs::toml::parse_file(file, {.duplicates = mcpp::libs::toml::Duplicates::last});
    return doc ? doc->get_string("build.reproducibility").value_or("") : std::string{};
}

} // namespace

std::expected<Level, std::string> choose(const mcpp::manifest::Manifest& root) {
    std::string word, where;
    if (auto v = mcpp::invocation::get("MCPP_REPRODUCIBILITY"); v && !v->empty()) {
        word = *v;
        where = "--reproducibility (MCPP_REPRODUCIBILITY)";
    } else if (!root.buildConfig.reproducibility.empty()) {
        word = root.buildConfig.reproducibility;
        where = "[build] reproducibility in mcpp.toml";
    } else if (auto m = machine(); !m.empty()) {
        word = m;
        where = "[build] reproducibility in config.toml";
    }
    if (word.empty()) return Level::Default;
    for (const auto level : {Level::Strict, Level::Default, Level::Relaxed})
        if (word == name(level)) return level;
    return std::unexpected(std::format("{} = \"{}\": expected \"strict\", \"default\" or \"relaxed\"", where, word));
}

} // namespace mcpp::build::reproducibility
