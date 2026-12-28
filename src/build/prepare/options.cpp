// options.cpp -- the invocation options prepare_build resolves: the MSVC
// guidance, the build-cache mode and the profile. Declared, with their
// documentation, in prepare.cppm.

module mcpp.build.prepare;
import :state;

import mcpp.build.prepare_inputs;

import std;
import mcpp.build.version_floor;
import mcpp.manifest;
import mcpp.source_kind;
import mcpp.toolchain.hostflags;   // the compile-token producer the package std module reuses
import mcpp.toolchain.detect;
import mcpp.toolchain.dialect;
import mcpp.toolchain.fingerprint;
import mcpp.toolchain.msvc;
import mcpp.toolchain.registry;
import mcpp.toolchain.linkmodel;
// For `resolve_version_match` / `list_installed_versions`: a bare compiler
// family named by the dependency graph resolves to a concrete version through
// exactly the path `mcpp toolchain default <family>` uses.
import mcpp.toolchain.lifecycle;
import mcpp.toolchain.stdmod;
import mcpp.toolchain.post_install;
import mcpp.toolchain.abi;
import mcpp.toolchain.triple;
import mcpp.build.plan;
import mcpp.build.flags;          // compute_flags — the per-role contracts (#418)
import mcpp.build.graph_shape;  // #407: the graph says which mode wrote it
import mcpp.build.build_program;
import mcpp.build.backend;      // BuildOptions for the tool sub-build
import mcpp.build.ninja;        // make_ninja_backend — driving that sub-build
import mcpp.toolchain.post_install;
import mcpp.effects;
import mcpp.invocation;

namespace mcpp::build {

// D18: a toolchain that was SPECIFIED (manifest, `--toolchain`, global default)
// and needs the MSVC ABI is never replaced by MinGW when that ABI is
// incomplete; the build is refused here, and the refusal says which half is
// missing and where it was looked for (D16) -- the sentence it replaced said
// "neither was found" on a machine where Visual Studio was.
std::string msvc_unavailable_guidance(const mcpp::toolchain::Toolchain& tc) {
    namespace pins = mcpp::toolchain::triple::pins;
    const auto probe = mcpp::toolchain::msvc::probe_msvc();
    const bool haveVcTools = tc.compiler == mcpp::toolchain::CompilerId::MSVC
        && mcpp::toolchain::msvc::find_msvc_tools_dir();
    std::string what = haveVcTools
        ? std::format("msvc {} was detected at {}, but no Windows SDK was found",
                      tc.version, tc.binaryPath.string())
        : mcpp::toolchain::msvc::describe_msvc_probe(probe);
    if (what.empty()) what = "the MSVC STL or the Windows SDK is incomplete";
    return std::format(
        "this build targets the MSVC ABI, which needs Visual Studio's C++ tools (the MSVC\n"
        "       STL) and a Windows SDK: {}.\n"
        "\n"
        "       The toolchain was specified, so mcpp does not replace it. Either:\n"
        "         - install the missing part (the 'Desktop development with C++' workload,\n"
        "           or its Windows SDK component), or set WindowsSdkDir to an SDK root;\n"
        "         - `mcpp toolchain install msvc`: a managed MSVC with its own SDK;\n"
        "         - or choose MinGW-w64 yourself: `--toolchain {}` (or [toolchain] in\n"
        "           mcpp.toml) with `--target {}`.",
        what, pins::kFirstRunNoMsvc, pins::kFirstRunNoMsvcTarget);
}

std::optional<CacheMode> parse_cache_mode(std::string_view v) {
    if (v == "global") return CacheMode::Global;
    if (v == "local")  return CacheMode::Local;
    if (v == "off" || v == "none") return CacheMode::Off;
    return std::nullopt;
}

std::string_view cache_mode_name(CacheMode m) {
    switch (m) {
        case CacheMode::Local: return "local";
        case CacheMode::Off:   return "off";
        default:               return "global";
    }
}

std::string resolve_compile_commands(const mcpp::manifest::Manifest& m,
                                     std::string_view machineDefault) {
    if (auto e = mcpp::invocation::get("MCPP_COMPILE_COMMANDS")) {
        const std::string_view v(*e);
        return v == "off" || v == "none" ? std::string{} : std::string(v);
    }
    if (m.buildConfig.compileCommands) return *m.buildConfig.compileCommands;
    return std::string(machineDefault);
}

CacheMode resolve_cache_mode(const mcpp::manifest::Manifest& m,
                                    std::string_view override_mode) {
    // `--deny write-global-cache` (design 2026-10-26 §5.5): the build goes on
    // without the shared dependency cache, as `--cache local` does -- the cache
    // is an optimisation, and refusing the build would deny more than asked.
    const auto mode = [&] {
        if (auto v = parse_cache_mode(override_mode)) return *v;
        if (auto e = mcpp::invocation::get("MCPP_BUILD_CACHE"))
            if (auto v = parse_cache_mode(*e)) return *v;
        if (auto v = parse_cache_mode(m.buildConfig.cacheMode)) return *v;
        return CacheMode::Global;
    }();
    if (mode == CacheMode::Global && mcpp::effects::effect_denied("write-global-cache"))
        return CacheMode::Local;
    return mode;
}

namespace {
// The edits that make one word the other.
std::size_t edit_distance(std::string_view a, std::string_view b) {
    std::vector<std::size_t> row(b.size() + 1);
    std::iota(row.begin(), row.end(), std::size_t{0});
    for (std::size_t i = 1; i <= a.size(); ++i) {
        std::size_t diagonal = std::exchange(row[0], i);
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const auto above = row[j];
            row[j] = std::min({above + 1, row[j - 1] + 1, diagonal + (a[i - 1] != b[j - 1])});
            diagonal = above;
        }
    }
    return row.back();
}
} // namespace

std::string resolve_profile_name(const mcpp::manifest::Manifest& m,
                                        std::string_view override_name,
                                        std::string_view fallback) {
    std::string name = !override_name.empty()                ? std::string(override_name)
                     : !m.buildConfig.defaultProfile.empty() ? m.buildConfig.defaultProfile
                     : fallback.empty()                      ? std::string("dev")
                                                             : std::string(fallback);
    // ONE CONCEPT, ONE NAME (design 2026-12-28 §2.8): `debug` is another
    // spelling of the built-in `dev`, whose products it names; a project that
    // states a `[profile.debug]` of its own has a profile of that name.
    if (name == "debug" && !m.profiles.contains(name)) name = "dev";
    return name;
}

std::optional<std::string> profile_name_error(const mcpp::manifest::Manifest& m, std::string_view name) {
    constexpr std::array<std::string_view, 3> kBuiltIn{"dev", "release", "dist"};
    if (std::ranges::find(kBuiltIn, name) != kBuiltIn.end()) return std::nullopt;
    if (!m.profiles.contains(std::string(name))) {
        std::string known;
        std::string_view near;
        std::size_t distance = 3;   // of two edits at most: a word further away is another word
        const auto consider = [&](std::string_view candidate) {
            known += std::format("{}{}", known.empty() ? "" : ", ", candidate);
            if (const auto d = edit_distance(name, candidate); d < distance) { distance = d; near = candidate; }
        };
        for (auto const b : kBuiltIn) consider(b);
        for (auto const& [n, _] : m.profiles)
            if (std::ranges::find(kBuiltIn, n) == kBuiltIn.end()) consider(n);
        return std::format("no profile is named `{}`{}\n"
                           "       profiles of this project: {}\n"
                           "       a profile of its own is stated as [profile.{}] in mcpp.toml",
                           name, near.empty() ? std::string{} : std::format("; did you mean `{}`?", near), known, name);
    }
    // The name is a directory of `target/<target>/` on every system.
    const bool plain = !name.empty() && name.front() != '.' && name.back() != '.'
        && std::ranges::all_of(name, [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
                   || c == '-' || c == '_' || c == '.';
           });
    if (plain) return std::nullopt;
    return std::format("[profile.\"{}\"]: a profile's name names the directory of its products, and holds "
                       "letters, digits, `-`, `_` and `.` only", name);
}

std::string profile_override_from_flags(std::string_view profileOption,
                                               bool release, bool dev) {
    if (!profileOption.empty()) return std::string(profileOption);
    if (release)                return "release";
    if (dev)                    return "dev";
    return {};
}

} // namespace mcpp::build
