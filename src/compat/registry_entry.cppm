// mcpp.compat.registry_entry — the xlings program an earlier mcpp placed in its registry.
//
// Engine-internal compatibility (src/compat/): since 2026.12.20.1, for a registry an mcpp before it
// made, whose entry was the xlings program that mcpp fetched (`<registry>/bin/xlings`). Once the
// registry's entry is the pinned okrun (design 2026-12-18 D3), nothing of this mcpp starts that
// program, and every name an environment of the registry provides is a link to okrun; the program
// is removed then, and only then. Removed from 2027.3.

export module mcpp.compat.registry_entry;

import std;

export namespace mcpp::compat {

// Removes the xlings program from `<registry>/bin`; whether one was there.
bool retire_registry_entry(const std::filesystem::path& registry);

} // namespace mcpp::compat

module :private;

namespace mcpp::compat {

bool retire_registry_entry(const std::filesystem::path& registry) {
    bool removed = false;
    for (const auto* name : {"xlings", "xlings.exe"}) {
        std::error_code ec;
        removed = std::filesystem::remove(registry / "bin" / name, ec) || removed;
    }
    return removed;
}

} // namespace mcpp::compat
