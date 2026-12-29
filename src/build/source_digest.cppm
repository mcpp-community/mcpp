// mcpp.build.source_digest — the content digest of a package's source tree,
// recomputed only where a file's size or modification time moved (mcpp#797).
//
// A build program depends on every source of the packages in its graph,
// headers a module unit includes among them, and for a `path` package those
// can change without its name or version changing. Its identity therefore
// holds the digest of each such tree (R6: hashing only the interface file left
// an edited header unseen, and the program was neither rebuilt nor rerun).
//
// Hashing every file on every build is what checking one host module entry
// used to cost (52 ms for a one-file package, measured). The digest is a
// function of the contents, and a file whose `(size, mtime)` is what the
// previous walk recorded is taken to have the contents recorded with it --
// ninja's own assumption. A file whose stat moved is read again, so a touched
// file whose bytes did not change leaves the digest as it was.
//
// A RACILY CLEAN FILE IS READ AGAIN (git's rule). A file written in the same
// timestamp tick as the walk that recorded it can be written again in that
// tick with the same size, and its stat does not move. A row whose mtime is
// not at least `kSettled` older than the walk that recorded it is therefore
// recorded without a hash, and the next walk reads the file.
//
// WHAT IS WALKED. Every regular file below the root, except `target`, `.git`
// and `.mcpp`, the compile database the engine writes beside a project's
// manifest (`compile_commands.json`), and a subdirectory holding its own
// `mcpp.toml`: that is another package (a workspace member), with its own
// digest where something depends on it (SPEC-004 §10.1). What the package's
// manifest names is its own wherever it lies: a source or a directory of
// headers this walk does not reach, outside the root or in another package's
// directory, is read with the tree (mcpp#1169).
//
// A LINK TO A DIRECTORY is followed below a directory of headers, where a
// compiler follows it, and nowhere else: a package's directory may hold a link
// to anything, a data set or another disk among it. What a compile reads
// through any other link is not of the digest; the record of what a build read
// names it (the tool store's `Inputs`, a build program's `reads`).
//
// TWO NAMES FOR ONE TREE. `content` is every file with its bytes. `shape` is
// every file's name, and the bytes of each but the C and C++ sources and
// headers: such a file changes a build only through a compile that read it,
// which the compile's record names, and any other file may be read by any step.
// Equal shapes with equal reads are one build (mcpp#1174).
//
// ONE IDENTITY FOR A TREE WITHOUT A VERSION (mcpp#974). The build programs'
// identity, the tool store's key and the dependency cache's key all name a
// `path` package by this digest: a content, not a time, so an edit and its
// reversal return to the same key, and two checkouts of the same sources --
// a CI run after another -- are one entry.
//
// THE ROWS FILE IS SHARED. Two preparations may walk one tree at once (two
// projects that reach it), so each writes its rows under a name of its own and
// renames it over the file.

export module mcpp.build.source_digest;

import std;
import mcpp.manifest;
import mcpp.source_kind;

export namespace mcpp::build {

// WHAT A PACKAGE'S MANIFEST NAMES, on every target and with every feature:
// the files its source lists and its programs' `main` select, and its
// directories of headers. They are inputs of the package wherever they lie.
// The one answer for the digest below and for the check of a recorded build
// (mcpp.build.execute). An absolute entry is not of it: a build program's
// file, or a directory of the machine.
std::vector<std::filesystem::path> named_sources(const std::filesystem::path& root,
                                                 const mcpp::manifest::Manifest& manifest);
std::vector<std::filesystem::path> named_header_directories(const std::filesystem::path& root,
                                                            const mcpp::manifest::Manifest& manifest);
// Both.
std::vector<std::filesystem::path> named_paths(const std::filesystem::path& root,
                                               const mcpp::manifest::Manifest& manifest);

struct TreeDigest {
    std::string content, shape;
};

// The digest of the tree below `root`, and of the files and directories `named`
// that the tree does not hold. `statCache` is where the previous walk's
// `(path, size, mtime, hash)` rows are kept; it is read when present and
// rewritten when anything moved. An unreadable cache is a cold walk.
// `extensions` is the package's own table, by which `shape` tells its sources.
TreeDigest source_tree_digest(const std::filesystem::path& root,
                              const std::filesystem::path& statCache,
                              std::span<const std::filesystem::path> named = {},
                              const mcpp::ExtensionTable& extensions = mcpp::extension_table_for({}));

} // namespace mcpp::build

module :private;

import mcpp.libs.path_identity;
import mcpp.toolchain.fingerprint;   // hash_file / hash_string
import mcpp.modgraph.scanner;        // select_sources, expand_dir_glob
import mcpplibs.os.fs;

namespace mcpp::build {

namespace fs = std::filesystem;

namespace {

// Coarser than the timestamp granularity of every file system mcpp builds on
// (FAT's is two seconds).
constexpr auto kSettled = std::chrono::seconds(3);

struct Row {
    std::uintmax_t size = 0;
    long long      mtime = 0;
    std::string    hash;
};

std::string utf8(const fs::path& p) {
    const auto u = p.generic_u8string();
    return std::string(reinterpret_cast<const char*>(u.data()), u.size());
}

std::map<std::string, Row> read_cache(const fs::path& file) {
    std::map<std::string, Row> rows;
    std::ifstream in(file, std::ios::binary);
    std::string line;
    if (!std::getline(in, line) || line != "mcpp-source-digest-v1") return rows;
    while (std::getline(in, line)) {
        // path \t size \t mtime \t hash
        const auto a = line.find('\t');
        const auto b = a == std::string::npos ? a : line.find('\t', a + 1);
        const auto c = b == std::string::npos ? b : line.find('\t', b + 1);
        if (c == std::string::npos) continue;
        Row r;
        std::from_chars(line.data() + a + 1, line.data() + b, r.size);
        std::from_chars(line.data() + b + 1, line.data() + c, r.mtime);
        r.hash = line.substr(c + 1);
        rows.emplace(line.substr(0, a), std::move(r));
    }
    return rows;
}

// Whether the link to a directory `link` names one the walk that began at
// `start` is in: following it would walk that directory again, without end.
bool leads_back(const fs::path& link, const fs::path& start) {
    const auto to = mcpp::libs::path_identity::object(link);
    if (!to) return true;
    for (auto at = link.parent_path();; at = at.parent_path()) {
        if (mcpp::libs::path_identity::object(at) == to) return true;
        if (at == start || at == at.parent_path()) return false;
    }
}

}  // namespace

std::vector<fs::path> named_sources(const fs::path& root, const mcpp::manifest::Manifest& m) {
    std::vector<fs::path> out;
    const auto add = [&](const std::vector<std::string>& globs) {
        out.append_range(mcpp::modgraph::select_sources(root, globs, /*literals=*/false));
    };
    add(m.modules.sources);
    for (auto const& [feature, globs] : m.buildConfig.featureSources) add(globs);
    for (auto const& row : m.conditionalConfigs) add(row.inputs.sources);
    for (auto const& target : m.targets)
        if (!target.main.empty()) add({target.main});
    return out;
}

std::vector<fs::path> named_header_directories(const fs::path& root, const mcpp::manifest::Manifest& m) {
    std::vector<fs::path> out;
    const auto add = [&](auto const& entries) {
        for (const fs::path entry : entries)
            if (entry.is_relative())
                out.append_range(mcpp::modgraph::expand_dir_glob(root, entry.generic_string()));
    };
    add(m.buildConfig.includeDirs);
    add(m.buildConfig.includeDirsAfter);
    for (auto const& [feature, entries] : m.buildConfig.featureIncludeDirs) add(entries);
    for (auto const& row : m.conditionalConfigs) {
        add(row.inputs.includeDirs);
        add(row.inputs.includeDirsAfter);
    }
    return out;
}

std::vector<fs::path> named_paths(const fs::path& root, const mcpp::manifest::Manifest& m) {
    auto out = named_sources(root, m);
    out.append_range(named_header_directories(root, m));
    return out;
}

TreeDigest source_tree_digest(const fs::path& root, const fs::path& statCache, std::span<const fs::path> named,
                              const mcpp::ExtensionTable& extensions) {
    const auto previous = read_cache(statCache);
    const auto base = root.lexically_normal();
    std::map<std::string, Row> now;
    std::set<fs::path> entered, links;   // the directories walked; the links to one that were not followed
    bool moved = false;
    std::error_code ec;

    const auto read = [&](const fs::directory_entry& file) {
        const auto at = file.path().lexically_normal();
        const auto below = at.lexically_relative(base);
        const auto rel = utf8(below.empty() ? at : below);   // empty: on another drive
        if (now.contains(rel)) return;
        std::error_code tec;
        Row r;
        r.size = file.file_size(tec);
        r.mtime = static_cast<long long>(
            file.last_write_time(tec).time_since_epoch().count());
        if (auto p = previous.find(rel); p != previous.end() && !p->second.hash.empty()
                                         && p->second.size == r.size && p->second.mtime == r.mtime) {
            r.hash = p->second.hash;
        } else {
            r.hash = mcpp::toolchain::hash_file(file.path());
            moved = true;
        }
        now.emplace(rel, std::move(r));
    };
    const auto walk = [&](const fs::path& directory, bool follow) {
        entered.insert(directory.lexically_normal());
        auto options = fs::directory_options::skip_permission_denied;
        if (follow) options |= fs::directory_options::follow_directory_symlink;
        fs::recursive_directory_iterator it(directory, options, ec);
        for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            std::error_code tec;
            if (it->is_directory(tec)) {
                const auto name = utf8(it->path().filename());
                const bool link = it->symlink_status(tec).type() != fs::file_type::directory;
                if (name == "target" || name == ".git" || name == ".mcpp"
                    || fs::exists(it->path() / "mcpp.toml", tec) || (link && follow && leads_back(it->path(), directory)))
                    it.disable_recursion_pending();
                else if (link && !follow) {
                    it.disable_recursion_pending();
                    links.insert(it->path().lexically_normal());
                } else
                    entered.insert(it->path().lexically_normal());
                continue;
            }
            if (it->is_regular_file(tec) && it->path().filename() != "compile_commands.json") read(*it);
        }
    };
    walk(root, /*follow=*/false);
    for (auto const& path : named) {
        std::error_code tec;
        const fs::directory_entry entry(path, tec);
        if (entry.is_regular_file(tec)) read(entry);
        if (!entry.is_directory(tec)) continue;
        const auto directory = path.lexically_normal();
        if (!entered.contains(directory)) { walk(directory, /*follow=*/true); continue; }
        const auto below = links;   // `walk` adds none, and takes none
        for (auto const& link : below)
            if (!entered.contains(link) && mcpplibs::os::fs::within(link, directory) && !leads_back(link, directory))
                walk(link, /*follow=*/true);
    }
    if (now.size() != previous.size()) moved = true;

    std::string content, shape;
    for (auto const& [rel, r] : now) {
        content += std::format("{}\t{}\n", rel, r.hash);
        const bool compiled = mcpp::affects_graph_shape(mcpp::classify(mcpplibs::os::fs::from_utf8(rel), extensions));
        shape += std::format("{}\t{}\n", rel, compiled ? std::string_view{} : std::string_view(r.hash));
    }
    const TreeDigest digest{mcpp::toolchain::hash_string(content), mcpp::toolchain::hash_string(shape)};

    // The rows a later walk may trust: those settled before this one.
    const auto settled = static_cast<long long>(
        (fs::file_time_type::clock::now() - kSettled).time_since_epoch().count());
    for (auto& [rel, r] : now)
        if (r.mtime > settled) { r.hash.clear(); moved = true; }

    if (moved && !statCache.empty()) {
        fs::create_directories(statCache.parent_path(), ec);
        const auto tmp = std::format("{}.{:016x}.tmp", statCache.string(),
                                     (static_cast<std::uint64_t>(std::random_device{}()) << 32)
                                         ^ static_cast<std::uint64_t>(std::random_device{}()));
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out << "mcpp-source-digest-v1\n";
            for (auto const& [rel, r] : now)
                out << std::format("{}\t{}\t{}\t{}\n", rel, r.size, r.mtime, r.hash);
        }
        fs::rename(tmp, statCache, ec);
        if (ec) fs::remove(tmp, ec);
    }
    return digest;
}

}  // namespace mcpp::build
