// mcpp.provider.runtime_selection — the sole project runtime-selection policy.
//
// This module chooses a name and an owner.  It deliberately does not inspect
// the process environment, xlings' active/current state, the compiler path, or
// dependency manifests.  Those are all ambient or transitive inputs; allowing
// any of them to choose the build OS would make one mcpp.toml mean different
// ABIs in different shells.

export module mcpp.provider.runtime_selection;

import std;
import mcpp.manifest;

export namespace mcpp::provider::runtime {

struct RuntimeSelection {
    // ProjectFile: the SubOS a project file of xlings declares (`[xlings] subos = { path }`, design
    // 2026-12-18 D11), its state where the provider keeps it (`stateRoot`).
    enum class Mode { McppDefault, NamedSubos, ProjectFile } mode = Mode::McppDefault;
    enum class Source { DefaultPolicy, Manifest } source = Source::DefaultPolicy;

    std::string subosName = "default";
    std::filesystem::path ownerRoot;
    // ProjectFile: the declaration (`xlings.toml`, or `xlings.<variant>.toml`), and the directory of
    // the project's state, which the provider decides (mcpp.config.project_file_scope); the
    // environment is its `subos/_`.
    std::filesystem::path declaration;
    std::filesystem::path stateRoot;
};

namespace detail {

bool valid_subos_name(std::string_view name);

} // namespace detail

// `workspaceManifest` is present only when this invocation is a workspace
// build.  Its declaration and root then own the environment even though the
// package manifest later switches to a selected member.  For an independently
// built member, pass nullopt and the member is the root by definition.
std::expected<RuntimeSelection, std::string>
select_runtime(
    const mcpp::manifest::Manifest& projectManifest,
    std::optional<std::reference_wrapper<const mcpp::manifest::Manifest>>
        workspaceManifest,
    const std::filesystem::path& projectRoot,
    const std::filesystem::path& workspaceRoot = {});

} // namespace mcpp::provider::runtime

module :private;

namespace mcpp::provider::runtime::detail {

bool valid_subos_name(std::string_view name) {
    if (name.empty() || name == "." || name == "..") return false;
    for (unsigned char c : name) {
        if (!(std::isalnum(c) || c == '-' || c == '_' || c == '.'))
            return false;
    }
    return true;
}

} // namespace mcpp::provider::runtime::detail

namespace mcpp::provider::runtime {

std::expected<RuntimeSelection, std::string>
select_runtime(
    const mcpp::manifest::Manifest& projectManifest,
    std::optional<std::reference_wrapper<const mcpp::manifest::Manifest>>
        workspaceManifest,
    const std::filesystem::path& projectRoot,
    const std::filesystem::path& workspaceRoot) {
    const auto& owner = workspaceManifest ? workspaceManifest->get()
                                          : projectManifest;

    RuntimeSelection out;
    out.ownerRoot = workspaceManifest && !workspaceRoot.empty()
        ? workspaceRoot : projectRoot;

    if (!owner.xlings.subosDeclared) return out;

    if (!owner.xlings.subosFile.empty()) {
        // Below the owner's directory: the file is the project's, as its manifest is. A root of
        // either kind leaves it: on Windows `/etc/x` and `C:x` are not absolute and are not below it.
        const auto relative = std::filesystem::path(owner.xlings.subosFile).lexically_normal();
        if (relative.has_root_path() || relative.empty() || *relative.begin() == "..")
            return std::unexpected(std::format(
                "[xlings] subos = {{ path = \"{}\" }} names a file outside the project; it names the "
                "project's xlings.toml (or xlings.<name>.toml), relative to {}",
                owner.xlings.subosFile, out.ownerRoot.string()));
        out.mode = RuntimeSelection::Mode::ProjectFile;
        out.source = RuntimeSelection::Source::Manifest;
        out.declaration = (out.ownerRoot / relative).lexically_normal();
        out.subosName = out.declaration.filename().string();
        return out;
    }

    if (!detail::valid_subos_name(owner.xlings.subos)) {
        return std::unexpected(std::format(
            "[xlings].subos must be a non-empty portable name containing only "
            "letters, digits, '.', '_' or '-' (got '{}')",
            owner.xlings.subos));
    }

    out.mode = RuntimeSelection::Mode::NamedSubos;
    out.source = RuntimeSelection::Source::Manifest;
    out.subosName = owner.xlings.subos;
    return out;
}

} // namespace mcpp::provider::runtime

