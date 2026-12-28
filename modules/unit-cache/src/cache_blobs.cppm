// mcpp.build.cache_blobs -- one copy of each payload of the build cache, by its content (mcpp#1153).
//
// Two entries whose keys differ often hold the same bytes: a package under two sets of features,
// a unit whose manifest moved while its object did not. 26 % of a cache of 5 GiB was such copies.
// The bytes of an entry never change once it is published, so its file can be one more name of a
// blob, `blob/<shard>/<hash>-<size>` beside the entries. A blob no entry names is removed.
//
// SHARING NEVER DECIDES AN ANSWER. The name of a blob says where equal bytes may be, and the bytes
// are compared before a file is replaced: a hash two contents have, or a blob a disk damaged,
// leaves the file as it was. So does a volume without links, or one whose links are used up.
//
// AN ENTRY'S RECORDS ARE NOT SHARED. A use sets the time of `entry.json`, `manifest.tsv` and
// `std-module.json`, and a time belongs to the file, whatever its name: it would be a use of every
// entry that has those bytes.
export module mcpp.build.cache_blobs;

import std;

export namespace mcpp::build::cache_blobs {

// A smaller file is left as it is: it saves less than the block a volume allots.
inline constexpr std::uintmax_t kLeast = 4096;

// The files of `entry` named in `files`, each made a name of the blob that holds its bytes. A
// name that is no file is passed over.
void share(const std::filesystem::path& root, const std::filesystem::path& entry, std::span<const std::string> files);

// The payloads of an entry written before there were blobs. False: `until` came first, and what
// is left is for another time; a file that has another name already is not read again.
bool share_tree(const std::filesystem::path& root, const std::filesystem::path& entry,
                std::chrono::steady_clock::time_point until);

// The directory of the blobs.
std::filesystem::path directory(const std::filesystem::path& root);

// Removes the blobs that have no other name.
void collect(const std::filesystem::path& root);

}  // namespace mcpp::build::cache_blobs

module :private;

import mcpp.toolchain.fingerprint;   // hash_file

namespace fs = std::filesystem;

namespace mcpp::build::cache_blobs {

namespace {

constexpr std::array<std::string_view, 3> kRecords{"entry.json", "manifest.tsv", "std-module.json"};

bool same_bytes(const fs::path& a, const fs::path& b) {
    std::ifstream x(a, std::ios::binary), y(b, std::ios::binary);
    std::array<char, 64 * 1024> p{}, q{};
    while (x && y) {
        x.read(p.data(), p.size());
        y.read(q.data(), q.size());
        if (x.gcount() != y.gcount() || !std::equal(p.begin(), p.begin() + x.gcount(), q.begin())) return false;
    }
    return x.eof() && y.eof();
}

void share_file(const fs::path& root, const fs::path& file) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec || size < kLeast) return;
    const auto hash = mcpp::toolchain::hash_file(file);
    const auto blob = directory(root) / hash.substr(0, 2) / std::format("{}-{}", hash.substr(2), size);
    if (!fs::exists(blob, ec)) {
        fs::create_directories(blob.parent_path(), ec);
        fs::create_hard_link(file, blob, ec);
        if (!ec || !fs::exists(blob, ec)) return;   // the first with these bytes, or no links here
    }
    if (fs::equivalent(file, blob, ec) || !same_bytes(file, blob)) return;
    // Linked beside the file and renamed onto it: a reader finds one of the two.
    auto beside = file;
    beside += std::format(".sharing-{:x}", std::random_device{}());
    fs::create_hard_link(blob, beside, ec);
    if (ec) return;
    fs::rename(beside, file, ec);
    if (ec) fs::remove(beside, ec);
}

}  // namespace

fs::path directory(const fs::path& root) { return root / "blob"; }

void share(const fs::path& root, const fs::path& entry, std::span<const std::string> files) {
    for (const auto& name : files) share_file(root, entry / fs::path(name));
}

bool share_tree(const fs::path& root, const fs::path& entry, std::chrono::steady_clock::time_point until) {
    // Listed first: a file replaced while its directory is read may be met twice.
    std::vector<fs::path> alone;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(entry, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code fe;
        if (!it->is_regular_file(fe) || it->file_size(fe) < kLeast || fs::hard_link_count(it->path(), fe) != 1) continue;
        const auto name = it->path().filename();
        if (!fe && std::ranges::none_of(kRecords, [&](std::string_view r) { return name == r; })) alone.push_back(it->path());
    }
    for (const auto& file : alone) {
        if (std::chrono::steady_clock::now() >= until) return false;
        share_file(root, file);
    }
    return true;
}

void collect(const fs::path& root) {
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(directory(root), ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code fe;
        if (it->is_regular_file(fe) && fs::hard_link_count(it->path(), fe) == 1 && !fe) fs::remove(it->path(), fe);
    }
}

}  // namespace mcpp::build::cache_blobs
