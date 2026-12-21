// mcpp.build.roots — the directories a build lies beneath, named once (SPEC-020 §8).
//
// A path of a build lies beneath one of a few roots: the home, a store, the toolchain, its
// base, the build directory, a package. The `trim_paths` map renamed them and the link's
// hermetic check allowed them, each from a list of its own, and the two lists disagreed: the
// check knew the compiler's store and, through a link the driver followed, an upstream's,
// where the map knew every store of the home. The table names each root once -- its kind,
// its address (SPEC-020 §2) and the name an output gives it -- and both read it.

export module mcpp.build.roots;

import std;
import mcpp.modgraph.scanner;     // PackageRoot
import mcpp.toolchain.model;

export namespace mcpp::build::roots {

enum class Kind { home, store, toolchain, base, output, package };

struct Root {
    Kind                  kind;
    std::filesystem::path path;   // the address, absolute and lexically normal
    std::string           name;   // `/mcpp/home`, `/mcpp/store`, ..., `<name>@<version>`
};

// The roots of a build, each once (a later root a path already names is not added): the home,
// every store, the toolchain, its base when one is stated, the build directory, and each
// package `keep` marks -- every package when `keep` is empty. `/` is never a root.
std::vector<Root> of_build(const std::vector<mcpp::modgraph::PackageRoot>& packages,
                           const mcpp::toolchain::Toolchain& tc,
                           const std::filesystem::path& outputDir,
                           const std::vector<std::filesystem::path>& storeRoots,
                           const std::vector<char>& keep = {});

// The addresses of the roots of one kind, in the table's order.
std::vector<std::filesystem::path> paths(const std::vector<Root>& roots, Kind kind);

} // namespace mcpp::build::roots

module :private;

import mcpp.home;

namespace mcpp::build::roots {

std::vector<Root> of_build(const std::vector<mcpp::modgraph::PackageRoot>& packages,
                           const mcpp::toolchain::Toolchain& tc,
                           const std::filesystem::path& outputDir,
                           const std::vector<std::filesystem::path>& storeRoots,
                           const std::vector<char>& keep) {
    std::vector<Root> out;
    auto add = [&](Kind kind, std::filesystem::path from, std::string name) {
        if (from.empty() || !from.is_absolute()) return;
        from = from.lexically_normal();
        while (from.has_relative_path() && from.filename().empty()) from = from.parent_path();
        // Never a root itself (`/`, `D:/`): a root is its own parent, whose `root_path` an ok image
        // answers as `/` for `D:/` (SPEC-020 §2.5, mcpp#1120).
        if (from.parent_path() == from) return;
        if (std::ranges::any_of(out, [&](auto const& r) { return r.path == from; })) return;
        out.push_back({kind, std::move(from), std::move(name)});
    };
    add(Kind::home, mcpp::home::root(), "/mcpp/home");
    for (auto const& s : storeRoots) add(Kind::store, s, "/mcpp/store");
    add(Kind::toolchain, tc.localRoot.empty() ? tc.binaryPath.parent_path().parent_path()
                                              : std::filesystem::path(tc.localRoot), "/mcpp/toolchain");
    if (tc.base.stated()) add(Kind::base, tc.base.root, "/mcpp/sysroot");
    add(Kind::output, outputDir, "/mcpp/build");
    for (std::size_t i = 0; i < packages.size(); ++i) {
        auto const& p = packages[i];
        if (!keep.empty() && (i >= keep.size() || !keep[i])) continue;
        if (!p.manifest.package.name.empty())
            add(Kind::package, p.root, std::format("{}@{}", p.manifest.package.name,
                                                   p.manifest.package.version.empty() ? std::string("0")
                                                                                      : p.manifest.package.version));
    }
    return out;
}

std::vector<std::filesystem::path> paths(const std::vector<Root>& roots, Kind kind) {
    std::vector<std::filesystem::path> out;
    for (auto const& r : roots)
        if (r.kind == kind) out.push_back(r.path);
    return out;
}

} // namespace mcpp::build::roots
