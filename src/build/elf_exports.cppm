// mcpp.build.elf_exports — what a shared library of a platform that hides by
// default exports, made from its objects.
//
// WHY THIS EXISTS
//
// A platform whose compile convention is `-fvisibility=hidden` (design
// 2026-12-25, M18) leaves every definition of a library hidden, and a hidden
// definition cannot be exported by any list handed to the linker: the library
// it links exports nothing of its own, with no diagnostic. So the list is made
// as the `.def` of an MSVC-ABI DLL is made (mcpp.build.coff_exports), from the
// objects, and the definitions it names are made visible in copies of those
// objects, which the link reads instead.
//
// THE RULES
//
//   * a library whose objects already declare exports (a definition with
//     default visibility under the hidden convention) states its surface, and
//     only those definitions are candidates;
//   * otherwise every global and weak definition of the library's objects is a
//     candidate;
//   * `exports` patterns (an ELF version script's globs) narrow the candidates,
//     as they narrow what an ELF link exports; without them the names of the
//     C++ run-time (`std`, the ABI namespaces, the replaceable allocation
//     functions) and the compiler's own helpers are left out, so a copy of
//     those in the library stays the library's own;
//   * a module's initialiser is exported whatever the rest says: the compiler
//     gives it default visibility, and every importer of the module calls it.
//
// A definition made visible is made PROTECTED, not default: the code was
// compiled to reach it directly, and a protected definition is exported and
// still bound within the library, so no relocation of that code changes.
//
// Pure functions over bytes, as the COFF reader is, so every rule is testable
// on every host.

export module mcpp.build.elf_exports;

import std;

export namespace mcpp::build::elf_exports {

// ELF's symbol visibility values (st_other's low two bits).
inline constexpr std::uint8_t kDefault   = 0;
inline constexpr std::uint8_t kInternal  = 1;
inline constexpr std::uint8_t kHidden    = 2;
inline constexpr std::uint8_t kProtected = 3;

// One global or weak definition of a relocatable object.
struct Definition {
    std::string  name;
    std::uint8_t visibility = kDefault;
    std::size_t  otherAt    = 0;   // the file offset of its st_other byte

    bool operator==(const Definition&) const = default;
};

// Every global and weak definition of an ELF relocatable object. An input this
// cannot read in full is refused, never read in part: half a symbol table is
// indistinguishable from a small one.
std::expected<std::vector<Definition>, std::string>
definitions(std::span<const std::byte> bytes);

// Whether `name` belongs to the C++ run-time or the compiler rather than to
// the library whose object defines it.
bool is_runtime_name(std::string_view name);

// Whether `name` is the initialiser of a named module.
bool is_module_initializer(std::string_view name);

// The version script that exports `names` and nothing else.
std::string version_script(std::span<const std::string> names);

// Where the link reads the copy of the `index`th object of a library's list.
std::filesystem::path rewritten_path(const std::filesystem::path& dir, std::size_t index,
                                     const std::filesystem::path& object);

// The export list of a library's `objects` in `script`, and a copy of each
// object at `rewritten_path(dir, i, objects[i])` in which the exported hidden
// definitions are visible. `matches` states whether a name is one the library
// exports (`exports`); an empty function means every one is.
std::expected<std::size_t, std::string>
write_export_list(std::span<const std::filesystem::path> objects,
                  const std::filesystem::path& dir,
                  const std::filesystem::path& script,
                  const std::function<bool(std::string_view)>& matches);

} // namespace mcpp::build::elf_exports

module :private;

import mcpp.libs.path_identity;

namespace mcpp::build::elf_exports {

namespace {

constexpr std::uint32_t kShtSymtab = 2;
constexpr std::uint8_t  kStbGlobal = 1;
constexpr std::uint8_t  kStbWeak   = 2;
constexpr std::uint16_t kShnUndef  = 0;

std::uint64_t le(std::span<const std::byte> b, std::size_t at, std::size_t n) {
    std::uint64_t v = 0;
    for (std::size_t i = 0; i < n; ++i) v |= std::uint64_t(std::to_integer<std::uint8_t>(b[at + i])) << (8 * i);
    return v;
}

// The offsets that differ between ELF32 and ELF64.
struct Layout {
    std::size_t word, shoff, shentsize, shnum, shLink, shInfo, shOffset, shSize, shEntsize;
    std::size_t symName, symInfo, symOther, symShndx;
};
constexpr Layout k32{4, 0x20, 0x2e, 0x30, 24, 28, 16, 20, 36, 0, 12, 13, 14};
constexpr Layout k64{8, 0x28, 0x3a, 0x3c, 40, 44, 24, 32, 56, 0, 4, 5, 6};

std::expected<std::vector<std::byte>, std::string> read_file(const std::filesystem::path& p) {
    std::ifstream in(mcpp::libs::path_identity::opened(p), std::ios::binary);
    if (!in) return std::unexpected(std::format("cannot read the object '{}'", p.string()));
    in.seekg(0, std::ios::end);
    const auto size = static_cast<std::size_t>(in.tellg());
    in.seekg(0);
    std::vector<std::byte> out(size);
    if (size && !in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(size)))
        return std::unexpected(std::format("cannot read the object '{}'", p.string()));
    return out;
}

bool write_bytes(const std::filesystem::path& p, std::span<const std::byte> bytes) {
    std::ofstream out(mcpp::libs::path_identity::opened(p), std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(out);
}

} // namespace

std::expected<std::vector<Definition>, std::string>
definitions(std::span<const std::byte> b) {
    const auto magic = [&] {
        return b.size() >= 0x34 && std::to_integer<std::uint8_t>(b[0]) == 0x7f
            && std::to_integer<char>(b[1]) == 'E' && std::to_integer<char>(b[2]) == 'L'
            && std::to_integer<char>(b[3]) == 'F';
    };
    if (!magic()) return std::unexpected("not an ELF object (LTO intermediate code holds no symbol table to read)");
    const auto cls = std::to_integer<std::uint8_t>(b[4]);
    if ((cls != 1 && cls != 2) || std::to_integer<std::uint8_t>(b[5]) != 1)
        return std::unexpected("not a little-endian ELF32 or ELF64 object");
    const Layout& l = cls == 1 ? k32 : k64;
    if (b.size() < 0x40 && cls == 2) return std::unexpected("truncated ELF header");

    auto within = [&](std::uint64_t at, std::uint64_t n) { return at <= b.size() && n <= b.size() - at; };
    const auto shoff     = le(b, l.shoff, l.word);
    const auto shentsize = le(b, l.shentsize, 2);
    std::uint64_t shnum  = le(b, l.shnum, 2);
    if (shoff == 0) return std::vector<Definition>{};
    if (shentsize < l.shEntsize + l.word || !within(shoff, shentsize))
        return std::unexpected("the section header table runs past the end of the file");
    // More than 0xff00 sections: the count is the first header's size.
    if (shnum == 0) shnum = le(b, shoff + l.shSize, l.word);
    if (shnum > b.size() / shentsize || !within(shoff, shnum * shentsize))
        return std::unexpected("the section header table runs past the end of the file");

    std::vector<Definition> out;
    for (std::uint64_t i = 0; i < shnum; ++i) {
        const auto sh = static_cast<std::size_t>(shoff + i * shentsize);
        if (le(b, sh + 4, 4) != kShtSymtab) continue;
        const auto off  = le(b, sh + l.shOffset, l.word);
        const auto size = le(b, sh + l.shSize, l.word);
        const auto ent  = le(b, sh + l.shEntsize, l.word);
        const auto first = le(b, sh + l.shInfo, 4);   // the first non-local symbol
        const auto strIndex = le(b, sh + l.shLink, 4);
        if (ent < l.symShndx + 2 || !within(off, size) || strIndex >= shnum)
            return std::unexpected("the symbol table is malformed");
        const auto strSh = static_cast<std::size_t>(shoff + strIndex * shentsize);
        const auto strOff  = le(b, strSh + l.shOffset, l.word);
        const auto strSize = le(b, strSh + l.shSize, l.word);
        if (!within(strOff, strSize)) return std::unexpected("the string table runs past the end of the file");
        for (std::uint64_t k = first; k < size / ent; ++k) {
            const auto sym = static_cast<std::size_t>(off + k * ent);
            const auto bind = std::to_integer<std::uint8_t>(b[sym + l.symInfo]) >> 4;
            if (bind != kStbGlobal && bind != kStbWeak) continue;
            if (le(b, sym + l.symShndx, 2) == kShnUndef) continue;
            const auto nameAt = le(b, sym + l.symName, 4);
            if (nameAt >= strSize) return std::unexpected("a symbol's name lies outside the string table");
            const char* name = reinterpret_cast<const char*>(b.data()) + strOff + nameAt;
            const auto room = static_cast<std::size_t>(strSize - nameAt);
            const auto len = static_cast<std::size_t>(std::find(name, name + room, '\0') - name);
            if (len == 0) continue;
            out.push_back({std::string(name, len),
                           static_cast<std::uint8_t>(std::to_integer<std::uint8_t>(b[sym + l.symOther]) & 3),
                           sym + l.symOther});
        }
    }
    return out;
}

bool is_runtime_name(std::string_view n) {
    for (std::string_view tls : {"__emutls_v.", "__emutls_t."})
        if (n.starts_with(tls)) n.remove_prefix(tls.size());
    if (n.starts_with("DW.ref.") || n == "__clang_call_terminate") return true;
    if (!n.starts_with("_Z")) return false;
    // The replaceable allocation functions, which have default visibility under
    // every convention.
    for (std::string_view op : {"_Znw", "_Zna", "_Zdl", "_Zda"})
        if (n.starts_with(op)) return true;
    n.remove_prefix(2);
    // What the mangling puts before the name: a virtual table, type
    // information, a guard variable, a thread wrapper, a local entity, a thunk.
    for (bool again = true; again;) {
        again = false;
        for (std::string_view p : {"TV", "TT", "TI", "TS", "TC", "GV", "GR", "TH", "TW", "Z"})
            if (n.starts_with(p)) { n.remove_prefix(p.size()); again = true; }
        if (n.starts_with("Th") || n.starts_with("Tv")) {
            const auto end = n.find('_', n.starts_with("Tv") ? n.find('_') + 1 : 0);
            if (end == std::string_view::npos) break;
            n.remove_prefix(end + 1);
            again = true;
        }
    }
    if (n.starts_with('N')) {
        n.remove_prefix(1);
        while (!n.empty() && std::string_view("rVKRO").contains(n.front())) n.remove_prefix(1);
    }
    for (std::string_view ns : {"St", "Sa", "Sb", "Ss", "Si", "So", "Sd", "9__gnu_cxx", "10__cxxabiv1"})
        if (n.starts_with(ns)) return true;
    return false;
}

bool is_module_initializer(std::string_view n) { return n.starts_with("_ZGIW"); }

std::string version_script(std::span<const std::string> names) {
    std::string out = "{\n";
    if (!names.empty()) out += "  global:\n";
    for (auto const& n : names) out += "    \"" + n + "\";\n";
    out += "  local:\n    *;\n};\n";
    return out;
}

std::filesystem::path rewritten_path(const std::filesystem::path& dir, std::size_t index,
                                     const std::filesystem::path& object) {
    return dir / std::format("{}-{}", index, object.filename().string());
}

std::expected<std::size_t, std::string>
write_export_list(std::span<const std::filesystem::path> objects,
                  const std::filesystem::path& dir,
                  const std::filesystem::path& script,
                  const std::function<bool(std::string_view)>& matches)
{
    std::vector<std::vector<std::byte>> bytes;
    std::vector<std::vector<Definition>> defs;
    for (auto const& o : objects) {
        auto content = read_file(o);
        if (!content) return std::unexpected(content.error());
        auto found = definitions(*content);
        if (!found) return std::unexpected(std::format("{}: {}", o.string(), found.error()));
        bytes.push_back(std::move(*content));
        defs.push_back(std::move(*found));
    }
    // THE LIBRARY'S STATEMENT: an annotation in any of its objects.
    const bool annotated = std::ranges::any_of(defs, [](auto const& list) {
        return std::ranges::any_of(list, [](const Definition& d) {
            return d.visibility == kDefault && !is_runtime_name(d.name)
                && !is_module_initializer(d.name);
        });
    });
    std::set<std::string> names;
    for (auto const& list : defs)
        for (auto const& d : list) {
            if (d.visibility == kInternal) continue;
            if (is_module_initializer(d.name)) { names.insert(d.name); continue; }
            if (annotated && d.visibility == kHidden) continue;
            if (matches ? matches(d.name) : !is_runtime_name(d.name)) names.insert(d.name);
        }

    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) return std::unexpected(std::format("cannot create '{}': {}", dir.string(), ec.message()));
    for (std::size_t i = 0; i < objects.size(); ++i) {
        auto& content = bytes[i];
        for (auto const& d : defs[i])
            if (d.visibility == kHidden && names.contains(d.name)) {
                const auto other = std::to_integer<std::uint8_t>(content[d.otherAt]);
                content[d.otherAt] = std::byte((other & ~std::uint8_t{3}) | kProtected);
            }
        const auto out = rewritten_path(dir, i, objects[i]);
        if (!write_bytes(out, content)) return std::unexpected(std::format("cannot write '{}'", out.string()));
    }
    const std::vector<std::string> sorted(names.begin(), names.end());
    const auto text = version_script(sorted);
    if (!write_bytes(script, std::as_bytes(std::span(text.data(), text.size()))))
        return std::unexpected(std::format("cannot write '{}'", script.string()));
    return sorted.size();
}

} // namespace mcpp::build::elf_exports
