// mcpp.compat.registry_statement — the indexes of a registry an earlier mcpp stated.
//
// Engine-internal compatibility (src/compat/): since 2026.12.20.1, for a registry whose indexes an
// mcpp before it wrote into the provider's configuration and recorded nowhere of its own; removed
// from 2027.3. The statement of this mcpp is recorded beside the registry (`.mcpp-registry.json`)
// on every load of the configuration, so a registry this mcpp opened once is no longer read here:
// what remains is one another mcpp home made and this one borrows.

export module mcpp.compat.registry_statement;

import std;

export namespace mcpp::compat {

struct StatedIndex {
    std::string name;
    std::string dir;     // as written: absolute, or relative to the registry
    std::string store;
};

// The `index_repos` rows of `<registry>/.xlings.json`, name, `dir` and `store`; empty when the file
// is not there or states none.
std::vector<StatedIndex> registry_index_repos(const std::filesystem::path& registry);

} // namespace mcpp::compat

module :private;

import nlohmann.json;

namespace mcpp::compat {

std::vector<StatedIndex> registry_index_repos(const std::filesystem::path& registry) {
    std::vector<StatedIndex> out;
    std::ifstream in(registry / ".xlings.json");  // provider-boundary-ok: an earlier mcpp's statement, read once
    if (!in) return out;
    const auto j = nlohmann::json::parse(in, nullptr, false);
    if (!j.is_object() || !j.contains("index_repos") || !j["index_repos"].is_array()) return out;
    for (const auto& e : j["index_repos"])
        if (e.is_object() && e.contains("name") && e["name"].is_string())
            out.push_back({e["name"].get<std::string>(), e.value("dir", std::string{}), e.value("store", std::string{})});
    return out;
}

} // namespace mcpp::compat
