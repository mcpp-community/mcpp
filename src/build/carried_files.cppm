// mcpp.build.carried_files — files a program carries in its own bytes, as an object file its link
// takes (SPEC-014 §6.1): the images of a library used by its interface, and what they need.
//
// One symbol, `mcpp_carried_files`, names a block without relocations, so that no compiler, assembler
// or resource script of the target takes part. All numbers are little-endian:
//
//   u32 format (1), u32 count
//   count times: u64 name, u64 bytes, u64 size    the first two are offsets from the symbol
//   the names, each ended by a zero; the files' bytes, each at a multiple of 16
//
// The library that reads it is the carrier the package names; the engine knows none.

export module mcpp.build.carried_files;

import std;
import mcpp.toolchain.triple;

export namespace mcpp::build {

inline constexpr std::string_view kCarriedFilesSymbol = "mcpp_carried_files";

struct CarriedFile {
    std::string           name;     // by which the program finds it
    std::filesystem::path source;
};

// The object file for `target` (ELF, COFF or Mach-O, x86-64 or AArch64) that defines the symbol.
std::expected<std::string, std::string>
carried_files_object(std::span<const CarriedFile> files, const mcpp::toolchain::triple::Triple& target);

// Written to `output`, which keeps its time where the bytes are the same.
std::expected<void, std::string>
write_carried_files(std::span<const CarriedFile> files, const mcpp::toolchain::triple::Triple& target,
                    const std::filesystem::path& output);

} // namespace mcpp::build

module :private;

namespace mcpp::build {

namespace {

namespace fs = std::filesystem;
using mcpp::toolchain::triple::ObjectFormat;

// Bytes written in order, each number little-endian.
struct Bytes {
    std::string out;

    template <std::integral T> Bytes& put(T value) {
        for (std::size_t i = 0; i < sizeof(T); ++i)
            out.push_back(static_cast<char>(static_cast<std::uint64_t>(value) >> (8 * i)));
        return *this;
    }
    Bytes& text(std::string_view s) { out += s; return *this; }
    // A name in a field of `n` bytes.
    Bytes& field(std::string_view s, std::size_t n) { out += s; out.append(n - s.size(), '\0'); return *this; }
    Bytes& align(std::size_t n) { out.append((n - out.size() % n) % n, '\0'); return *this; }
};

std::expected<std::string, std::string> contents_of(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(in), {}};
    if (!in) return std::unexpected(std::format("{} cannot be read", file.string()));
    return text;
}

std::expected<std::string, std::string> block_of(std::span<const CarriedFile> files) {
    std::string names;
    std::vector<std::size_t> nameAt;
    for (auto const& f : files) { nameAt.push_back(names.size()); names += f.name + '\0'; }
    const std::size_t head = 8 + 24 * files.size();
    std::size_t at = (head + names.size() + 15) / 16 * 16;
    Bytes table, content;
    table.put(std::uint32_t{1}).put(static_cast<std::uint32_t>(files.size()));
    for (std::size_t i = 0; i < files.size(); ++i) {
        auto bytes = contents_of(files[i].source);
        if (!bytes) return std::unexpected(bytes.error());
        table.put(std::uint64_t{head + nameAt[i]}).put(std::uint64_t{at + content.out.size()})
             .put(std::uint64_t{bytes->size()});
        content.text(*bytes).align(16);
    }
    return table.text(names).align(16).out + content.out;
}

// A program marked for control-flow protection stays so: the mark is that of every object, and data
// is compatible with it.
std::string elf_property(bool arm) {
    return Bytes{}.put(std::uint32_t{4}).put(std::uint32_t{16}).put(std::uint32_t{5}).text({"GNU\0", 4})
        .put(std::uint32_t{arm ? 0xc0000000u : 0xc0000002u}).put(std::uint32_t{4})
        .put(std::uint32_t{arm ? 7u : 3u}).put(std::uint32_t{0}).out;
}

std::string elf_object(const std::string& block, bool arm) {
    // The sections in order, `.note.GNU-stack` empty: the stack is not executable.
    struct Section { std::string_view name; std::uint32_t type; std::uint64_t flags; std::string bytes;
                     std::uint32_t link, info; std::uint64_t align, entry; };
    Bytes symbols;
    symbols.field("", 24);
    symbols.put(std::uint32_t{1}).put(std::uint8_t{0x11}).put(std::uint8_t{2})   // global object, hidden
           .put(std::uint16_t{1}).put(std::uint64_t{0}).put(std::uint64_t{block.size()});
    const std::string names = '\0' + std::string(kCarriedFilesSymbol) + '\0';
    std::vector<Section> sections{
        {".rodata.mcpp_carried_files", 1, 2, block, 0, 0, 16, 0},
        {".note.gnu.property", 7, 2, elf_property(arm), 0, 0, 8, 0},
        {".note.GNU-stack", 1, 0, {}, 0, 0, 1, 0},
        {".symtab", 2, 0, symbols.out, 5, 1, 8, 24},
        {".strtab", 3, 0, names, 0, 0, 1, 0},
        {".shstrtab", 3, 0, {}, 0, 0, 1, 0},
    };
    std::string titles(1, '\0');
    std::vector<std::uint32_t> title;
    for (auto const& s : sections) { title.push_back(static_cast<std::uint32_t>(titles.size())); titles += std::string(s.name) + '\0'; }
    sections.back().bytes = titles;

    Bytes body;   // follows the header of 64 bytes
    std::vector<std::uint64_t> at;
    for (auto const& s : sections) { body.align(16); at.push_back(64 + body.out.size()); body.text(s.bytes); }
    body.align(16);
    Bytes file;
    file.text("\x7f" "ELF").put(std::uint8_t{2}).put(std::uint8_t{1}).put(std::uint8_t{1}).field("", 9)
        .put(std::uint16_t{1}).put(std::uint16_t{arm ? std::uint16_t{183} : std::uint16_t{62}}).put(std::uint32_t{1})
        .put(std::uint64_t{0}).put(std::uint64_t{0}).put(std::uint64_t{64 + body.out.size()}).put(std::uint32_t{0})
        .put(std::uint16_t{64}).put(std::uint16_t{0}).put(std::uint16_t{0}).put(std::uint16_t{64})
        .put(static_cast<std::uint16_t>(sections.size() + 1)).put(static_cast<std::uint16_t>(sections.size()));
    file.text(body.out).field("", 64);
    for (std::size_t i = 0; i < sections.size(); ++i) {
        auto const& s = sections[i];
        file.put(title[i]).put(s.type).put(s.flags).put(std::uint64_t{0}).put(at[i]).put(std::uint64_t{s.bytes.size()})
            .put(s.link).put(s.info).put(s.align).put(s.entry);
    }
    return file.out;
}

std::string coff_object(const std::string& block, bool arm) {
    constexpr std::uint32_t kHeaders = 20 + 40, kReadOnlyData = 0x40000040, kAlign16 = 0x00500000;
    Bytes file;
    file.put(std::uint16_t{arm ? std::uint16_t{0xaa64} : std::uint16_t{0x8664}}).put(std::uint16_t{1}).put(std::uint32_t{0})
        .put(static_cast<std::uint32_t>(kHeaders + block.size())).put(std::uint32_t{1}).put(std::uint32_t{0});
    file.field(".rdata", 8).put(std::uint64_t{0}).put(static_cast<std::uint32_t>(block.size())).put(kHeaders)
        .put(std::uint64_t{0}).put(std::uint32_t{0}).put(kReadOnlyData | kAlign16);
    file.text(block);
    // The one symbol: its name is the first of the string table.
    file.put(std::uint32_t{0}).put(std::uint32_t{4}).put(std::uint32_t{0}).put(std::uint16_t{1}).put(std::uint16_t{0})
        .put(std::uint8_t{2}).put(std::uint8_t{0});
    return file.put(static_cast<std::uint32_t>(4 + kCarriedFilesSymbol.size() + 1)).text(kCarriedFilesSymbol)
        .put(std::uint8_t{0}).out;
}

std::string macho_object(const std::string& block, bool arm) {
    constexpr std::uint32_t kSegment = 72 + 80, kCommands = kSegment + 24 + 24 + 80, kData = (32 + kCommands + 15) / 16 * 16;
    const std::string names = Bytes{}.put(std::uint8_t{0}).text("_").text(kCarriedFilesSymbol).put(std::uint8_t{0}).align(8).out;
    const auto symbols = static_cast<std::uint32_t>(kData + block.size());
    Bytes file;
    file.put(std::uint32_t{0xfeedfacf}).put(std::uint32_t{arm ? 0x0100000cu : 0x01000007u}).put(std::uint32_t{arm ? 0u : 3u})
        .put(std::uint32_t{1}).put(std::uint32_t{4}).put(kCommands).put(std::uint32_t{0x2000}).put(std::uint32_t{0});
    file.put(std::uint32_t{0x19}).put(kSegment).field("", 16).put(std::uint64_t{0}).put(std::uint64_t{block.size()})
        .put(std::uint64_t{kData}).put(std::uint64_t{block.size()}).put(std::uint32_t{7}).put(std::uint32_t{7})
        .put(std::uint32_t{1}).put(std::uint32_t{0});
    file.field("__const", 16).field("__TEXT", 16).put(std::uint64_t{0}).put(std::uint64_t{block.size()}).put(kData)
        .put(std::uint32_t{4}).field("", 24);
    // The oldest macOS of each architecture: a newer one than the program's would be warned of.
    const std::uint32_t oldest = arm ? 11u << 16 : 10u << 16 | 13u << 8;
    file.put(std::uint32_t{0x32}).put(std::uint32_t{24}).put(std::uint32_t{1}).put(oldest).put(oldest).put(std::uint32_t{0});
    file.put(std::uint32_t{2}).put(std::uint32_t{24}).put(symbols).put(std::uint32_t{1}).put(symbols + 16)
        .put(static_cast<std::uint32_t>(names.size()));
    file.put(std::uint32_t{0xb}).put(std::uint32_t{80}).put(std::uint32_t{0}).put(std::uint32_t{0}).put(std::uint32_t{0})
        .put(std::uint32_t{1}).put(std::uint32_t{1}).field("", 52);
    file.align(16).text(block);
    // Defined in the section, seen by this image alone.
    return file.put(std::uint32_t{1}).put(std::uint8_t{0x1f}).put(std::uint8_t{1}).put(std::uint16_t{0})
        .put(std::uint64_t{0}).text(names).out;
}

} // namespace

std::expected<std::string, std::string>
carried_files_object(std::span<const CarriedFile> files, const mcpp::toolchain::triple::Triple& target) {
    const bool arm = target.arch == "aarch64";
    const auto format = target.object_format();
    if ((!arm && target.arch != "x86_64") || format == ObjectFormat::Wasm)
        return std::unexpected(std::format("no object that carries files is written for {}", target.str()));
    auto block = block_of(files);
    if (!block) return std::unexpected(block.error());
    return format == ObjectFormat::Elf    ? elf_object(*block, arm)
         : format == ObjectFormat::MachO  ? macho_object(*block, arm)
                                          : coff_object(*block, arm);
}

std::expected<void, std::string>
write_carried_files(std::span<const CarriedFile> files, const mcpp::toolchain::triple::Triple& target,
                    const fs::path& output) {
    auto object = carried_files_object(files, target);
    if (!object) return std::unexpected(object.error());
    if (auto there = contents_of(output); there && *there == *object) return {};
    std::error_code ec;
    fs::create_directories(output.parent_path(), ec);
    if (!(std::ofstream(output, std::ios::binary | std::ios::trunc) << *object).flush())
        return std::unexpected(std::format("{} cannot be written", output.string()));
    return {};
}

} // namespace mcpp::build
