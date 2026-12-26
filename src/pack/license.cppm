// mcpp.pack.license — selecting and staging a package's license and notice
// files under `share/licenses/<package>/`. One rule serves a program's graph
// and a library package's own tree (SPEC-014 §4.5.1).

export module mcpp.pack.license;

import std;

export namespace mcpp::pack {

// One package's license files: which package it is (its qualified name, the
// directory name under `share/licenses/`), where its root is, and the globs
// `[package] license_files` states or the engine default. `declared` says
// whether the manifest stated them, which decides whether an empty selection
// is a warning or part of the pack's report.
struct LicenseSource {
    std::string                          package;
    std::filesystem::path                root;
    std::vector<std::string>             patterns;
    bool                                 declared = false;
};

// The files `patterns` select under `root`, each with the name it takes in its
// package's license directory: its own file name, or its path below `root`
// where two selected files share a name.
std::vector<std::pair<std::filesystem::path, std::filesystem::path>>
license_files_of(const std::filesystem::path& root,
                 const std::vector<std::string>& patterns);

// Copy the source's license files under `stagingRoot/share/licenses/<package>/`.
// The default set that selects nothing at the root is taken in the one
// directory an index package's archive unpacked into.
// A package with no declaration whose default selects nothing is appended to
// `silent`; a package whose declared globs select nothing is warned about;
// neither stops staging. Returns why a copy failed, or nothing.
std::expected<void, std::string> stage_license_files(
    const LicenseSource& source,
    const std::filesystem::path& stagingRoot,
    std::vector<std::string>& silent);

// Emit the one report line naming packages for which no default license file
// was found (`Licenses none found for ...`), without stopping the pack.
void report_missing_licenses(const std::vector<std::string>& silent);

} // namespace mcpp::pack

module :private;

import mcpp.diag;
import mcpp.manifest;
import mcpp.modgraph.scanner;
import mcpp.ui;
import mcpp.libs.copy;

namespace mcpp::pack {

namespace {

// The one directory of `root`, when what lies beside it is hidden or mcpp's own.
std::optional<std::filesystem::path> archive_directory(const std::filesystem::path& root) {
    std::optional<std::filesystem::path> only;
    std::error_code ec;
    for (auto const& e : std::filesystem::directory_iterator(root, ec)) {
        const auto name = e.path().filename();
        if (name.native().starts_with('.') || name == "mcpp.toml" || name == "mcpp_generated") continue;
        if (only || !e.is_directory(ec)) return std::nullopt;
        only = e.path();
    }
    return only;
}

} // namespace

std::vector<std::pair<std::filesystem::path, std::filesystem::path>>
license_files_of(const std::filesystem::path& root,
                 const std::vector<std::string>& patterns)
{
    std::vector<std::filesystem::path> files;
    std::set<std::filesystem::path> seen;
    for (auto const& g : patterns)
        for (auto const& f : mcpp::modgraph::expand_glob(root, g))
            if (seen.insert(f.lexically_normal()).second) files.push_back(f.lexically_normal());
    std::map<std::string, int> names;
    for (auto const& f : files) ++names[f.filename().string()];
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> out;
    for (auto const& f : files)
        out.push_back({f, names[f.filename().string()] > 1 ? f.lexically_relative(root) : f.filename()});
    return out;
}

std::expected<void, std::string> stage_license_files(
    const LicenseSource& source,
    const std::filesystem::path& stagingRoot,
    std::vector<std::string>& silent)
{
    namespace fs = std::filesystem;
    auto files = license_files_of(source.root, source.patterns);
    if (files.empty() && !source.declared)
        if (auto inner = archive_directory(source.root)) files = license_files_of(*inner, source.patterns);
    if (files.empty()) {
        if (source.declared)
            mcpp::diag::warning("pack", std::format(
                "{}: license_files selects no file under {}",
                source.package, source.root.generic_string()));
        else
            silent.push_back(source.package);
        return {};
    }
    std::error_code ec;
    for (auto const& [from, name] : files) {
        const auto to = stagingRoot / "share" / "licenses" / source.package / name;
        fs::create_directories(to.parent_path(), ec);
        ec = mcpp::libs::copy::file(from, to);
        if (ec) return std::unexpected(std::format(
            "cannot stage the license file {}: {}", from.string(), ec.message()));
    }
    return {};
}

void report_missing_licenses(const std::vector<std::string>& silent)
{
    if (silent.empty()) return;
    std::string names;
    for (auto const& n : silent) names += (names.empty() ? "" : ", ") + n;
    mcpp::ui::info("Licenses", std::format(
        "none found for {} (no license_files, and no {} at the root)",
        names, mcpp::manifest::default_license_files().front()));
}

} // namespace mcpp::pack
