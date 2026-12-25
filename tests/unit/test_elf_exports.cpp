import std;
import mcpplibs.mtest;
import mcpp.build.elf_exports;

using namespace mcpplibs::mtest;
namespace ee = mcpp::build::elf_exports;

// The export list of a shared library on a platform that hides by default
// (design 2026-12-25, M18). A wrong list does not fail loudly: a missing name
// is an unresolved symbol at a consumer's link, and a run-time name is a copy
// of the C++ library that the program's own is bound to. The rules are tested
// on every host against objects built byte by byte.

namespace {

struct Symbol {
    std::string  name;
    std::uint8_t bind;         // 1 global, 2 weak, 0 local
    std::uint8_t visibility;   // st_other
    bool         defined = true;
};

// An ELF64 little-endian relocatable with a symbol table and nothing else.
std::vector<std::byte> object(std::vector<Symbol> symbols) {
    std::ranges::stable_sort(symbols, {}, [](const Symbol& s) { return s.bind != 0; });
    std::string strtab(1, '\0');
    std::vector<std::byte> out(64);
    auto put = [&](std::size_t at, std::uint64_t v, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) out[at + i] = std::byte((v >> (8 * i)) & 0xff);
    };
    auto append = [&](std::uint64_t v, std::size_t n) {
        const auto at = out.size();
        out.resize(at + n);
        put(at, v, n);
    };
    out[0] = std::byte{0x7f}; out[1] = std::byte{'E'}; out[2] = std::byte{'L'}; out[3] = std::byte{'F'};
    out[4] = std::byte{2}; out[5] = std::byte{1};

    const auto symOff = out.size();
    append(0, 24);   // the null symbol
    std::size_t locals = 1;
    for (auto const& s : symbols) {
        const auto name = strtab.size();
        strtab += s.name;
        strtab += '\0';
        append(name, 4);
        append(std::uint64_t(s.bind) << 4 | 2, 1);
        append(s.visibility, 1);
        append(s.defined ? 1 : 0, 2);
        append(0, 16);
        if (s.bind == 0) ++locals;
    }
    const auto symSize = out.size() - symOff;
    const auto strOff = out.size();
    for (char c : strtab) out.push_back(std::byte(c));

    const auto shoff = out.size();
    out.resize(shoff + 3 * 64);
    auto section = [&](std::size_t i, std::uint32_t type, std::uint64_t off, std::uint64_t size,
                       std::uint32_t link, std::uint32_t info, std::uint64_t entsize) {
        const auto at = shoff + i * 64;
        put(at + 4, type, 4);
        put(at + 24, off, 8);
        put(at + 32, size, 8);
        put(at + 40, link, 4);
        put(at + 44, info, 4);
        put(at + 56, entsize, 8);
    };
    section(1, 2, symOff, symSize, 2, static_cast<std::uint32_t>(locals), 24);
    section(2, 3, strOff, strtab.size(), 0, 0, 0);
    put(0x28, shoff, 8);
    put(0x3a, 64, 2);
    put(0x3c, 3, 2);
    return out;
}

struct Written {
    std::string script;
    std::map<std::string, std::uint8_t> visibility;   // in the rewritten copy
};

// The list made from one object, and what the copy the link reads holds.
Written write(const std::vector<Symbol>& symbols,
              const std::function<bool(std::string_view)>& matches = {}) {
    const auto dir = std::filesystem::temp_directory_path()
                   / std::format("mcpp-elf-exports-{}", std::random_device{}());
    std::filesystem::create_directories(dir);
    const auto in = dir / "a.o";
    const auto bytes = object(symbols);
    std::ofstream(in, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()),
                                             static_cast<std::streamsize>(bytes.size()));
    const std::vector<std::filesystem::path> objects{in};
    Written w;
    auto n = ee::write_export_list(objects, dir / "out", dir / "list.ver", matches);
    expect(fatal(n.has_value()));
    std::ifstream script(dir / "list.ver");
    w.script.assign(std::istreambuf_iterator<char>(script), {});
    std::ifstream copy(ee::rewritten_path(dir / "out", 0, in), std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(copy), {}};
    auto defs = ee::definitions(std::as_bytes(std::span(text.data(), text.size())));
    expect(fatal(defs.has_value()));
    for (auto const& d : *defs) w.visibility[d.name] = d.visibility;
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    return w;
}

bool listed(const Written& w, std::string_view name) {
    return w.script.find(std::format("\"{}\";", name)) != std::string::npos;
}

} // namespace

UTest a_runtime_name_is_told_from_a_librarys_own{"ElfExports/ARunTimeNameIsToldFromALibrarysOwn", [] {
    for (std::string_view name : {"_ZNSt3__16vectorIiE4sizeEv", "_ZNKSt6vectorIiE4sizeEv",
                                  "_ZTVSt9exception", "_ZTISt9exception", "_ZThn8_NSt5thingD1Ev",
                                  "_ZN9__gnu_cxx3fooEv", "_Znwm", "_ZdlPv",
                                  "__emutls_v._ZNSt3__11xE", "DW.ref.__gxx_personality_v0",
                                  "__clang_call_terminate"})
        expect(ee::is_runtime_name(name)) << name;
    for (std::string_view name : {"add", "_ZN2mkW7mathkit3addEii", "_ZTVW7mathkit4Base",
                                  "_Z4usesSt6vectorIiE", "_ZGIW7mathkit"})
        expect(!ee::is_runtime_name(name)) << name;
}};

UTest an_unannotated_library{"ElfExports/AnUnannotatedLibraryExportsItsDefinitionsProtected", [] {
    const auto w = write({{"add", 1, ee::kHidden}, {"inline_one", 2, ee::kHidden},
                          {"_Znwm", 2, ee::kHidden}, {"helper", 0, ee::kDefault},
                          {"kept_internal", 1, ee::kInternal}, {"elsewhere", 1, ee::kDefault, false},
                          {"_ZGIW1m", 1, ee::kDefault}});
    expect(listed(w, "add")) << w.script;
    expect(listed(w, "inline_one")) << w.script;
    expect(listed(w, "_ZGIW1m")) << w.script;
    expect(!listed(w, "_Znwm")) << w.script;
    expect(!listed(w, "helper")) << w.script;
    expect(!listed(w, "kept_internal")) << w.script;
    expect(!listed(w, "elsewhere")) << w.script;
    expect(w.visibility.at("add") == ee::kProtected);
    expect(w.visibility.at("_Znwm") == ee::kHidden);
}};

UTest an_annotated_library{"ElfExports/AnAnnotatedLibraryKeepsItsStatement", [] {
    const auto w = write({{"api", 1, ee::kDefault}, {"inner", 1, ee::kHidden},
                          {"_ZGIW1m", 1, ee::kDefault}});
    expect(listed(w, "api")) << w.script;
    expect(listed(w, "_ZGIW1m")) << w.script;
    expect(!listed(w, "inner")) << w.script;
    expect(w.visibility.at("inner") == ee::kHidden);
}};

UTest patterns_narrow{"ElfExports/PatternsNarrowWhatWouldBeExported", [] {
    const auto w = write({{"mk_add", 1, ee::kHidden}, {"other", 1, ee::kHidden},
                          {"_ZGIW1m", 1, ee::kDefault}},
                         [](std::string_view n) { return n.starts_with("mk_"); });
    expect(listed(w, "mk_add")) << w.script;
    expect(listed(w, "_ZGIW1m")) << w.script;
    expect(!listed(w, "other")) << w.script;
}};

UTest a_foreign_input{"ElfExports/AnInputThatIsNoElfObjectIsRefused", [] {
    const std::string_view text = "BC\xc0\xde not an object, though long enough to be looked at......";
    expect(!ee::definitions(std::as_bytes(std::span(text.data(), text.size()))).has_value());
}};
