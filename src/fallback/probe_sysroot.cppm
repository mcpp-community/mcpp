// mcpp.fallback.probe_sysroot — sysroot detection strategies.
//
// Three strategies for discovering the sysroot:
//   1. Remap GCC's baked-in build-time sysroot to the local xpkgs layout
//   2. Parse Clang's .cfg file for --sysroot=
//   3. macOS: use xcrun to discover the SDK path

export module mcpp.fallback.probe_sysroot;

import std;

export namespace mcpp::fallback {

// Does `child` sit under `anchor`?
//
// Spelled with path components rather than by inspecting the relative path's
// text. `native()` is a wstring on Windows, so the obvious `rfind("..", 0)`
// does not even compile there -- and where it does compile it is subtly wrong,
// since a directory genuinely named `..cache` starts with those two
// characters without escaping anything.
bool path_is_under(const std::filesystem::path& child,
                   const std::filesystem::path& anchor);

// When GCC reports a baked "subos/default" sysroot that does not belong to
// THIS toolchain's home, remap it to the equivalent sysroot under the
// compiler's own xpkgs tree.
//
// The predicate used to be "does not exist", which is the wrong axis. A
// developer machine has more than one project-local `.xlings/subos/default`,
// and gcc's baked path can name one of them: it exists, so the remap was
// skipped and every build in an unrelated project inherited another
// project's sysroot. Measured -- a build in mcpp resolved
// `--sysroot=<other-repo>/.xlings/subos/default`.
//
// Existence says nothing about ownership. What matters is whether the path is
// under the same registry as the compiler, and a path that is not gets
// remapped whether or not something happens to be there.
std::optional<std::filesystem::path>
remap_xlings_baked_sysroot(std::string_view reportedPath,
                           const std::filesystem::path& compilerBin);

// Does this sysroot belong to the same registry as the compiler that reported
// it? Callers need this BEFORE deciding whether a usable sysroot is
// acceptable: usability and ownership are independent, and a path can pass the
// first while failing the second.
bool sysroot_is_owned(std::string_view reportedPath,
                      const std::filesystem::path& compilerBin);

// Is this sysroot foreign -- neither this mcpp home's registry nor a tree
// belonging to the project being built?
//
// The hazard is specific and was measured: gcc bakes `--sysroot=<...>/.xlings/
// subos/default` as a STRING at build time, and a developer machine has many
// directories by that name. The baked one therefore frequently EXISTS while
// belonging to an unrelated checkout, and headers silently come from a tree
// this build never declared. remap_xlings_baked_sysroot repairs the case it
// can see; this predicate is what reports the case it cannot.
//
// Both anchors are required. Registry alone would flag every legitimate
// project-local tree; project alone would flag every payload sysroot.
// In a Luban system (`systemRoot`, "/" but for a test) the sysroot `/` is the
// system's own declared root (xlings design 2026-10-21 §3.7).
bool sysroot_is_foreign(const std::filesystem::path& sysroot,
                        const std::filesystem::path& registryRoot,
                        const std::filesystem::path& projectRoot,
                        const std::filesystem::path& systemRoot = "/");

// Parse a Clang .cfg file alongside the compiler binary for --sysroot=.
std::optional<std::filesystem::path>
parse_clang_cfg_sysroot(const std::filesystem::path& compilerBin);

// macOS fallback: use xcrun to discover the SDK path.
std::optional<std::filesystem::path>
probe_macos_sdk_sysroot();

} // namespace mcpp::fallback

module :private;

import mcpp.provider;
import mcpp.provider.select;
import mcpp.toolchain.apple_sdk;
import mcpp.log;

namespace mcpp::fallback {

bool path_is_under(const std::filesystem::path& child,
                   const std::filesystem::path& anchor) {
    if (anchor.empty() || child.empty()) return false;
    auto rel = child.lexically_relative(anchor);
    if (rel.empty()) return false;
    static const std::filesystem::path kUp{".."};
    return *rel.begin() != kUp;
}

std::optional<std::filesystem::path>
remap_xlings_baked_sysroot(std::string_view reportedPath,
                           const std::filesystem::path& compilerBin) {
    if (reportedPath.empty()) return std::nullopt;
    if (!mcpp::provider::layout().is_default_environment(reportedPath)) return std::nullopt;

    auto xpkgsOpt = mcpp::provider::store_of(compilerBin);
    if (xpkgsOpt) {
        // Owned by this toolchain's registry? Then it is the right answer.
        auto registry = mcpp::provider::layout().home_of_store(*xpkgsOpt);
        std::error_code ec;
        const bool inside = path_is_under(
            std::filesystem::path(std::string(reportedPath)), registry);
        if (inside && std::filesystem::exists(std::string(reportedPath), ec))
            return std::nullopt;
    }

    if (auto environment = mcpp::provider::environment_of(compilerBin)) {
        auto registrySysroot = *environment;
        if (std::filesystem::exists(registrySysroot / "usr" / "include"))
            return registrySysroot;
    }
    return std::nullopt;
}

bool sysroot_is_owned(std::string_view reportedPath,
                      const std::filesystem::path& compilerBin) {
    if (reportedPath.empty()) return false;
    auto xpkgs = mcpp::provider::store_of(compilerBin);
    // No registry to compare against -- nothing to contradict, so accept.
    if (!xpkgs) return true;
    return path_is_under(std::filesystem::path(std::string(reportedPath)),
                         mcpp::provider::layout().home_of_store(*xpkgs));
}

bool sysroot_is_foreign(const std::filesystem::path& sysroot,
                        const std::filesystem::path& registryRoot,
                        const std::filesystem::path& projectRoot,
                        const std::filesystem::path& systemRoot) {
    if (sysroot.empty()) return false;
    // A Luban system's own root: its compiler's `/` is the system it is.
    if (sysroot.lexically_normal() == "/" && mcpp::provider::layout().declared_system_root(systemRoot)) return false;
    return !path_is_under(sysroot, registryRoot)
        && !path_is_under(sysroot, projectRoot);
}

std::optional<std::filesystem::path>
parse_clang_cfg_sysroot(const std::filesystem::path& compilerBin) {
    auto stem = compilerBin.stem().string();
    auto cfgPath = compilerBin.parent_path() / (stem + ".cfg");
    if (!std::filesystem::exists(cfgPath)) return std::nullopt;

    std::ifstream ifs(cfgPath);
    std::string line;
    while (std::getline(ifs, line)) {
        constexpr std::string_view prefix = "--sysroot=";
        if (line.starts_with(prefix)) {
            // Trim whitespace
            auto val = std::string(line.substr(prefix.size()));
            while (!val.empty() && (val.back() == '\n' || val.back() == '\r' || val.back() == ' '))
                val.pop_back();
            while (!val.empty() && (val.front() == '\n' || val.front() == '\r' || val.front() == ' '))
                val.erase(val.begin());
            if (!val.empty() && std::filesystem::exists(val))
                return std::filesystem::path(val);
        }
    }
    return std::nullopt;
}

std::optional<std::filesystem::path>
probe_macos_sdk_sysroot() {
    auto sdk = mcpp::toolchain::apple::sdk_path();
    if (sdk) {
        mcpp::log::verbose("probe", std::format("sysroot (macOS SDK): {}", sdk->string()));
    }
    return sdk;
}

} // namespace mcpp::fallback

