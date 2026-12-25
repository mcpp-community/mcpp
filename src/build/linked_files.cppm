// mcpp.build.linked_files — the library files a package's link statement
// names, found as the linker finds them.
//
// A package states what a consumer links in two spellings: `ldflags` (`-L`,
// `-l`, `-l:<file>`, or a file by path) and the neutral `link_library_dirs` +
// `libraries`. Two questions need the files those words come to: which of a
// prebuilt package's artifacts this build links (design 2026-12-25, M7), and
// which shared images a dependency carries into a link that has no run path
// (M19).

export module mcpp.build.linked_files;

import std;
import mcpp.manifest;

export namespace mcpp::build {

// The existing files that the link statement of `m`, a package rooted at
// `root`, names: in the order it names them, each once. A name no search
// directory of the package holds (a system library) is not listed.
std::vector<std::filesystem::path>
linked_files(const mcpp::manifest::Manifest& m, const std::filesystem::path& root);

// The name `-l` finds a library file by: without the `lib` prefix and the
// suffix (`libx.a`, `x.lib` and `libx.dll.a` are all `x`).
std::string library_stem(const std::filesystem::path& file);

// Whether `-l<name>` finds the library `file` in a directory it is searched for
// in. A platform that names its shared libraries another way (`libx.okso`) has
// them linked by file.
bool found_by_name(std::string_view file, const std::string& name);

// What `-l` takes for the shared library at `file`: its name where that finds
// the library, the name of the import library beside a DLL of the MSVC ABI
// (`<stem>.lib`), and `:<file>` otherwise (`libx.okso`; a MinGW DLL, whose
// import library a `-static` link does not look for).
std::string link_word(const std::filesystem::path& file);

} // namespace mcpp::build

module :private;

namespace mcpp::build {

namespace {

// The files `-l<name>` may resolve to, in the order a linker tries them.
std::array<std::string, 6> candidates(const std::string& name) {
    return {"lib" + name + ".dll.a", name + ".lib", "lib" + name + ".so",
            "lib" + name + ".dylib", "lib" + name + ".tbd", "lib" + name + ".a"};
}

std::optional<std::filesystem::path>
first_in(const std::vector<std::filesystem::path>& dirs, std::span<const std::string> names) {
    std::error_code ec;
    for (auto const& dir : dirs)
        for (auto const& name : names)
            if (std::filesystem::is_regular_file(dir / name, ec)) return (dir / name).lexically_normal();
    return std::nullopt;
}

} // namespace

std::vector<std::filesystem::path>
linked_files(const mcpp::manifest::Manifest& m, const std::filesystem::path& root) {
    auto at_root = [&](const std::filesystem::path& p) {
        return (p.is_absolute() ? p : root / p).lexically_normal();
    };
    std::vector<std::filesystem::path> dirs;
    std::vector<std::string> names;   // as `-l` takes them, `:<file>` included
    std::vector<std::string> paths;   // a file named by path
    const auto words = mcpp::manifest::flag_words(m.buildConfig.ldflags);
    for (std::size_t i = 0; i < words.size(); ++i) {
        std::string_view w = words[i];
        if (w.starts_with("-Wl,")) w.remove_prefix(4);
        if ((w == "-L" || w == "-l") && i + 1 < words.size()) {
            if (w == "-L") dirs.push_back(at_root(words[++i]));
            else names.push_back(words[++i]);
        } else if (w.starts_with("-L")) {
            dirs.push_back(at_root(std::string(w.substr(2))));
        } else if (w.starts_with("/LIBPATH:")) {
            dirs.push_back(at_root(std::string(w.substr(9))));
        } else if (w.starts_with("-l")) {
            names.emplace_back(w.substr(2));
        } else if (!w.starts_with('-')) {
            paths.emplace_back(w);
        }
    }
    for (auto const& dir : m.runtimeConfig.linkIntent.linkLibraryDirs) dirs.push_back(at_root(dir));
    for (auto const& library : m.runtimeConfig.linkIntent.libraries) {
        const std::filesystem::path as_path(library);
        if (library.starts_with('-')) continue;
        if (as_path.has_parent_path() || as_path.has_extension()) paths.push_back(library);
        else names.push_back(library);
    }

    std::vector<std::filesystem::path> out;
    std::error_code ec;
    auto add = [&](const std::filesystem::path& p) {
        if (std::ranges::find(out, p) == out.end()) out.push_back(p);
    };
    for (auto const& p : paths)
        if (std::filesystem::is_regular_file(at_root(p), ec)) add(at_root(p));
    for (auto const& name : names) {
        if (name.empty()) continue;
        if (name.starts_with(':')) {
            const std::array<std::string, 1> exact{name.substr(1)};
            if (auto found = first_in(dirs, exact)) add(*found);
        } else {
            const auto tried = candidates(name);
            if (auto found = first_in(dirs, tried)) add(*found);
        }
    }
    return out;
}

bool found_by_name(std::string_view file, const std::string& name) {
    return std::ranges::contains(candidates(name), file);
}

std::string link_word(const std::filesystem::path& file) {
    const auto own = file.filename().string();
    if (const auto name = library_stem(file); found_by_name(own, name)) return name;
    std::error_code ec;
    if (const auto stem = file.stem().string(); std::filesystem::is_regular_file(file.parent_path() / (stem + ".lib"), ec))
        return stem;
    return ":" + own;
}

std::string library_stem(const std::filesystem::path& file) {
    auto name = file.filename().string();
    for (std::string_view suffix : {".dll.a", ".lib", ".a", ".so", ".dylib", ".tbd", ".dll"}) {
        if (name.ends_with(suffix)) {
            name.resize(name.size() - suffix.size());
            break;
        }
    }
    if (name.starts_with("lib")) name.erase(0, 3);
    return name;
}

} // namespace mcpp::build
