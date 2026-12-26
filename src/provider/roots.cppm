// mcpp.provider.roots — the payloads mcpp holds in its home's store, as roots
// (xlings' store-roots specification; design 2026-11-22 §3.11).
//
// mcpp wires store paths into its builds, and the provider's collection
// deletes a payload nothing references. A root is the reference mcpp states:
// a link `<roots>/<store-name>@<version>` to the payload, in the directory the
// provider gives mcpp. A build registers a root for each payload of the store
// its graph names, by replacing the link, so that the link's own time is the
// payload's last use; `mcpp cache gc --older-than` removes the roots unused for
// longer, and the provider's collection does the rest. The collection has one
// implementation, the provider's; when a root goes is mcpp's.

export module mcpp.provider.roots;

import std;

export namespace mcpp::provider::roots {

// The owner name mcpp's roots are kept under.
inline constexpr std::string_view kOwner = "mcpp";

// The home store's payloads that `text` names (a build graph's text, its
// escapes undone), each once, as `<store-name>/<version>`.
std::vector<std::string> named_in(std::string_view text);

// How the host compares names: whether `\` separates components as `/` does,
// and whether letters compare without regard to case.
struct NameRules {
    bool backslashSeparates = false;
    bool caseInsensitive = false;
};

// The payloads of `store` that `text` names, as above: the store is found as
// `rules` compare names, and the two components are read as the text spells
// them.
std::vector<std::string> named_in(std::string_view text, const std::filesystem::path& store, NameRules rules);

// Hold the payloads of the build in `outputDir`: with `graphText`, the ones
// it names, recorded in `roots.list` beside it; without, the ones the record
// names (a build that reuses its graph). Each root is registered or renewed.
// A root that cannot be made is reported once (`store/roots`): the build goes
// on, and the provider's collection may delete what it uses.
void hold(const std::filesystem::path& outputDir, std::optional<std::string_view> graphText = {});

// Register or renew a root for each `<store-name>/<version>`, or for each
// payload directory of the home store.
void use(const std::vector<std::string>& payloads);
void use_dirs(const std::vector<std::filesystem::path>& payloadDirs);

// THE HOME'S FORMAT STEP: a home that has no roots yet gets one for every
// payload its store holds, dated now, before its first collection. Once per
// home, and idempotent: the roots directory is published whole. Whether the
// home has its roots directory afterwards (a store that does not exist needs
// none, and answers true).
bool seed();

struct Root {
    std::string name;            // `<store-name>@<version>`
    std::int64_t lastUse = 0;    // seconds since the epoch; 0: unknown
};

// Makes `root` a link to the directory `target`, with the time of now. Any number of programs may renew one root at
// once: one renewed by another meanwhile is renewed, and nothing stays beside it.
std::expected<void, std::string> renew(const std::filesystem::path& target, const std::filesystem::path& root);

// The roots last used more than `olderThan` seconds ago, removed unless
// `dryRun`.
std::vector<Root> expire(std::int64_t olderThan, bool dryRun);

// What builds that were cut left beside the roots of `directory`, an owner's: the names that begin with a dot, made
// more than an hour ago, and a seeding of the owner that was never published. A link among them holds its payload as
// a root does, and no build renews it. Removed unless `dryRun`; how many there were.
std::size_t sweep(const std::filesystem::path& directory, bool dryRun);
std::size_t sweep(bool dryRun);

} // namespace mcpp::provider::roots

module :private;

import mcpp.provider;
import mcpp.provider.select;
import mcpp.diag;
import mcpplibs.os.error;
import mcpplibs.os.fs;
import mcpplibs.os.platform;

namespace mcpp::provider::roots {

namespace fs = std::filesystem;

namespace {

std::optional<fs::path> store() {
    auto s = mcpp::provider::home_store();
    if (!s || s->empty()) return std::nullopt;
    return s;
}

fs::path directory(const fs::path& store) { return mcpp::provider::layout().roots_of(store, kOwner); }

// A store name and a version are one path component each, of these bytes.
bool component_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_' || c == '+'
           || c == '@';
}

std::string unescape_ninja(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '$' && i + 1 < text.size()
            && (text[i + 1] == ':' || text[i + 1] == ' ' || text[i + 1] == '$')) {
            out.push_back(text[++i]);
            continue;
        }
        out.push_back(text[i]);
    }
    return out;
}

// `<store-name>/<version>` at `at`, or empty.
std::string payload_at(std::string_view text, std::size_t at) {
    std::string parts[2];
    for (auto& part : parts) {
        while (at < text.size() && component_char(text[at])) part.push_back(text[at++]);
        if (part.empty() || part == "." || part == "..") return {};
        if (&part == &parts[0] && (at >= text.size() || (text[at] != '/' && text[at] != '\\'))) return {};
        ++at;
    }
    return parts[0] + "/" + parts[1];
}

void report_once(std::string_view why) {
    static std::once_flag once;
    std::call_once(once, [&] {
        mcpp::diag::degraded("store/roots", std::format("the store's roots of this build were not registered: {}", why),
                             "the provider's collection (`mcpp cache gc`) may remove a payload this build uses; "
                             "the next build installs it again");
    });
}

std::int64_t seconds_of(std::uint64_t ns) { return static_cast<std::int64_t>(ns / 1'000'000'000ull); }

// A path as UTF-8 text, for a name shown or written to `roots.list`: never
// narrowed through the code page (a store name is one component the walk read).
std::string utf8_of(const fs::path& p) {
    const auto u8 = p.generic_u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}
fs::path path_of(std::string_view utf8) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

// The payload `<store>/<storeName>/<version>` as its two components, or
// nothing when `payload` is not a directory two levels below the store.
std::optional<std::pair<fs::path, fs::path>> components_of(const fs::path& store, const fs::path& payload) {
    const auto rel = payload.lexically_normal().lexically_relative(store.lexically_normal());
    if (std::distance(rel.begin(), rel.end()) != 2 || *rel.begin() == "..") return std::nullopt;
    return std::pair{ *rel.begin(), *std::next(rel.begin()) };
}

// What the root of one payload names: relative to the owner's directory, as the
// specification recommends, which survives a move of the home.
fs::path target_of(const fs::path& store, const fs::path& dir, const fs::path& storeName, const fs::path& version) {
    return store.lexically_relative(dir) / storeName / version;
}

fs::path root_name(const fs::path& storeName, const fs::path& version) {
    auto name = storeName;
    name += "@";
    name += version;
    return name;
}

} // namespace

std::vector<std::string> named_in(std::string_view text) {
    const auto s = store();
    if (!s) return {};
    // The host's rules as mcpplibs.os reads them, asked when mcpp runs (an ok
    // image runs on several systems).
    const NameRules rules{
        .backslashSeparates = mcpplibs::os::fs::generic("a\\b") == "a/b",
        .caseInsensitive = mcpplibs::os::conventions().case_insensitive_names,
    };
    return named_in(text, *s, rules);
}

std::vector<std::string> named_in(std::string_view text, const fs::path& store, NameRules rules) {
    std::vector<std::string> out;
    const auto plain = unescape_ninja(text);
    // ONE STORE HAS SEVERAL SPELLINGS IN ONE GRAPH where `\` separates. mcpp as
    // an ok image on Windows keeps the reused home as the machine's xlings
    // names it (`C:\Users\...\.xlings`) and joins `/data/xpkgs` to it, while
    // the graph names the toolchain `C:/Users/.../.xlings/data/xpkgs/...`: no
    // root was registered (ci-reuse, windows-2025, 2026-12-20). The store is
    // looked for as the host compares names; folding keeps every byte's
    // offset, so the payload is read from the graph's own text.
    const auto fold = [rules](std::string t) {
        for (auto& c : t) {
            if (rules.backslashSeparates && c == '\\') c = '/';
            else if (rules.caseInsensitive && c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return t;
    };
    const auto searched = fold(plain);
    std::set<std::string> seen;
    // The graph's text is UTF-8 (2026.11.19.1); the store is named in it with
    // either separator.
    const auto native = store.u8string();
    const std::string nativeText(reinterpret_cast<const char*>(native.data()), native.size());
    for (const auto& prefix : {fold(utf8_of(store) + "/"),
                               fold(nativeText + std::string(1, static_cast<char>(fs::path::preferred_separator)))}) {
        for (auto at = searched.find(prefix); at != std::string::npos; at = searched.find(prefix, at + prefix.size())) {
            auto p = payload_at(plain, at + prefix.size());
            if (!p.empty() && seen.insert(p).second) out.push_back(std::move(p));
        }
    }
    return out;
}

std::expected<void, std::string> renew(const fs::path& target, const fs::path& root) {
    // Made under a temporary name and renamed over the root, so that its own time is now (xlings, store roots §2).
    // Windows refuses a rename over a directory's link (measured: `permission denied` on every build after the
    // first): there the root is moved aside under a name of this program's own, and the link put in its place.
    auto staged = root.parent_path() / ".";
    staged += root.filename();
    staged += std::format(".{:08x}", std::random_device{}());
    auto aside = staged;
    aside += ".before";
    const auto began = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    if (auto made = mcpplibs::os::fs::create_link(target, staged, true); !made)
        return std::unexpected(made.error().message());
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    auto pause = std::chrono::milliseconds{1};
    std::error_code ec;
    std::expected<void, std::string> out;
    for (;;) {
        auto placed = mcpplibs::os::fs::rename(staged, root);
        if (!placed) {
            fs::rename(root, aside, ec);
            placed = mcpplibs::os::fs::place(staged, root);
            if (!placed) fs::rename(aside, root, ec);
            fs::remove(aside, ec);
        }
        if (placed) break;
        // Another program's root of now is what this one was to make.
        if (const auto there = mcpplibs::os::fs::stamp_of(root, false); there && seconds_of(there->modified_ns) >= began) break;
        if (std::chrono::steady_clock::now() + pause > deadline) {
            out = std::unexpected(placed.error().message());
            break;
        }
        std::this_thread::sleep_for(pause);
        pause = std::min(pause * 2, std::chrono::milliseconds{50});
    }
    fs::remove(staged, ec);
    return out;
}

// One thread renews at a time: the legs of a build name the same payloads.
static std::mutex g_renewing;

void use(const std::vector<std::string>& payloads) {
    const auto s = store();
    if (!s || payloads.empty()) return;
    const std::lock_guard one(g_renewing);
    const auto dir = directory(*s);
    std::error_code ec;
    fs::create_directories(dir, ec);
    for (const auto& p : payloads) {
        const auto parts = components_of(*s, *s / path_of(p));
        if (!parts || !fs::is_directory(*s / path_of(p), ec)) continue;
        const auto name = root_name(parts->first, parts->second);
        if (auto renewed = renew(target_of(*s, dir, parts->first, parts->second), dir / name); !renewed) {
            report_once(renewed.error());
            return;
        }
    }
}

void use_dirs(const std::vector<fs::path>& payloadDirs) {
    const auto s = store();
    if (!s) return;
    std::vector<std::string> payloads;
    for (const auto& d : payloadDirs)
        if (auto parts = components_of(*s, d)) payloads.push_back(utf8_of(parts->first / parts->second));
    use(payloads);
}

void hold(const fs::path& outputDir, std::optional<std::string_view> graphText) {
    const auto list = outputDir / "roots.list";
    std::vector<std::string> payloads;
    if (graphText) {
        payloads = named_in(*graphText);
        std::string text;
        for (const auto& p : payloads) text += p + "\n";   // UTF-8, as the graph's text
        std::error_code ec;
        fs::create_directories(outputDir, ec);
        std::ofstream(list, std::ios::binary | std::ios::trunc) << text;
    } else {
        std::ifstream in(list, std::ios::binary);
        for (std::string line; std::getline(in, line);)
            if (!line.empty()) payloads.push_back(line);
    }
    use(payloads);
}

bool seed() {
    const auto s = store();
    if (!s) return true;
    const auto dir = directory(*s);
    std::error_code ec;
    if (fs::exists(dir, ec) || !fs::is_directory(*s, ec)) return true;
    // Published whole: the payloads' roots in a directory of this process's
    // own, renamed to the owner's directory. Another process that seeds at the
    // same time loses the rename and removes its copy; either copy is complete.
    const auto staged = dir.parent_path() / std::format(".{}.seeding.{:08x}", kOwner, std::random_device{}());
    fs::create_directories(staged, ec);
    if (ec) { report_once(ec.message()); return false; }
    for (const auto& e : mcpp::provider::layout().entries(*s)) {
        const auto parts = components_of(*s, e.dir);
        if (!parts) continue;
        if (auto made = mcpplibs::os::fs::create_link(target_of(*s, dir, parts->first, parts->second),
                                                      staged / root_name(parts->first, parts->second), true); !made) {
            fs::remove_all(staged, ec);
            report_once(made.error().message());
            return false;
        }
    }
    if (!mcpplibs::os::fs::rename(staged, dir, false)) fs::remove_all(staged, ec);
    return fs::is_directory(dir, ec);
}

std::vector<Root> expire(std::int64_t olderThan, bool dryRun) {
    std::vector<Root> out;
    const auto s = store();
    if (!s) return out;
    const auto dir = directory(*s);
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    std::error_code ec;
    for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator{}; it.increment(ec)) {
        const auto name = utf8_of(it->path().filename());
        // A root is a link (a junction on a Windows volume without symbolic
        // links); a file or a directory here is not one.
        if (name.starts_with(".") || !mcpplibs::os::fs::read_link(it->path())) continue;
        // The link's own time, not its payload's: the time mcpp last used it.
        const auto st = mcpplibs::os::fs::stamp_of(it->path(), false);
        if (!st) continue;
        const auto last = seconds_of(st->modified_ns);
        if (now - last <= olderThan) continue;
        if (!dryRun) {
            std::error_code rec;
            fs::remove(it->path(), rec);
            if (rec) continue;
        }
        out.push_back({name, last});
    }
    std::ranges::sort(out, {}, &Root::name);
    return out;
}

std::size_t sweep(const fs::path& directory, bool dryRun) {
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto seeding = "." + utf8_of(directory.filename()) + ".seeding.";
    std::vector<fs::path> left;
    for (const auto& [where, prefix] : {std::pair{directory, std::string(".")}, {directory.parent_path(), seeding}}) {
        std::error_code ec;
        for (auto it = fs::directory_iterator(where, ec); !ec && it != fs::directory_iterator{}; it.increment(ec)) {
            const auto made = mcpplibs::os::fs::stamp_of(it->path(), false);
            if (utf8_of(it->path().filename()).starts_with(prefix) && made && now - seconds_of(made->modified_ns) > 3600)
                left.push_back(it->path());
        }
    }
    if (dryRun) return left.size();
    // Each as a name, and never through a link: what a link reaches is the store's. The directories among them, a
    // seeding and one the library measured the volume in, hold links and files alone.
    return static_cast<std::size_t>(std::ranges::count_if(left, [&](const fs::path& at) {
        const auto name = utf8_of(at.filename());
        std::error_code ec;
        if (name.starts_with(seeding) || name.starts_with(".os-measure-"))
            for (const auto& entry : fs::directory_iterator(at, ec)) {
                std::error_code one;
                fs::remove(entry.path(), one);
            }
        return fs::remove(at, ec);
    }));
}

std::size_t sweep(bool dryRun) {
    const auto s = store();
    return s ? sweep(directory(*s), dryRun) : 0;
}

} // namespace mcpp::provider::roots
