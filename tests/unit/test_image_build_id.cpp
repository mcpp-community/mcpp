import std;
import mcpplibs.mtest;
import mcpp.build.seal;
import mcpp.runtime.elf;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;

// An image has one build-id: a package that strips the link's own output and seals it again takes that of the image the
// build published, and so does the debug file set apart from it (SPEC-013 §9.3). The files are made byte by byte, so
// both classes are read on every host.

namespace {

void put(std::string& out, std::size_t at, std::uint64_t value, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) out[at + i] = static_cast<char>(value >> (8 * i) & 0xff);
}

std::string note(std::string_view owner, std::uint32_t type, std::string_view bytes) {
    std::string out(12, '\0');
    put(out, 0, owner.size() + 1, 4);
    put(out, 4, bytes.size(), 4);
    put(out, 8, type, 4);
    for (const auto text : {std::string(owner) + '\0', std::string(bytes)}) {
        out += text;
        out.resize((out.size() + 3) & ~std::size_t{3});
    }
    return out;
}

// An image of one note segment, which holds a note of another owner before the build-id, and `rest` after it.
std::string image(bool wide, std::string_view id, std::string_view rest) {
    const std::size_t header = wide ? 0x40 : 0x34, entry = wide ? 0x38 : 0x20;
    std::string out(header + entry, '\0');
    out.replace(0, 6, std::string{'\x7f', 'E', 'L', 'F', static_cast<char>(wide ? 2 : 1), '\1'});
    const auto notes = note("openkal", 3, "placement") + (id.empty() ? std::string{} : note("GNU", 3, id));
    put(out, wide ? 0x20 : 0x1c, header, wide ? 8 : 4);
    put(out, wide ? 0x36 : 0x2a, entry, 2);
    put(out, wide ? 0x38 : 0x2c, 1, 2);
    put(out, header, 4, 4);   // PT_NOTE
    put(out, header + (wide ? 0x08 : 0x04), out.size(), wide ? 8 : 4);
    put(out, header + (wide ? 0x20 : 0x10), notes.size(), wide ? 8 : 4);
    return out + notes + std::string(rest);
}

fs::path written(const fs::path& file, std::string_view bytes) {
    std::ofstream(file, std::ios::binary) << bytes;
    return file;
}

struct Tmp {
    fs::path path = fs::temp_directory_path() / std::format("mcpp-build-id-{:08x}", std::random_device{}());
    Tmp() { fs::create_directories(path); }
    ~Tmp() { std::error_code ec; fs::remove_all(path, ec); }
};

std::string content(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

const std::string linkers(20, '\x11'), given(20, '\x22');

} // namespace

UTest an_image_keeps_the_build_id_it_was_published_with{"ImageBuildId/AnImageKeepsTheBuildIdItWasPublishedWith", [] {
    const Tmp dir;
    for (const bool wide : {true, false}) {
        const auto linked = written(dir.path / "linked", image(wide, linkers, "symbols in this host's order"));
        const auto sealed = written(dir.path / "sealed", image(wide, given, "sealed"));
        const auto found = mcpp::runtime::elf::build_id(sealed);
        expect(fatal(found.has_value())) << wide;
        expect(eq(found->bytes, given));
        const auto out = dir.path / "package" / "app.oke";
        expect(fatal(mcpp::build::copy_unsealed(linked, sealed, out).has_value()));
        expect(content(out) == image(wide, given, "symbols in this host's order")) << wide;
        expect(content(linked) == image(wide, linkers, "symbols in this host's order")) << "the link's own output was written";
    }
}};

// A container of the platform's own (the stub of a DOS program) is no ELF file, and a link may state no build-id.
UTest what_has_no_build_id_is_the_links_output{"ImageBuildId/WhatHasNoBuildIdIsTheLinksOutput", [] {
    const Tmp dir;
    const auto linked = image(true, linkers, "x"), none = image(true, "", "x");
    const auto out = dir.path / "app";
    for (auto const& [from, published] : {std::pair{linked, std::string("MZ and more than an ELF header is long, so that it is read")},
                                          std::pair{linked, none}, std::pair{none, linked}, std::pair{linked, std::string{}}}) {
        expect(fatal(mcpp::build::copy_unsealed(written(dir.path / "linked", from), written(dir.path / "sealed", published), out).has_value()));
        expect(content(out) == from);
    }
    expect(!mcpp::build::copy_unsealed(dir.path / "absent", dir.path / "sealed", out).has_value());
}};
