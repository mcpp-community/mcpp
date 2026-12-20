// mcpp.compat.project_environment — a project's environment as an earlier mcpp described it.
//
// Engine-internal compatibility (src/compat/): since 2026.12.20.1, for a project whose
// `.mcpp/.xlings.json` an mcpp before it generated; removed from 2027.3.
//
// The file was mcpp's own, derived from mcpp.toml on every build, and the declaration that replaces
// it is `.mcpp/xlings.toml` (design 2026-12-18 §5.7). It is removed before that is written, so the
// provider never reads two declarations of one project. The state beside it is the provider's and
// stays; the payloads are in the store, so the next provisioning installs nothing again.

export module mcpp.compat.project_environment;

import std;

export namespace mcpp::compat {

// Removes `<dotMcpp>/.xlings.json` when an earlier mcpp generated it (it states `index_repos` or
// the environment's keys and no `projectScope`). Whether one was removed.
bool retire_project_xlings_json(const std::filesystem::path& dotMcpp);

} // namespace mcpp::compat

module :private;

namespace mcpp::compat {

bool retire_project_xlings_json(const std::filesystem::path& dotMcpp) {
    std::error_code ec;
    const auto file = dotMcpp / ".xlings.json";  // provider-boundary-ok: the file an earlier mcpp wrote, retired
    if (!std::filesystem::is_regular_file(file, ec)) return false;
    // Only the file mcpp wrote: it always carried `"lang": "en"` beside `index_repos`.
    std::ifstream in(file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    in.close();
    if (text.find("\"index_repos\"") == std::string::npos || text.find("\"lang\": \"en\"") == std::string::npos)
        return false;
    return std::filesystem::remove(file, ec);
}

} // namespace mcpp::compat
