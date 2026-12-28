// mcpp.build.target_layout — the shape of a project's `target/`, in one place.
//
//   target/
//   ├── <target>/<profile>/      the products: what people, scripts and debuggers name
//   ├── dist/                    what `mcpp pack` writes
//   └── .build/<key>/            the engine's: one directory for each configuration
//
// The product path is a function of the request, the target and the profile
// (design 2026-12-28 §2.3): it does not state the compiler, the flags or the
// level of `[build] reproducibility`. The key names a configuration, and
// neither it nor what lies below it is a promise to anyone but the engine.
//
// Until 2026.12.27.3 a configuration was `target/<target>/<key>/`, products and
// intermediate files together. Such a directory is found here too, so that a
// build takes it over and the sweeps collect it.
export module mcpp.build.target_layout;

import std;

export namespace mcpp::build::target_layout {

// `target/.build/<key>`, the directory of the configuration `key` names.
std::filesystem::path configuration(const std::filesystem::path& target, std::string_view key);

// Whether `name` has the form of a configuration's key: sixteen lower-case
// hexadecimal digits.
bool is_key(std::string_view name);

// Every configuration's directory below `target`, those an earlier mcpp wrote
// (`<target>/<key>`) included, in the order of their paths.
std::vector<std::filesystem::path> configurations(const std::filesystem::path& target);

// `target/<target name>/<profile>`, relative to the project's root.
std::filesystem::path products(std::string_view triple, std::string_view profile);

} // namespace mcpp::build::target_layout

module :private;

namespace mcpp::build::target_layout {

namespace fs = std::filesystem;

namespace {
constexpr std::string_view kConfigurations = ".build";

void collect(const fs::path& below, std::vector<fs::path>& out) {
    std::error_code ec;
    for (fs::directory_iterator it(below, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code dec;
        if (it->is_directory(dec) && is_key(it->path().filename().string())) out.push_back(it->path());
    }
}
} // namespace

fs::path configuration(const fs::path& target, std::string_view key) {
    return target / kConfigurations / key;
}

bool is_key(std::string_view name) {
    return name.size() == 16 && std::ranges::all_of(name, [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

std::vector<fs::path> configurations(const fs::path& target) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(target, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code dec;
        const auto name = it->path().filename();
        if (!it->is_directory(dec)) continue;
        // `.build-mcpp` and the engine's other directories hold no configuration.
        if (name.native().starts_with(fs::path(".").native()) && name != kConfigurations) continue;
        collect(it->path(), out);
    }
    std::ranges::sort(out);
    return out;
}

fs::path products(std::string_view triple, std::string_view profile) {
    return fs::path("target") / triple / profile;
}

} // namespace mcpp::build::target_layout
