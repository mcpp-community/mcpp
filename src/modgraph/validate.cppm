// mcpp.modgraph.validate — naming/lint + topology checks.

export module mcpp.modgraph.validate;

import std;
import mcpp.manifest;
import mcpp.modgraph.graph;

export namespace mcpp::modgraph {

struct ValidateError {
    std::filesystem::path           path;        // optional
    std::string                     message;
};

struct ValidateReport {
    std::vector<ValidateError>      errors;
    std::vector<ValidateError>      warnings;
    std::vector<std::size_t>        topoOrder;  // valid only if errors empty
    bool ok() const { return errors.empty(); }
};

ValidateReport validate(const Graph&                    g,
                        const mcpp::manifest::Manifest& manifest);

// Same as `validate` plus a project-root path used to verify that the
// lib-root convention file actually exists on disk. Pass an empty path
// to disable the on-disk check (used by unit tests that build a Graph
// in memory without writing source files).
ValidateReport validate(const Graph&                    g,
                        const mcpp::manifest::Manifest& manifest,
                        const std::filesystem::path&    projectRoot);

bool is_public_package_name(std::string_view name);
bool is_forbidden_top_module(std::string_view name);

} // namespace mcpp::modgraph

module :private;

import mcpp.modgraph.scanner;
import mcpp.source_kind;
import mcpp.modgraph.library_interface;

namespace mcpp::modgraph {

bool is_public_package_name(std::string_view name) {
    return name.find('.') != std::string_view::npos;
}

bool is_forbidden_top_module(std::string_view name) {
    static constexpr std::string_view blacklist[] = {
        "core", "util", "common", "std", "detail", "internal", "base"
    };
    // top = before first '.'
    auto p = name.find('.');
    auto top = (p == std::string_view::npos) ? name : name.substr(0, p);
    for (auto b : blacklist) if (top == b) return true;
    return false;
}

ValidateReport validate(const Graph&                    g,
                        const mcpp::manifest::Manifest& manifest)
{
    return validate(g, manifest, /*projectRoot=*/{});
}

ValidateReport validate(const Graph&                    g,
                        const mcpp::manifest::Manifest& manifest,
                        const std::filesystem::path&    projectRoot)
{
    ValidateReport r;
    // The name the scan records on the package's own units: the graph holds every package's.
    const auto unitsName = manifest.package.namespace_.empty()
        ? manifest.package.name
        : manifest.package.namespace_ + "." + manifest.package.name;

    // 1. Naming: public packages' exported modules must be prefixed by package name,
    //    and the top-level segment must not be in the forbidden list (for public pkgs).
    //
    // Each SourceUnit carries its OWN package name (set by the scanner) so this
    // works transparently for multi-package builds (path deps): each unit is
    // validated against its own manifest's package name, not the primary's.
    // 0.0.10+: module naming is the library author's choice. The build tool
    // no longer enforces that module names must be prefixed by the package
    // name. Only the forbidden-top-level-name check is retained to avoid
    // collisions with well-known module names (std, core, etc.).
    for (auto& u : g.units) {
        if (!u.provides) continue;
        const auto& m = u.provides->logicalName;
        auto base = m.substr(0, m.find(':'));      // strip partition suffix

        // Another build system's library chose its own names.
        if (u.kind != mcpp::SourceKind::PrebuiltInterface && is_forbidden_top_module(base)) {
            r.errors.push_back({u.path,
                std::format("module '{}' uses a forbidden top-level name (core/util/common/...)", m)});
        }
    }

    // 2. `[modules] exports` (a Form B descriptor's `modules`) is an
    //    ASSERTION about the package's public modules (mcpp#797, SPEC-008):
    //    the interface root and what it re-exports, or, with no root, every
    //    exported module. Only the primary manifest's package is checked --
    //    a dependency's assertion is its own build's to check.
    if (!manifest.modules.exports_.empty()) {
        std::set<std::string> declared(manifest.modules.exports_.begin(),
                                       manifest.modules.exports_.end());
        const auto iface = library_interface(g, manifest, projectRoot, unitsName, {});
        for (auto& m : iface.publicModules) {
            if (!declared.contains(m)) {
                r.errors.push_back({{},
                    std::format("module '{}' is a public module of this package but not listed "
                                "in [modules].exports", m)});
            }
        }
        if (manifest.modules.strict) {
            for (auto& m : declared) {
                if (!iface.publicModules.contains(m)) {
                    r.errors.push_back({{},
                        std::format("module '{}' declared in [modules].exports but not a public "
                                    "module of this package (strict)", m)});
                }
            }
        }
    }

    // 2.5 Lib-root convention (M5.x+).
    //
    // For projects that ship a `kind = "lib"` target, check that the
    // lib-root file exists. The lib root is either `[lib].path` (explicit
    // override) or `src/<package-tail>.cppm` (default convention).
    //
    // 0.0.10+: the module name exported by the lib root is NOT required
    // to match [package].namespace + name. The library author decides
    // the module name; the build tool auto-detects it via the scanner.
    // Only structural correctness is enforced (file exists, no partition).
    //
    // Pure-binary projects (mcpp itself, scaffolded `mcpp new`) skip this
    // check — they have no lib-root concept.
    if (mcpp::manifest::has_lib_target(manifest)) {
        // PROBING when there is a tree to probe: the convention offers one
        // candidate per declared module extension, and checking only the
        // `.cppm` one warns that an `.ixx` project's lib root is missing when
        // it is right there.
        auto lib_root_rel = projectRoot.empty()
            ? mcpp::manifest::resolve_lib_root_path(manifest)
            : mcpp::manifest::resolve_lib_root_path(manifest, projectRoot);
        const bool was_explicit = !manifest.lib.path.empty();

        // On-disk existence check (skipped when projectRoot is empty —
        // unit tests can build Graphs in memory without writing files).
        if (!projectRoot.empty()) {
            auto lib_root_abs = lib_root_rel.is_absolute()
                ? lib_root_rel
                : (projectRoot / lib_root_rel);
            std::error_code ec;
            const bool exists = std::filesystem::exists(lib_root_abs, ec);
            if (!exists) {
                if (was_explicit) {
                    r.errors.push_back({lib_root_rel, std::format(
                        "[lib].path '{}' does not exist", lib_root_rel.string())});
                } else if (std::ranges::any_of(g.units, [&](auto const& u) {
                               return u.packageName == unitsName && u.provides.has_value();
                           })) {
                    // THE PREDICATE ABOVE IS `has_lib_target` — "does this
                    // produce a library" — and the property this warning is
                    // about is "is this a C++ MODULE library". They came apart
                    // the moment the index grew source-built C packages
                    // (mcpp#533): `[targets.x] kind = "shared"` over a tree of
                    // `.c` files warned that `src/<name>.cppm` was missing, and
                    // a C library has no lib root to miss. Worse, the warning
                    // is emitted while validating a DEPENDENCY, so one such
                    // package printed it in every consumer's build.
                    //
                    // A package with no module interface of its own has no lib
                    // root by construction, whatever its dependencies export:
                    // a plugin, or a library of plain sources that imports
                    // modules. One that has some, but not the conventional one,
                    // is the case the warning exists for and still gets it.
                    // SPEC-008 W1 (#734 E6): the consequence is stated,
                    // because the reader of this property is `mcpp pack`,
                    // not this build. The first line keeps its words.
                    r.warnings.push_back({lib_root_rel, std::format(
                        "lib target without conventional lib root '{}'\n"
                        "  impact: `mcpp pack` publishes this library without a module "
                        "interface\n"
                        "  help: add '{}' re-exporting the public modules with "
                        "`export import`, or set [lib].path; a library that "
                        "publishes headers only can ignore this",
                        lib_root_rel.string(), lib_root_rel.string())});
                }
            }
        }

        // If the lib-root file is in the graph, verify it exports a
        // primary module (not a partition). The actual module name is
        // the library author's choice — no name-matching enforced.
        const mcpp::modgraph::SourceUnit* lib_unit = nullptr;
        for (auto& u : g.units) {
            // The file as written: a unit built for it (SPEC-019 §5) is the
            // lib root when its source is.
            const auto& file = u.written();
            if (u.provides == std::nullopt && !u.writtenAs.empty()) continue;
            auto u_rel = file.is_absolute() && !projectRoot.empty()
                ? std::filesystem::relative(file, projectRoot)
                : file;
            if (u_rel == lib_root_rel || file == lib_root_rel) {
                lib_unit = &u;
                break;
            }
        }
        if (lib_unit) {
            if (!lib_unit->provides) {
                r.errors.push_back({lib_unit->path, std::format(
                    "lib root '{}' must declare `export module <name>;`",
                    lib_root_rel.string())});
            } else {
                const auto& m = lib_unit->provides->logicalName;
                if (m.find(':') != std::string::npos) {
                    r.errors.push_back({lib_unit->path, std::format(
                        "lib root '{}' exports a partition '{}' — "
                        "must be a primary module (no `:partition` suffix)",
                        lib_root_rel.string(), m)});
                }
            }
        }
    }

    // 3. Topology
    auto topo = topo_sort(g);
    if (!topo) {
        // The cycle is now the actual ring `topo_sort` walked (mcpp.graph),
        // not merely the units it could not order, so the message can name
        // the path rather than an unordered set of suspects.
        std::string ring;
        bool first = true;
        for (auto i : topo.error().cycle) {
            if (i >= g.units.size()) continue;
            if (!first) ring += " -> ";
            first = false;
            ring += g.units[i].path.string();
        }
        r.errors.push_back({{},
            std::format("circular module dependency: {}", ring)});
    } else {
        r.topoOrder = std::move(*topo);
    }

    return r;
}

} // namespace mcpp::modgraph
