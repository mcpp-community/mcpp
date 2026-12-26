// mcpp.libs.entry_payloads — the payloads of a store an entry of a cache was made against (mcpp#1140).
//
// An entry's key names a payload by its path, and a packaging revision replaces what lies there: the
// entry then holds what the earlier files gave.
//
// THE REVISIONS ARE STATED BESIDE THE KEY, NOT IN IT. Most payloads of a home have one, so a key that
// named them was another key for nearly every entry on the day it began to, and the first build after
// an upgrade of mcpp made all of them again.
//
// THE STATEMENT IS A FILE OF THE ENTRY, `payloads`: a line for each payload packaged again,
// `<package>/<version>+r<revision>`. A store's own record keeps its form, which an earlier mcpp of the
// same home compares whole. An entry without the file was written by an earlier mcpp; it was made
// against the files that are there now where it is younger than they are.
//
// It imports nothing of mcpp.

export module mcpp.libs.entry_payloads;

import std;

export namespace mcpp::libs::entry_payloads {

struct Payloads {
    std::vector<std::string>        words;   // those packaged again, `compat-x-zlib/1.3.1+r1`, sorted
    // When the last of them was put in place.
    std::filesystem::file_time_type since = std::filesystem::file_time_type::min();

    void join(const Payloads& more);
};

// Stated in `entry`, once its files are there and before the record that makes them an entry.
void state(const std::filesystem::path& entry, const Payloads& payloads);

// Whether `entry` was made against these. `made` is one of the files that were made for it: its age is
// asked where the entry states nothing.
bool made_against(const std::filesystem::path& entry, const std::filesystem::path& made, const Payloads& payloads);

} // namespace mcpp::libs::entry_payloads

module :private;

namespace mcpp::libs::entry_payloads {

namespace {

namespace fs = std::filesystem;

constexpr std::string_view kFile = "payloads";

} // namespace

void Payloads::join(const Payloads& more) {
    words.insert(words.end(), more.words.begin(), more.words.end());
    std::ranges::sort(words);
    words.erase(std::unique(words.begin(), words.end()), words.end());
    since = std::max(since, more.since);
}

void state(const fs::path& entry, const Payloads& payloads) {
    auto beside = entry / kFile;
    beside += std::format(".{:x}", std::random_device{}());
    {
        std::ofstream out(beside, std::ios::binary);
        for (auto const& word : payloads.words) out << word << '\n';
    }
    std::error_code ec;
    fs::rename(beside, entry / kFile, ec);
    if (ec) fs::remove(beside, ec);
}

bool made_against(const fs::path& entry, const fs::path& made, const Payloads& payloads) {
    if (std::ifstream in(entry / kFile, std::ios::binary); in) {
        std::vector<std::string> stated;
        for (std::string line; std::getline(in, line);) stated.push_back(line);
        return stated == payloads.words;
    }
    if (payloads.words.empty()) return true;
    std::error_code ec;
    const auto age = fs::last_write_time(made, ec);
    return !ec && age > payloads.since;
}

} // namespace mcpp::libs::entry_payloads
