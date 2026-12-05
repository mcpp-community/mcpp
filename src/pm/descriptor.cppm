// mcpp.pm.descriptor — the manifest a descriptor states (SPEC-001 §3.5).
//
// A descriptor's `mcpp` field has two forms. The pointer form,
// `mcpp = "<glob>"`, says the payload carries its manifest: the glob is
// relative to the version directory and matches exactly one `mcpp.toml`, whose
// directory is the package's root; with no field the two conventional places
// are tried. The inline form, `mcpp = { ... }`, says the payload carries none
// and the table is the manifest.
//
// Six places read the field, each with a branch of its own on its kind, and
// the writer (`mcpp publish`) wrote a table that named a manifest inside the
// payload: a third form none of the six read (mcpp#960). The forms are decided
// here once, so a reader asks for the manifest and its root, and a reader that
// needs only one of them cannot disagree with another about which form it met.
export module mcpp.pm.descriptor;

import std;
import mcpp.manifest;
import mcpp.toolchain.platform;

export namespace mcpp::pm {

struct DescriptorManifest {
    enum class Form { Pointer, Inline };
    Form form = Form::Pointer;
    // The package's root: the directory of the manifest the pointer names, or
    // the version directory of an inline descriptor.
    std::filesystem::path packageRoot;
    // Pointer: the manifest inside the payload. The caller loads it, since
    // what a manifest inherits depends on where the caller found the package.
    std::filesystem::path manifestPath;
    // Inline: the table, read as a manifest for `platform`.
    std::optional<mcpp::manifest::Manifest> manifest;
};

// Whether the field is the inline form. The one question a reader may ask
// before a payload exists: an inline descriptor states its dependencies in the
// index, and a pointer one states them in a manifest not yet fetched.
bool descriptor_is_inline(std::string_view lua);

// Whether the payload at `versionDir` holds what the descriptor names: asked
// of an installed payload before it is used, since one that does not goes back
// to the provider. A pointer is answered by any match --- two matches are a
// descriptor's error, reported when the manifest is read, and reinstalling
// does not repair them.
bool descriptor_payload_present(std::string_view lua, const std::filesystem::path& versionDir,
                                std::string_view name, std::string_view version,
                                const mcpp::toolchain::platform::PlatformKey& platform);

// The manifest `lua` states for the payload installed at `versionDir`. The
// error names what was looked for and where, without the package's name: the
// caller says whose descriptor it is.
std::expected<DescriptorManifest, std::string>
descriptor_manifest(std::string_view lua, const std::filesystem::path& versionDir,
                    std::string_view name, std::string_view version,
                    const mcpp::toolchain::platform::PlatformKey& platform);

} // namespace mcpp::pm

module :private;

import mcpp.modgraph.scanner;   // expand_glob

// mcpp.pm.descriptor --- the two forms of a descriptor's `mcpp` field, decided
// once (SPEC-001 §3.5).
//
// An implementation unit: with these definitions in the interface, GCC 16.1
// ended with an internal error (a segmentation fault) at every import of a
// module that reaches it (`import mcpp.cli;` in src/main.cpp).

namespace mcpp::pm {

bool descriptor_is_inline(std::string_view lua) {
    return mcpp::manifest::extract_mcpp_field(lua).kind == mcpp::manifest::McppField::TableBody;
}

bool descriptor_payload_present(std::string_view lua, const std::filesystem::path& versionDir,
                                std::string_view name, std::string_view version,
                                const mcpp::toolchain::platform::PlatformKey& platform) {
    const auto field = mcpp::manifest::extract_mcpp_field(lua);
    if (field.kind == mcpp::manifest::McppField::StringPath)
        return !mcpp::modgraph::expand_glob(versionDir, field.value).empty();
    if (field.kind == mcpp::manifest::McppField::TableBody) {
        auto inlined = mcpp::manifest::synthesize_from_xpkg_lua(lua, name, version, platform);
        if (!inlined) return false;
        for (auto const& [generatedPath, _] : inlined->buildConfig.generatedFiles)
            if (!generatedPath.empty()) return true;
        for (auto const& glob : inlined->modules.sources) {
            if (!glob.empty() && glob.front() == '!') continue;
            if (!mcpp::modgraph::expand_glob(versionDir, glob).empty()) return true;
        }
        return false;
    }
    for (auto pattern : { "mcpp.toml", "*/mcpp.toml" })
        if (!mcpp::modgraph::expand_glob(versionDir, pattern).empty()) return true;
    return false;
}

std::expected<DescriptorManifest, std::string>
descriptor_manifest(std::string_view lua, const std::filesystem::path& versionDir,
                    std::string_view name, std::string_view version,
                    const mcpp::toolchain::platform::PlatformKey& platform) {
    const auto field = mcpp::manifest::extract_mcpp_field(lua);
    DescriptorManifest out;
    if (field.kind == mcpp::manifest::McppField::TableBody) {
        auto inlined = mcpp::manifest::synthesize_from_xpkg_lua(lua, name, version, platform);
        if (!inlined) return std::unexpected(inlined.error().format());
        out.form = DescriptorManifest::Form::Inline;
        out.packageRoot = versionDir;
        out.manifest = std::move(*inlined);
        return out;
    }
    std::vector<std::filesystem::path> matches;
    if (field.kind == mcpp::manifest::McppField::StringPath) {
        matches = mcpp::modgraph::expand_glob(versionDir, field.value);
        if (matches.empty()) return std::unexpected(std::format(
            "mcpp pointer '{}' did not match any file under '{}'", field.value, versionDir.string()));
        if (matches.size() > 1) return std::unexpected(std::format(
            "mcpp pointer '{}' matched {} files under '{}' (expected exactly one)",
            field.value, matches.size(), versionDir.string()));
    } else {
        for (auto pattern : { "mcpp.toml", "*/mcpp.toml" }) {
            matches = mcpp::modgraph::expand_glob(versionDir, pattern);
            if (!matches.empty()) break;
        }
        // The directory searched is named: a version directory that belongs to
        // another package reads the same as a descriptor without the field,
        // and only the path tells the two apart.
        if (matches.empty()) return std::unexpected(std::format(
            "the index entry has no `mcpp = ...` field, and no mcpp.toml was found at "
            "'{}/mcpp.toml' or '{}/*/mcpp.toml'. A payload that carries its manifest is named by "
            "`mcpp = \"<glob>\"`; one that carries none states it inline, `mcpp = {{ sources = ... }}`. "
            "(If that directory belongs to a different package, the install resolved the wrong "
            "version directory.)", versionDir.string(), versionDir.string()));
        if (matches.size() > 1) return std::unexpected(std::format(
            "the default mcpp.toml lookup matched {} files under '{}'; name one with `mcpp = \"<glob>\"`",
            matches.size(), versionDir.string()));
    }
    out.form = DescriptorManifest::Form::Pointer;
    out.manifestPath = matches.front();
    out.packageRoot = out.manifestPath.parent_path();
    return out;
}

}  // namespace mcpp::pm
