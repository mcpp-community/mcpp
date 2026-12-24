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

std::string contents(std::istream& in) {
    std::string out;
    std::size_t have = 0;
    while (in) {
        out.resize(std::max<std::size_t>(have * 2, 1 << 14));
        in.read(out.data() + have, static_cast<std::streamsize>(out.size() - have));
        have += static_cast<std::size_t>(in.gcount());
    }
    out.resize(have);
    return out;
}

} // namespace mcpp::libs
