// mcpp.libs.entry_sizes — what the files of a stored entry held when it was written, by size
// (mcpp#1132).
//
// A store writes an entry's files, then its record, each beside its name and renamed. The end of a
// process shows no part of an entry; the end of the machine does: what was written in the last
// seconds lies under its name after the restart, empty or cut short, and a store that asks only
// whether a file is there takes it. An empty object was placed in a build, which failed at the
// link.
//
// THE SIZES ARE A FILE OF THE ENTRY, `sizes`: a line per file, its name below the entry, a tab and its
// bytes. A store's own record keeps its form, which an earlier mcpp of the same home compares
// whole. A file the statement does not name -- it was written by an earlier mcpp, or was cut
// short itself -- must hold something.
//
// It imports nothing of mcpp.

export module mcpp.libs.entry_sizes;

import std;

export namespace mcpp::libs::entry_sizes {

// The sizes of `files`, each named below `entry` (or by a whole path), stated in it: once the files
// are there and before the record that makes them an entry.
void state(const std::filesystem::path& entry, std::span<const std::string> files);

// Those of `files` that are gone or do not hold what was stated.
std::vector<std::string> damaged(const std::filesystem::path& entry, std::span<const std::string> files);

} // namespace mcpp::libs::entry_sizes

module :private;

namespace mcpp::libs::entry_sizes {

namespace {

namespace fs = std::filesystem;

constexpr std::string_view kFile = "sizes";

std::map<std::string, std::uintmax_t, std::less<>> stated(const fs::path& entry) {
    std::map<std::string, std::uintmax_t, std::less<>> out;
    std::ifstream in(entry / kFile, std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        const auto tab = line.rfind('\t');
        std::uintmax_t bytes = 0;
        if (tab == std::string::npos) continue;
        const auto* const end = line.data() + line.size();
        if (std::from_chars(line.data() + tab + 1, end, bytes).ptr == end && tab + 1 < line.size())
            out.emplace(line.substr(0, tab), bytes);
    }
    return out;
}

} // namespace

void state(const fs::path& entry, std::span<const std::string> files) {
    std::string text;
    for (auto const& f : files) {
        std::error_code ec;
        const auto bytes = fs::file_size(entry / f, ec);
        if (!ec) text += std::format("{}\t{}\n", f, bytes);
    }
    auto beside = entry / kFile;
    beside += std::format(".{:x}", std::random_device{}());
    std::error_code ec;
    std::ofstream(beside, std::ios::binary) << text;
    fs::rename(beside, entry / kFile, ec);
    if (ec) fs::remove(beside, ec);
}

std::vector<std::string> damaged(const fs::path& entry, std::span<const std::string> files) {
    const auto was = stated(entry);
    std::vector<std::string> out;
    for (auto const& f : files) {
        std::error_code ec;
        const auto bytes = fs::file_size(entry / f, ec);
        const auto it = was.find(f);
        if (ec || (it == was.end() ? bytes == 0 : bytes != it->second)) out.push_back(f);
    }
    return out;
}

} // namespace mcpp::libs::entry_sizes
