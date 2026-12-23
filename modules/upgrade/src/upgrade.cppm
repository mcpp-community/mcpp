// mcpp.upgrade -- see mcpp.toml for what this package is.
export module mcpp.upgrade;

import std;

export namespace mcpp::upgrade {

// The command every diagnostic and the notice name for a newer mcpp.
std::string_view command();

// How an mcpp program reached this machine.
enum class Channel { xlings, development, nix, homebrew, pypi, system, bundle, unknown };

struct Install {
    Channel channel = Channel::unknown;
    // xlings: the home whose store holds the package (`<home>/data/xpkgs/xim-x-mcpp/<version>/`).
    std::filesystem::path home;
};

// The channel of the program file `exe`, by its path alone: a package of an xlings home's store; a
// build under a `target/` directory; the Nix store; a Homebrew cellar; a Python package's
// directory; a system location (`/usr`, `/opt/mcpp`, which the AUR package uses); a tree of its
// own (`<root>/bin/mcpp`, or an image at `<root>/lib/<arch>/`), which the bundle's install script
// unpacks; else none of these.
Install install_of(const std::filesystem::path& exe);

// The channel as a sentence names it.
std::string_view describe(Channel c);

// The command that installs xlings on a host of this kind: its quick installer.
std::string_view xlings_install_command(bool windows);

// The xlings programs of `home`, in the order a self update tries them: its environment's, then
// its entry's.
std::vector<std::filesystem::path> home_xlings(const std::filesystem::path& home, bool windows);

// Whether the xlings that answered `--version` with `said` keeps a package at the version its home declares when it is
// asked to update it: `install` writes the version it resolved into the declaration, and before 2026.12.23.1 `update`
// ended with success and changed nothing. False where `said` holds no version.
bool keeps_declared(std::string_view said);

// Whether the text of a project's xlings declaration (`xlings.toml`, `.xlings.json`) names mcpp:
// the project chooses its version, and no newer release is told to it.
bool declaration_names_mcpp(std::string_view text);
// Whether the declaration of the project of xlings at `dir` (`xlings.toml`, else its earlier name
// `.xlings.json`) names mcpp.
bool project_names_mcpp(const std::filesystem::path& dir);

// What the notice last said, and when (seconds since the epoch; 0: not known).
struct Said {
    std::string version;
    std::int64_t at = 0;
};

// The record at `file`; none when it is absent or cannot be read.
std::optional<Said> read_said(const std::filesystem::path& file);
// Replaces the record through a temporary and a rename; false when it cannot be written.
bool write_said(const std::filesystem::path& file, const Said& said);

// How long one version is not told again.
inline constexpr std::int64_t kRepeatSeconds = 7 * 24 * 3600;

// Whether `latest` is told to an mcpp at `current`: it is newer than `current`, and newer than
// what was last said, or it is what was last said and a week has passed or when is not known.
bool due(std::string_view current, std::string_view latest, const std::optional<Said>& said,
         std::int64_t now);

// This process synced the provider's package index: the notice reads only what a run fetched.
void note_index_synced();
bool index_synced();

} // namespace mcpp::upgrade

module :private;

import nlohmann.json;
import mcpp.version_req;

namespace mcpp::upgrade {

namespace {

namespace fs = std::filesystem;

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The path's names, lower-cased, from the root down; the root's own name is dropped.
std::vector<std::string> names_of(const fs::path& p) {
    std::vector<std::string> out;
    for (const auto& part : p.relative_path()) out.push_back(lower(part.string()));
    return out;
}

bool newer(std::string_view a, std::string_view b) {
    const auto x = mcpp::version_req::parse_version(a);
    const auto y = mcpp::version_req::parse_version(b);
    return x && y && *x > *y;
}

std::atomic<bool> g_synced{false};

}  // namespace

std::string_view command() { return "mcpp self update"; }

Install install_of(const fs::path& given) {
    // A Windows path read where `\` separates nothing: an image runs on every system with one path
    // type, whose separator is `/`, and the runner hands it the file as Windows spells it.
    auto spelled = given.generic_string();
    std::ranges::replace(spelled, '\\', '/');
    const fs::path exe = spelled;
    const auto names = names_of(exe);
    // `<home>/data/xpkgs/xim-x-mcpp/<version>/...`: the store of an xlings home, whose home is the
    // spelling before those names. Not a root joined to the names: an ok image's `root_path` of
    // `C:/Users` is `/`, and the home lost its drive (SPEC-020 §2.5, mcpp#1120).
    static constexpr std::string_view store = "/data/xpkgs/xim-x-mcpp/";
    if (const auto at = lower(spelled).find(store); at != std::string::npos && spelled.size() > at + store.size())
        return {Channel::xlings, fs::path(at == 0 ? std::string("/") : spelled.substr(0, at))};
    const auto has = [&](std::string_view name) { return std::ranges::find(names, name) != names.end(); };
    if (has("target")) return {Channel::development, {}};
    if (names.size() > 1 && names[0] == "nix" && names[1] == "store") return {Channel::nix, {}};
    if (has("cellar") || has("homebrew") || has("linuxbrew")) return {Channel::homebrew, {}};
    if (has("site-packages") || has("dist-packages")) return {Channel::pypi, {}};
    if (!names.empty() && (names[0] == "usr" || (names.size() > 1 && names[0] == "opt" && names[1] == "mcpp")))
        return {Channel::system, {}};
    const auto dir = exe.parent_path();
    if (lower(dir.filename().string()) == "bin" || lower(dir.parent_path().filename().string()) == "lib")
        return {Channel::bundle, {}};
    return {Channel::unknown, {}};
}

std::string_view describe(Channel c) {
    switch (c) {
        case Channel::xlings:      return "xlings";
        case Channel::development: return "a development build";
        case Channel::nix:         return "Nix";
        case Channel::homebrew:    return "Homebrew";
        case Channel::pypi:        return "PyPI";
        case Channel::system:      return "a system package (a distribution's, or the AUR's)";
        case Channel::bundle:      return "the release bundle's install script";
        case Channel::unknown:     return "an installation of its own";
    }
    return "an installation of its own";
}

std::string_view xlings_install_command(bool windows) {
    return windows
        ? "irm https://raw.githubusercontent.com/openxlings/xlings/main/tools/other/quick_install.ps1 | iex"
        : "curl -fsSL https://raw.githubusercontent.com/openxlings/xlings/main/tools/other/quick_install.sh | bash";
}

std::vector<fs::path> home_xlings(const fs::path& home, bool windows) {
    const std::string name = windows ? "xlings.exe" : "xlings";
    return {home / "subos" / "current" / "bin" / name, home / "bin" / name};
}

bool keeps_declared(std::string_view said) {
    std::istringstream lines{std::string(said)};
    for (std::string line; std::getline(lines, line);) {   // `xlings 2026.12.22.2`, after what it may have to tell
        std::istringstream words{line};
        std::string name, version;
        if (words >> name >> version && name == "xlings") return newer("2026.12.23.1", version);
    }
    return false;
}

bool declaration_names_mcpp(std::string_view text) {
    // A key of a table (`mcpp = "..."`, `"xim:mcpp" = ...`) or of an object (`"mcpp": "..."`).
    static const std::regex key(R"((^|[\s"':{,])mcpp["']?\s*[=:])");
    return std::regex_search(text.begin(), text.end(), key);
}

bool project_names_mcpp(const fs::path& dir) {
    for (const char* name : {"xlings.toml", ".xlings.json"}) {
        std::ifstream in(dir / name, std::ios::binary);
        if (!in) continue;
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        return declaration_names_mcpp(text);
    }
    return false;
}

std::optional<Said> read_said(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    const auto doc = nlohmann::json::parse(in, nullptr, false);
    if (!doc.is_object() || !doc.contains("update") || !doc["update"].is_object()) return std::nullopt;
    const auto& u = doc["update"];
    Said s;
    if (u.contains("version") && u["version"].is_string()) s.version = u["version"].get<std::string>();
    if (u.contains("said") && u["said"].is_number_integer()) s.at = u["said"].get<std::int64_t>();
    if (s.version.empty()) return std::nullopt;
    return s;
}

bool write_said(const fs::path& file, const Said& said) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    auto doc = nlohmann::json::object();
    if (std::ifstream in(file, std::ios::binary); in)
        if (auto old = nlohmann::json::parse(in, nullptr, false); old.is_object()) doc = std::move(old);
    doc["update"] = {{"version", said.version}, {"said", said.at}};
    auto tmp = file;
    tmp += std::format(".{}.tmp", std::chrono::steady_clock::now().time_since_epoch().count());
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << doc.dump(2) << '\n';
        if (!out) { fs::remove(tmp, ec); return false; }
    }
    fs::rename(tmp, file, ec);
    if (ec) fs::remove(tmp, ec);
    return !ec;
}

bool due(std::string_view current, std::string_view latest, const std::optional<Said>& said,
         std::int64_t now) {
    if (!newer(latest, current)) return false;
    if (!said || newer(latest, said->version)) return true;
    if (latest != said->version) return false;   // older than what was said: that one was the news
    return said->at <= 0 || now - said->at >= kRepeatSeconds || now < said->at;
}

void note_index_synced() { g_synced.store(true, std::memory_order_relaxed); }
bool index_synced() { return g_synced.load(std::memory_order_relaxed); }

} // namespace mcpp::upgrade
