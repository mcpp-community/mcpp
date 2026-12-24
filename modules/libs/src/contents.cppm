// mcpp.libs.contents — the rest of a stream as one string, read in blocks.
//
// A string made from a stream's iterators grows by one byte at a time: of the
// plan of a project of 1 800 sources, a sixth was spent so. The stream's own
// mode holds: opened as text, a line ends in `\n` on every system.
//
// It imports nothing of mcpp.

export module mcpp.libs.contents;

import std;

export namespace mcpp::libs {

// Empty when the stream did not open.
std::string contents(std::istream& in);

} // namespace mcpp::libs

module :private;

namespace mcpp::libs {

namespace {

// The bytes between here and the end; 0 where the stream cannot say.
std::size_t left(std::istream& in) {
    const auto at = in.tellg();
    if (at == std::istream::pos_type(-1)) return 0;
    in.seekg(0, std::ios::end);
    const auto end = in.tellg();
    in.seekg(at);
    return end > at ? static_cast<std::size_t>(end - at) : 0;
}

} // namespace

std::string contents(std::istream& in) {
    std::string out;
    while (in) {
        // The first block holds most files; what a longer one has besides is one read, of a byte more than it holds,
        // which meets the end.
        const std::size_t have = out.size(), more = have == 0 ? 1 << 14 : std::max(have, left(in) + 1);
        out.resize_and_overwrite(have + more, [&](char* into, std::size_t) {
            in.read(into + have, static_cast<std::streamsize>(more));
            return have + static_cast<std::size_t>(in.gcount());
        });
    }
    return out;
}

} // namespace mcpp::libs
