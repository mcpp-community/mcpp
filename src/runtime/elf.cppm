// mcpp.runtime.elf — Linux ELF runtime-closure facts and physics.
//
// This module reads the bytes the loader will read.  It does not invoke
// readelf/patchelf/ldd and it does not infer a runtime from whichever payload
// happens to appear first in a directory.  Non-Linux callers get the same
// typed API, but validation is a no-op because ELF/glibc rules do not apply.

export module mcpp.runtime.elf;

import std;
import mcpplibs.os.platform;
import mcpp.toolchain.platform;
import mcpp.runtime.binding;
import mcpp.libs.path_identity;

export namespace mcpp::runtime::elf {

// WHICH dynamic tag carried the search path, kept separately from the path
// list itself.
//
// `runpaths` below answers "where will the loader look"; this answers "how far
// does that reach". They are different questions and only the first one used to
// be recorded: both tags were folded into `runpaths` and the tag was dropped.
//
// DT_RUNPATH is consulted only for the object that carries it and for the
// dlopen() that object performs ITSELF. DT_RPATH is consulted for every dlopen
// anywhere in the process, at any depth. A GL program reaches its driver
// through three to four dlopen() calls that IT does not make -- libGLX.so.0
// makes them -- so with DT_RUNPATH the path is present and unreachable.
// Measured: same paths, tag flipped, egl/gles2/egl-surfaceless move from
// llvmpipe to the GPU.
//
// `Both` is a real state and must not silently read as `Rpath`: glibc ignores
// DT_RPATH whenever DT_RUNPATH is also present, and DT_RPATH-first is the
// common layout, so a reader that stops at the first hit reports the opposite
// of what the loader will do.
enum class SearchPathTag { None, Rpath, Runpath, Both };

std::string_view to_string(SearchPathTag tag);

struct ElfRuntimeFacts {
    std::filesystem::path artifact;
    std::uint16_t elfType = 0;
    std::string interp;
    std::string soname;
    std::vector<std::string> runpaths;
    SearchPathTag searchPathTag = SearchPathTag::None;
    std::vector<std::string> needed;
    std::vector<std::string> requiredGlibcVersions;
    std::vector<std::string> definedGlibcVersions;
    std::filesystem::path resolvedLibc;
    std::vector<std::filesystem::path> resolvedObjects;
    // The DT_RPATH entries of the objects that loaded this one, on its first
    // arrival in a closure walk: what the loader adds to its own search when
    // it carries no DT_RUNPATH. Empty for the walk's artifact.
    std::vector<std::string> inheritedRpaths;
    // The directory `$ORIGIN` names in this object's search paths: that of the
    // path the loader opened it by, which glibc does not resolve through a
    // link. Empty for the walk's artifact, whose own directory it is. Measured
    // with a farm of links (compat.curand): `libcurand.so.10`, reached as a
    // link in the farm, found its `libgcc_s.so.1` in the farm by `$ORIGIN`,
    // while a model that expanded `$ORIGIN` at the link's target refused it.
    std::filesystem::path origin;
    // The image asks for the static TLS block (`DF_STATIC_TLS` in DT_FLAGS):
    // its thread-local storage is reached by the initial-exec model, which a
    // loader serves for an object loaded after the process started only from
    // the block's surplus (mcpp#907). `tlsSize` is its PT_TLS segment's size.
    bool          staticTls = false;
    std::uint64_t tlsSize = 0;

    // "Is this an executable" is PT_INTERP, not ET_EXEC: a PIE executable is
    // ET_DYN and therefore indistinguishable from a shared library by type
    // alone. The loader-tag contract splits exactly along this line, so the
    // predicate lives with the facts rather than in each caller.
    bool is_executable() const { return !interp.empty(); }
};

struct RuntimeResolution {
    ElfRuntimeFacts artifact;
    std::vector<ElfRuntimeFacts> objects;
    std::vector<std::filesystem::path> resolvedLibcs;

    // Everything that stopped the walk, as human-readable text. A mixed bag on
    // purpose: an object that could not be parsed, a closure that hit the size
    // cap, and a SONAME nothing provides all belong in the report.
    std::vector<std::string> unresolved;

    // The strict subset that means "a DT_NEEDED nothing on the search path
    // provides". SEPARATE because only this one is PROVABLE.
    //
    // `unresolved` also collects "I could not read this file" and "I stopped
    // after 512 objects", which are statements about the CHECK, not about the
    // artifact. Treating the whole bag as proof made a cross-built PE fail its
    // build: `crosswin.exe` is not ELF, that fact landed in `unresolved`, and a
    // "you are missing a library" verdict was issued for a file with no
    // DT_NEEDED at all. Caught by CI, not by reading.
    std::vector<std::string> unresolvedSonames;

    // Did the artifact itself parse as ELF? False ⇒ the ELF rules do not apply
    // to it, whatever the binding says. The binding describes the HOST; a cross
    // build's artifact is a different format entirely.
    bool artifactIsElf = false;
};

struct RuntimeVerdict {
    // FOUR-VALUED, and the third one is this round's addition.
    //
    //   Pass            every rule that applies was checked and held
    //   ProvenMismatch  two runtime payloads are being mixed
    //   Unresolvable    a DT_NEEDED cannot be found anywhere the artifact's
    //                   loader will look — the artifact provably cannot start
    //   Inconclusive    a rule that applies could not be evaluated
    //
    // `Unresolvable` used to be folded into `Inconclusive`, which reports a
    // PROVEN failure as "not checked". Under a hermetic binding the artifact's
    // PT_INTERP names a private loader whose search path mcpp computes in
    // full, so "not found" is a measurement, not an absence of one.
    enum class Status { Pass, ProvenMismatch, Unresolvable, Inconclusive };
    Status status = Status::Pass;
    std::vector<std::string> diagnostics;

    // Does this verdict mean the artifact is known-bad? Both blocking states
    // spelled once, so a caller cannot check for one and silently accept the
    // other.
    bool blocking() const {
        return status == Status::ProvenMismatch || status == Status::Unresolvable;
    }

    std::string explain() const {
        std::string out;
        for (auto const& diagnostic : diagnostics) {
            if (!out.empty()) out.push_back('\n');
            out += diagnostic;
        }
        return out;
    }
};

std::expected<ElfRuntimeFacts, std::string>
inspect_elf_runtime(const std::filesystem::path& artifact);

// One entry of a dynamic symbol table that this object DEFINES.
struct DynamicSymbol {
    std::string   name;
    // STT_FUNC (or STT_GNU_IFUNC). Load-bearing rather than informational: a
    // copy relocation moves DATA out of a shared library into the image that
    // links it, so it is never a function. A defined FUNC in an executable's
    // dynamic symbol table therefore has exactly one cause — the linker
    // exported it so that some shared object's reference would bind to it.
    bool          isFunc = false;
    // A vague-linkage definition -- a template instantiation, an inline
    // function, a vtable, or the static data member of such a template --
    // which the C++ ABI emits into every translation unit that needs it and
    // expects the loader to unify across the process. That is the intended
    // behaviour, not a leak, so a caller asking "is this image providing
    // something twice" has to be able to tell it from a strong definition that
    // displaces a library's own.
    //
    // TWO BINDINGS SAY IT, NOT ONE. `STB_WEAK` is the portable spelling;
    // `STB_GNU_UNIQUE` is what GCC emits for the static data of an inline
    // entity so that the loader keeps exactly one copy even across RTLD_LOCAL
    // (libstdc++'s `__from_chars_alnum_to_val_table<false>::value`, measured).
    // Reading only the first reported seven such objects as a program
    // displacing libstdc++ (#646 F3). See `is_vague_linkage_binding`.
    bool          isWeak = false;
    std::uint64_t value = 0;   // st_value; the key a copy relocation matches
};

// Is a symbol of this binding a vague-linkage definition the loader unifies?
// `STB_WEAK` (2) and `STB_GNU_UNIQUE` (10); every other binding is either
// strong (`STB_GLOBAL`) or not visible to the loader.
constexpr bool is_vague_linkage_binding(unsigned char binding) {
    return binding == 2 || binding == 10;
}

// The names an ELF RELOCATABLE object (`.o`) defines with external linkage:
// GLOBAL, WEAK and GNU_UNIQUE entries of `.symtab` whose section index is not
// SHN_UNDEF. Used to attribute a definition to the object that contributed it,
// which a linked image no longer records.
std::expected<std::vector<std::string>, std::string>
defined_object_symbols(const std::filesystem::path& object);

// The names an ELF relocatable object REFERENCES and does not define: GLOBAL
// and WEAK entries of `.symtab` with section index SHN_UNDEF. What the island
// check of a C++ runtime reads (design 2026-10-26 §6.3, condition 4): which
// runtime symbols an object compiled against another runtime will bind to.
std::expected<std::vector<std::string>, std::string>
undefined_object_symbols(const std::filesystem::path& object);

// One undefined entry of an image's DYNAMIC symbol table, with the version
// it was linked against (`GLIBCXX_3.4`, `CXXABI_1.3`; empty for none). The
// version names the library that answered the reference at link time, which
// is what the island check reads (condition 5): an image whose own C++
// runtime is embedded must not import the ABI layer at the other runtime's
// versions.
struct VersionedImport {
    std::string name;
    std::string version;
    std::string library;   // the soname that carries the version (`vn_file`); empty without one
};
std::expected<std::vector<VersionedImport>, std::string>
versioned_dynamic_imports(const std::filesystem::path& image);

// The names an image's DYNAMIC symbol table DEFINES, each with the version node it defines it under
// (the default one where there are several; empty for none) and whether its visibility is protected,
// so that the image's own references do not reach another definition.
struct DynamicExport {
    std::string              version;
    bool                     isProtected = false;
    std::vector<std::string> versions;   // every node it is defined under, the one above among them
};
std::expected<std::map<std::string, DynamicExport>, std::string>
versioned_dynamic_exports(const std::filesystem::path& image);

// The GNU build-id of an image and where it lies in the file: what a debugger finds the image's debug file by. Either
// class; none for a file that holds none.
struct BuildId {
    std::uint64_t at = 0;
    std::string   bytes;
};
std::optional<BuildId> build_id(const std::filesystem::path& image);

// What an ELF object's DYNAMIC symbol table says it provides.
//
// Deliberately not folded into ElfRuntimeFacts: every caller of
// inspect_elf_runtime would then pay for a symbol-table walk, and the runtime
// closure check — which runs on every changed artifact — does not need one.
struct DynamicSymbols {
    // GLOBAL/WEAK entries with st_shndx != SHN_UNDEF.
    std::vector<DynamicSymbol> defined;
    // The whole table, including undefined imports. This is the DENOMINATOR a
    // report quotes: "0 of 217" and "not measured" must not read the same.
    std::size_t                total = 0;
    // Addresses named by an R_<machine>_COPY relocation.
    //
    // ADDRESS, not name, and that distinction is measured rather than
    // reasoned: glibc's `environ` is a WEAK alias of `__environ` at the same
    // address, and only `__environ` appears in the relocation table. Matching
    // by name reports `environ` as a hijacked symbol in every single
    // dynamically linked executable.
    std::set<std::uint64_t>    copyRelocations;
    // Did we recognise this object's machine well enough to know its COPY
    // relocation type? False means the copy-relocation set above is EMPTY
    // BECAUSE IT WAS NOT COMPUTED, not because there are none — a caller must
    // report "not evaluated" rather than "clean".
    bool                       copyRelocationsKnown = false;
    // Does this object have a dynamic symbol table at all? A fully static
    // link has none, and "nothing to check" is a different answer from
    // "checked and found nothing".
    bool                       present = false;
};

// Read the dynamic symbol table and the copy relocations of one ELF object.
std::expected<DynamicSymbols, std::string>
inspect_dynamic_symbols(const std::filesystem::path& object);

RuntimeResolution resolve_runtime_closure(
    const std::filesystem::path& artifact,
    const mcpp::runtime::RuntimeBinding& binding,
    std::span<const std::filesystem::path> additionalSearchDirs = {});

// `hostLibsAllowed` mirrors `[build] allow_host_libs` (and
// `MCPP_ALLOW_HOST_LIBS`). It is the user's explicit statement that this build
// reaches outside the sandbox on purpose, and it already switches off the
// link-time hermeticity check. It has to switch off the RUN-time proof for the
// same reason: once resolution is the user's responsibility, mcpp can no longer
// claim the artifact is unstartable — they may run it under LD_LIBRARY_PATH, or
// on a machine where the library is installed where the private loader looks.
// One declaration, one meaning, both phases.
RuntimeVerdict validate_runtime_artifact(
    const std::filesystem::path& artifact,
    const mcpp::runtime::RuntimeBinding& binding,
    const RuntimeResolution& resolution,
    bool hostLibsAllowed = false);

// A LIBRARY LOADED BY `dlopen` IS LOOKED UP FROM THE OBJECT THAT LOADS IT
// (design 2026-11-21, offline and toolchain defaults §3.10). `soname` is
// required by a package whose shared objects are in `originDirs`; the objects
// of `resolution` there load it, or the executable when the closure holds none
// of them. A SONAME already in the closure is the loaded object and answers.
// Returns the object that cannot reach it and the directories it searches, or
// none when every origin reaches it.
struct DlopenUnreachable {
    std::filesystem::path              object;
    std::vector<std::filesystem::path> searched;
};
std::optional<DlopenUnreachable> dlopen_unreachable(
    const RuntimeResolution& resolution,
    const mcpp::runtime::RuntimeBinding& binding,
    std::span<const std::filesystem::path> additionalSearchDirs,
    std::string_view soname,
    std::span<const std::filesystem::path> originDirs);

// THE SURFACE NOTHING ELSE WALKS.
//
// `resolve_runtime_closure` above is seeded with the artifact and follows
// DT_NEEDED. A library a package published through `runtime.library_dirs`
// exists precisely because something will `dlopen` it, so no link-time edge
// names it and it is outside that closure BY CONSTRUCTION, not by oversight.
//
// Measured (mcpp#596): a farm of twenty-five libraries, two of which could not
// load at all -- one needing `libnvidia-ml.so.1`, one needing
// `libOpenCL.so.1`, neither on the search path -- while the build reported no
// diagnostic, because nothing had asked. The program then aborted at run time
// with no message.
//
// mcpp is the only component that can answer this: it computed the whole
// search path, and under a hermetic binding nothing else will be consulted.
// The check is provider-agnostic -- it knows nothing of SYCL, CUDA or Unified
// Runtime, and must not, for the reason `test_runtime_contract` states.
struct DlopenSurfaceFinding {
    std::filesystem::path member;   // the library that cannot be satisfied
    std::string           soname;   // what it needs
    // Present as an entry but pointing nowhere. The host-driver sentinels
    // create deliberately dangling links so that installing a driver later
    // self-heals every consumer, so this is the MACHINE's answer and never an
    // error. `Missing` is the packaging gap.
    bool                  dangling = false;
};

struct DlopenSurfaceReport {
    // THE DENOMINATORS. "No findings" and "nothing was examined" are the two
    // readings that must not be spelled the same: a directory that failed to
    // build enumerates nothing, and every per-member test then passes.
    std::size_t members = 0;   // versioned sonames found in the directories
    std::size_t walked  = 0;   // whose own DT_NEEDED was read
    std::vector<DlopenSurfaceFinding> findings;
};

//
// `alsoProvided` names SONAMEs this build produces itself. An artifact carries
// its SONAME in the object rather than in its filename -- mcpp links
// `bin/libopencl.so` whose SONAME is `libOpenCL.so.1`, and the alias under the
// SONAME is created by a later step -- so a filename search reports the
// library as missing while it is being produced. Measured: `mcpp test` calls
// this twice and only the second call saw the alias.
DlopenSurfaceReport inspect_dlopen_surface(
    std::span<const std::filesystem::path> surfaceDirs,
    const mcpp::runtime::RuntimeBinding& binding,
    std::span<const std::filesystem::path> searchDirs,
    std::span<const std::string> alsoProvided = {});

} // namespace mcpp::runtime::elf

module :private;

namespace mcpp::runtime::elf {

std::string_view to_string(SearchPathTag tag) {
    switch (tag) {
        case SearchPathTag::None:    return "none";
        case SearchPathTag::Rpath:   return "DT_RPATH";
        case SearchPathTag::Runpath: return "DT_RUNPATH";
        case SearchPathTag::Both:    return "DT_RPATH+DT_RUNPATH";
    }
    return "none";
}

} // namespace mcpp::runtime::elf

namespace mcpp::runtime::elf {
namespace detail {

constexpr std::uint32_t kPtLoad = 1;
constexpr std::uint32_t kPtDynamic = 2;
constexpr std::uint32_t kPtInterp = 3;

constexpr std::uint64_t kDtNull = 0;
constexpr std::uint64_t kDtNeeded = 1;
constexpr std::uint64_t kDtStrtab = 5;
constexpr std::uint64_t kDtStrsz = 10;
constexpr std::uint64_t kDtRpath = 15;
constexpr std::uint64_t kDtSoname = 14;
constexpr std::uint64_t kDtRunpath = 29;
constexpr std::uint64_t kDtFlags = 30;
constexpr std::uint64_t kDfStaticTls = 0x10;
constexpr std::uint32_t kPtTls = 7;
constexpr std::uint64_t kDtVerdef = 0x6ffffffc;
constexpr std::uint64_t kDtVerdefnum = 0x6ffffffd;
constexpr std::uint64_t kDtVerneed = 0x6ffffffe;
constexpr std::uint64_t kDtVerneednum = 0x6fffffff;
constexpr std::uint64_t kDtHash = 4;
constexpr std::uint64_t kDtSymtab = 6;
constexpr std::uint64_t kDtRela = 7;
constexpr std::uint64_t kDtRelasz = 8;
constexpr std::uint64_t kDtSyment = 11;
constexpr std::uint64_t kDtGnuHash = 0x6ffffef5;

// Elf64_Sym / Elf64_Rela are both 24 bytes. This reader is ELF64-only (the
// dynamic-entry stride above is 16), so there is no 32-bit variant to carry.
constexpr std::uint64_t kSymEntrySize  = 24;
constexpr std::uint64_t kRelaEntrySize = 24;

constexpr unsigned char kStbWeak     = 2;
constexpr unsigned char kSttObject   = 1;
constexpr unsigned char kSttFunc     = 2;
constexpr unsigned char kSttGnuIfunc = 10;
constexpr unsigned char kStbLocal    = 0;

// The COPY relocation type, per machine.
//
// Machine-dependent by nature, and the table is EXHAUSTIVE-BY-REFUSAL rather
// than by guessing: an unlisted machine returns nullopt, and the caller then
// says "not evaluated" instead of treating every defined data symbol as a
// conflict. A wrong constant here would report a clean image as broken on an
// architecture nobody tested, which is worse than declining to answer.
std::optional<std::uint32_t> copy_relocation_type(std::uint16_t machine) {
    switch (machine) {
        case 3:   return 5;      // EM_386        R_386_COPY
        case 20:  return 19;     // EM_PPC        R_PPC_COPY
        case 21:  return 19;     // EM_PPC64      R_PPC64_COPY
        case 22:  return 9;      // EM_S390       R_390_COPY
        case 40:  return 20;     // EM_ARM        R_ARM_COPY
        case 62:  return 5;      // EM_X86_64     R_X86_64_COPY
        case 183: return 1024;   // EM_AARCH64    R_AARCH64_COPY
        case 243: return 4;      // EM_RISCV      R_RISCV_COPY
        case 258: return 4;      // EM_LOONGARCH  R_LARCH_COPY
        default:  return std::nullopt;
    }
}

// A FILE READ WHERE IT IS ASKED ABOUT, a block at a time. What says how a program
// starts -- its headers, its dynamic section, that section's strings -- is a few
// kilobytes of it, and after every link the program and each library it loads are
// asked (measured: 56 ms of a build of 1.2 s was the reading of their other bytes).
class FileBytes {
public:
    bool open(const std::filesystem::path& file) {
        input_.open(file, std::ios::binary | std::ios::ate);
        const std::streamoff end = input_ ? static_cast<std::streamoff>(input_.tellg()) : -1;
        if (end < 0) return false;
        size_ = static_cast<std::uint64_t>(end);
        return true;
    }
    std::uint64_t size() const { return size_; }
    // Within `size()`; a part the system does not give reads as zeros.
    unsigned char operator[](std::uint64_t off) const {
        if (!last_ || off / kBlock != at_) {
            at_ = off / kBlock;
            last_ = &block(at_);
        }
        return static_cast<unsigned char>((*last_)[off % kBlock]);
    }

private:
    static constexpr std::uint64_t kBlock = 1 << 16;
    using Block = std::vector<char>;

    const Block& block(std::uint64_t n) const {
        auto& b = blocks_[n];
        if (b.empty()) {
            b.resize(kBlock);
            input_.clear();
            input_.seekg(static_cast<std::streamoff>(n * kBlock));
            input_.read(b.data(), static_cast<std::streamsize>(std::min(kBlock, size_ - n * kBlock)));
        }
        return b;
    }

    std::uint64_t                         size_ = 0;
    mutable std::ifstream                 input_;
    mutable std::map<std::uint64_t, Block> blocks_;
    mutable std::uint64_t                 at_ = 0;
    mutable const Block*                  last_ = nullptr;
};

struct Reader {
    FileBytes bytes;

    bool load(const std::filesystem::path& file) { return bytes.open(file); }

    bool range(std::uint64_t off, std::uint64_t size) const {
        return off <= bytes.size() && size <= bytes.size() - off;
    }

    std::optional<std::uint16_t> u16(std::uint64_t off) const {
        if (!range(off, 2)) return std::nullopt;
        return static_cast<std::uint16_t>(bytes[off])
             | static_cast<std::uint16_t>(bytes[off + 1] << 8);
    }

    std::optional<std::uint32_t> u32(std::uint64_t off) const {
        if (!range(off, 4)) return std::nullopt;
        std::uint32_t value = 0;
        for (int i = 3; i >= 0; --i)
            value = (value << 8) | bytes[off + static_cast<std::uint64_t>(i)];
        return value;
    }

    std::optional<std::uint64_t> u64(std::uint64_t off) const {
        if (!range(off, 8)) return std::nullopt;
        std::uint64_t value = 0;
        for (int i = 7; i >= 0; --i)
            value = (value << 8) | bytes[off + static_cast<std::uint64_t>(i)];
        return value;
    }

    std::optional<std::string> cstr(std::uint64_t off,
                                    std::uint64_t limit) const {
        if (!range(off, 1) || limit == 0) return std::nullopt;
        const auto end = std::min<std::uint64_t>(bytes.size(), off + limit);
        std::string out;
        for (auto p = off; p < end; ++p) {
            if (bytes[p] == 0) return out;
            out.push_back(static_cast<char>(bytes[p]));
        }
        return std::nullopt;
    }
};

struct Segment {
    std::uint32_t type = 0;
    std::uint64_t offset = 0;
    std::uint64_t vaddr = 0;
    std::uint64_t filesz = 0;
};

std::optional<std::uint64_t>
vaddr_to_offset(std::span<const Segment> segments,
                std::uint64_t address,
                std::uint64_t size = 1) {
    for (auto const& segment : segments) {
        if (segment.type != kPtLoad || address < segment.vaddr) continue;
        auto delta = address - segment.vaddr;
        if (delta <= segment.filesz && size <= segment.filesz - delta)
            return segment.offset + delta;
    }
    return std::nullopt;
}

void sort_unique(std::vector<std::string>& values) {
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
}

void stable_unique(std::vector<std::string>& values) {
    std::vector<std::string> out;
    for (auto& value : values) {
        if (std::ranges::find(out, value) == out.end())
            out.push_back(std::move(value));
    }
    values = std::move(out);
}

void append_path_list(std::vector<std::string>& out, std::string_view value) {
    for (std::size_t start = 0; start <= value.size();) {
        auto end = value.find(':', start);
        auto item = value.substr(start, end == std::string_view::npos
            ? std::string_view::npos : end - start);
        if (!item.empty()) out.emplace_back(item);
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
}

std::filesystem::path comparable_path(const std::filesystem::path& path) {
    if (path.empty()) return {};
    return mcpp::libs::path_identity::resolved(path);
}

bool same_path(const std::filesystem::path& lhs,
               const std::filesystem::path& rhs) {
    return !lhs.empty() && !rhs.empty()
        && comparable_path(lhs) == comparable_path(rhs);
}

std::string canonical_text(const std::filesystem::path& path) {
    return comparable_path(path).generic_string();
}

std::string expand_origin(std::string value, const ElfRuntimeFacts& object) {
    const auto origin = (object.origin.empty() ? object.artifact.parent_path() : object.origin)
                            .generic_string();
    for (auto token : {std::string_view("${ORIGIN}"), std::string_view("$ORIGIN")}) {
        for (auto pos = value.find(token); pos != std::string::npos;
             pos = value.find(token, pos + origin.size()))
            value.replace(pos, token.size(), origin);
    }
    return value;
}

void append_unique_path(std::vector<std::filesystem::path>& out,
                        std::filesystem::path path) {
    if (path.empty()) return;
    path = path.lexically_normal();
    if (std::ranges::find(out, path) == out.end()) out.push_back(std::move(path));
}

std::vector<std::filesystem::path> host_library_dirs() {
    std::vector<std::filesystem::path> out;
    const auto arch = std::string(mcpp::toolchain::platform::host_arch);
    std::string triple;
    if (arch == "x86_64") triple = "x86_64-linux-gnu";
    else if (arch == "aarch64") triple = "aarch64-linux-gnu";
    if (!triple.empty()) {
        out.emplace_back(std::filesystem::path("/lib") / triple);
        out.emplace_back(std::filesystem::path("/usr/lib") / triple);
    }
    out.emplace_back("/lib64");
    out.emplace_back("/usr/lib64");
    out.emplace_back("/lib");
    out.emplace_back("/usr/lib");
    return out;
}

// THE DIRECTORIES THE LOADER SEARCHES FOR A LIBRARY `requester` LOADS, by
// DT_NEEDED or by `dlopen` (glibc's rule, design 2026-11-21, offline and
// toolchain defaults §3.10): its DT_RUNPATH when it has one, else its own
// DT_RPATH and those of the objects that loaded it; then the loader's own
// directories. `additionalSearchDirs` are entries of the executable's DT_RPATH
// the plan states (the SubOS farm), so an object with DT_RUNPATH does not see
// them either: measured with two minimal objects, a library carrying
// DT_RUNPATH does not find, by `dlopen`, a library only the executable's
// DT_RPATH names, and finds it without DT_RUNPATH.
std::vector<std::filesystem::path> search_dirs_of(
    const ElfRuntimeFacts& requester,
    const mcpp::runtime::RuntimeBinding& binding,
    std::span<const std::filesystem::path> additionalSearchDirs,
    std::span<const std::string> inheritedRpaths) {
    std::vector<std::filesystem::path> dirs;
    for (auto const& raw : requester.runpaths)
        append_unique_path(dirs, expand_origin(raw, requester));
    // DT_RPATH IS INHERITED DOWN THE DEPENDENCY CHAIN; DT_RUNPATH IS NOT.
    //
    // The loader searches the DT_RPATH of every object on the chain that
    // loaded this one, not just this object's own. Modelling only the
    // requester's list reported a library as unfindable whenever a payload's
    // shared libraries depend on each other and the RPATH naming their
    // directory sits on the EXECUTABLE -- which is the ordinary shape for a
    // vendor toolkit. Measured on examples/09-heterogeneous/cann: mcpp refused
    // the build naming eight libraries, and the artifact it had just linked
    // resolved seven of them and failed on the eighth, which belongs to a
    // driver that machine does not have.
    //
    // The suppression is a property of the SEARCHING object: an object that
    // carries DT_RUNPATH uses no RPATH at all, its own or inherited. `Both` is
    // that case too, because glibc ignores DT_RPATH whenever DT_RUNPATH is
    // present.
    if (requester.searchPathTag != SearchPathTag::Runpath
        && requester.searchPathTag != SearchPathTag::Both)
        for (auto const& raw : inheritedRpaths)
            append_unique_path(dirs, expand_origin(raw, requester));
    const bool honoursRpath = requester.searchPathTag != SearchPathTag::Runpath
                              && requester.searchPathTag != SearchPathTag::Both;
    if (honoursRpath)
        for (auto const& dir : additionalSearchDirs) append_unique_path(dirs, dir);
    for (auto const& dir : binding.libraryDirs) append_unique_path(dirs, dir);
    // NOTE: the SubOS farm is NOT read from the binding here.
    //
    // It reaches this function through `additionalSearchDirs`, which the caller
    // builds from the PLAN — and the plan is where the guards live (no farm for
    // a cross target, none for a non-ELF format). Reading `binding.searchDirs`
    // directly would put this host's x86_64 farm on the search path of an
    // aarch64 artifact that has no such entry in its DT_RPATH, and report a
    // pass the target machine will not honour. The model must look exactly
    // where the artifact looks, no wider.
    //
    // The host loader's built-in defaults — ONLY when the artifact runs under
    // the host loader.
    //
    // A hermetic artifact's PT_INTERP names a private loader compiled with a
    // different default path, so adding /usr/lib here models the wrong loader.
    // Measured: a GL program that cannot start was reported `validation: pass`
    // because the HOST happened to have libGL.so.1 and the model found it
    // there. When the model and the artifact disagree about which loader runs,
    // the model wins the report and the artifact wins reality.
    if (!binding.hermetic())
        for (auto const& dir : host_library_dirs()) append_unique_path(dirs, dir);

    return dirs;
}

std::optional<std::filesystem::path> resolve_needed(
    std::string_view soname,
    const ElfRuntimeFacts& requester,
    const mcpp::runtime::RuntimeBinding& binding,
    std::span<const std::filesystem::path> additionalSearchDirs,
    std::span<const std::string> inheritedRpaths) {
    std::filesystem::path named(soname);
    std::error_code ec;
    if (named.has_parent_path()) {
        auto candidate = named.is_absolute()
            ? named : requester.artifact.parent_path() / named;
        if (std::filesystem::is_regular_file(candidate, ec))
            return candidate.lexically_normal();
        return std::nullopt;
    }

    const auto dirs = search_dirs_of(requester, binding, additionalSearchDirs, inheritedRpaths);
    for (auto const& dir : dirs) {
        auto candidate = dir / named;
        ec.clear();
        if (std::filesystem::is_regular_file(candidate, ec))
            return candidate.lexically_normal();
    }
    return std::nullopt;
}

std::optional<std::vector<unsigned>> glibc_version(std::string_view value) {
    constexpr std::string_view prefix = "GLIBC_";
    if (!value.starts_with(prefix)) return std::nullopt;
    value.remove_prefix(prefix.size());
    if (value.empty()) return std::nullopt;
    std::vector<unsigned> parts;
    for (std::size_t start = 0; start <= value.size();) {
        auto end = value.find('.', start);
        auto part = value.substr(start, end == std::string_view::npos
            ? std::string_view::npos : end - start);
        if (part.empty() || !std::ranges::all_of(part, [](unsigned char c) {
                return std::isdigit(c) != 0;
            }))
            return std::nullopt;
        try {
            parts.push_back(static_cast<unsigned>(std::stoul(std::string(part))));
        } catch (...) {
            return std::nullopt;
        }
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return parts;
}

int compare_versions(std::span<const unsigned> lhs,
                     std::span<const unsigned> rhs) {
    const auto count = std::max(lhs.size(), rhs.size());
    for (std::size_t i = 0; i < count; ++i) {
        auto a = i < lhs.size() ? lhs[i] : 0;
        auto b = i < rhs.size() ? rhs[i] : 0;
        if (a < b) return -1;
        if (a > b) return 1;
    }
    return 0;
}

// How many entries does `.dynsym` have?
//
// The dynamic section does not say. Both hash tables do, in different ways,
// and which one exists is a link-time choice mcpp does not make: its own
// binaries carry BOTH (`--hash-style=both`), while distribution binaries on
// this machine carry GNU_HASH alone — measured on /usr/bin/git and /usr/bin/ls.
// So both readers are required; neither is a fallback for exotic cases.
std::optional<std::uint64_t> dynsym_count_from_sysv_hash(
    const Reader& reader, std::uint64_t hashOffset) {
    // struct { uint32 nbucket; uint32 nchain; ... } — nchain IS the symbol
    // count, because every symbol occupies one chain slot.
    auto nchain = reader.u32(hashOffset + 4);
    if (!nchain) return std::nullopt;
    return *nchain;
}

std::optional<std::uint64_t> dynsym_count_from_gnu_hash(
    const Reader& reader, std::uint64_t hashOffset) {
    auto nbuckets   = reader.u32(hashOffset);
    auto symoffset  = reader.u32(hashOffset + 4);
    auto bloomSize  = reader.u32(hashOffset + 8);
    if (!nbuckets || !symoffset || !bloomSize) return std::nullopt;
    if (*nbuckets > (1u << 24) || *bloomSize > (1u << 24)) return std::nullopt;

    // GNU_HASH omits the first `symoffset` symbols (the undefined ones), so
    // with no hashed symbol at all the table is exactly that long.
    const auto bucketsAt = hashOffset + 16
                         + static_cast<std::uint64_t>(*bloomSize) * 8;
    std::uint32_t maxIndex = 0;
    for (std::uint32_t i = 0; i < *nbuckets; ++i) {
        auto bucket = reader.u32(bucketsAt + static_cast<std::uint64_t>(i) * 4);
        if (!bucket) return std::nullopt;
        maxIndex = std::max(maxIndex, *bucket);
    }
    if (maxIndex < *symoffset) return *symoffset;

    // Walk the chain of the highest bucket to its terminator (low bit set).
    const auto chainAt = bucketsAt + static_cast<std::uint64_t>(*nbuckets) * 4;
    std::uint32_t index = maxIndex;
    for (std::uint32_t guard = 0; guard < (1u << 24); ++guard) {
        auto word = reader.u32(chainAt
            + static_cast<std::uint64_t>(index - *symoffset) * 4);
        if (!word) return std::nullopt;
        if (*word & 1u) return static_cast<std::uint64_t>(index) + 1;
        ++index;
    }
    return std::nullopt;
}

} // namespace detail

std::expected<DynamicSymbols, std::string>
inspect_dynamic_symbols(const std::filesystem::path& object) {
    detail::Reader reader;
    if (!reader.load(object)) return std::unexpected(std::format(
        "cannot open ELF object '{}'", object.string()));

    if (reader.bytes.size() < 0x40
        || reader.bytes[0] != 0x7f || reader.bytes[1] != 'E'
        || reader.bytes[2] != 'L' || reader.bytes[3] != 'F')
        return std::unexpected(std::format(
            "object '{}' is not ELF", object.string()));
    if (reader.bytes[4] != 2 || reader.bytes[5] != 1)
        return std::unexpected(std::format(
            "object '{}' is not ELF64 little-endian", object.string()));

    auto machine   = reader.u16(0x12);
    auto phoff     = reader.u64(0x20);
    auto phentsize = reader.u16(0x36);
    auto phnum     = reader.u16(0x38);
    if (!machine || !phoff || !phentsize || !phnum || *phentsize < 0x38
        || *phnum > 4096
        || !reader.range(*phoff, static_cast<std::uint64_t>(*phentsize) * *phnum))
        return std::unexpected(std::format(
            "object '{}' has a truncated ELF program table", object.string()));

    DynamicSymbols out;

    std::vector<detail::Segment> segments;
    std::optional<detail::Segment> dynamic;
    for (std::uint16_t i = 0; i < *phnum; ++i) {
        auto off     = *phoff + static_cast<std::uint64_t>(i) * *phentsize;
        auto ptype   = reader.u32(off);
        auto poff    = reader.u64(off + 0x08);
        auto pvaddr  = reader.u64(off + 0x10);
        auto pfilesz = reader.u64(off + 0x20);
        if (!ptype || !poff || !pvaddr || !pfilesz
            || !reader.range(*poff, *pfilesz))
            return std::unexpected(std::format(
                "object '{}' has a truncated ELF segment", object.string()));
        segments.push_back(detail::Segment{*ptype, *poff, *pvaddr, *pfilesz});
        if (*ptype == detail::kPtDynamic)
            dynamic = segments.back();
    }
    // No PT_DYNAMIC: a fully static link, or a relocatable object. There is no
    // dynamic symbol table to read, and `present` stays false so the caller
    // reports "not applicable" rather than "clean".
    if (!dynamic || dynamic->filesz % 16 != 0) return out;

    std::vector<std::pair<std::uint64_t, std::uint64_t>> entries;
    for (std::uint64_t off = dynamic->offset;
         off + 16 <= dynamic->offset + dynamic->filesz; off += 16) {
        auto tag   = reader.u64(off);
        auto value = reader.u64(off + 8);
        if (!tag || !value) return std::unexpected(std::format(
            "object '{}' has a truncated dynamic entry", object.string()));
        if (*tag == detail::kDtNull) break;
        entries.emplace_back(*tag, *value);
    }
    auto first = [&](std::uint64_t tag) -> std::optional<std::uint64_t> {
        for (auto const& [candidate, value] : entries)
            if (candidate == tag) return value;
        return std::nullopt;
    };

    auto strtabAddr = first(detail::kDtStrtab);
    auto strtabSize = first(detail::kDtStrsz);
    auto symtabAddr = first(detail::kDtSymtab);
    if (!strtabAddr || !strtabSize || !symtabAddr) return out;

    auto strtab = detail::vaddr_to_offset(segments, *strtabAddr, *strtabSize);
    if (!strtab || !reader.range(*strtab, *strtabSize))
        return std::unexpected(std::format(
            "object '{}' has an unmappable dynamic string table", object.string()));

    const auto symEntrySize = first(detail::kDtSyment).value_or(detail::kSymEntrySize);
    if (symEntrySize < detail::kSymEntrySize) return std::unexpected(std::format(
        "object '{}' declares a {}-byte dynamic symbol entry", object.string(),
        symEntrySize));

    std::optional<std::uint64_t> count;
    if (auto hash = first(detail::kDtHash)) {
        if (auto at = detail::vaddr_to_offset(segments, *hash, 8))
            count = detail::dynsym_count_from_sysv_hash(reader, *at);
    }
    if (!count) {
        if (auto hash = first(detail::kDtGnuHash)) {
            if (auto at = detail::vaddr_to_offset(segments, *hash, 16))
                count = detail::dynsym_count_from_gnu_hash(reader, *at);
        }
    }
    // Neither hash table was readable. Refuse rather than guess a table
    // length: a short guess reports a clean image, which is the failure mode
    // this whole area is about.
    if (!count) return std::unexpected(std::format(
        "object '{}' has a dynamic symbol table whose length cannot be "
        "determined (neither DT_HASH nor DT_GNU_HASH is usable)",
        object.string()));
    if (*count > (1u << 24)) return std::unexpected(std::format(
        "object '{}' declares {} dynamic symbols", object.string(), *count));

    auto symtab = detail::vaddr_to_offset(segments, *symtabAddr,
                                          symEntrySize * *count);
    if (!symtab || !reader.range(*symtab, symEntrySize * *count))
        return std::unexpected(std::format(
            "object '{}' has an unmappable dynamic symbol table", object.string()));

    out.present = true;
    out.total = static_cast<std::size_t>(*count);
    for (std::uint64_t i = 0; i < *count; ++i) {
        const auto at = *symtab + i * symEntrySize;
        auto nameOffset = reader.u32(at);
        auto shndx      = reader.u16(at + 6);
        auto value      = reader.u64(at + 8);
        if (!nameOffset || !shndx || !value) return std::unexpected(std::format(
            "object '{}' has a truncated dynamic symbol", object.string()));
        if (*shndx == 0) continue;                       // SHN_UNDEF — imported
        const unsigned char info = reader.bytes[at + 4];
        const unsigned char bind = static_cast<unsigned char>(info >> 4);
        const unsigned char type = static_cast<unsigned char>(info & 0x0f);
        if (bind == detail::kStbLocal) continue;         // not participating
        if (type != detail::kSttObject && type != detail::kSttFunc
            && type != detail::kSttGnuIfunc) continue;   // sections, files, TLS
        auto name = *nameOffset < *strtabSize
            ? reader.cstr(*strtab + *nameOffset, *strtabSize - *nameOffset)
            : std::nullopt;
        if (!name || name->empty()) continue;
        out.defined.push_back(DynamicSymbol{
            .name   = std::move(*name),
            .isFunc = (type == detail::kSttFunc || type == detail::kSttGnuIfunc),
            .isWeak = is_vague_linkage_binding(bind),
            .value  = *value,
        });
    }

    // Copy relocations. Absent DT_RELA simply means there are none, which is a
    // real answer — unlike an unrecognised machine, which is not.
    if (auto type = detail::copy_relocation_type(*machine)) {
        out.copyRelocationsKnown = true;
        auto relaAddr = first(detail::kDtRela);
        auto relaSize = first(detail::kDtRelasz);
        if (relaAddr && relaSize) {
            auto rela = detail::vaddr_to_offset(segments, *relaAddr, *relaSize);
            if (!rela || !reader.range(*rela, *relaSize))
                return std::unexpected(std::format(
                    "object '{}' has an unmappable relocation table", object.string()));
            for (std::uint64_t off = 0;
                 off + detail::kRelaEntrySize <= *relaSize;
                 off += detail::kRelaEntrySize) {
                auto offset = reader.u64(*rela + off);
                auto info   = reader.u64(*rela + off + 8);
                if (!offset || !info) return std::unexpected(std::format(
                    "object '{}' has a truncated relocation", object.string()));
                if (static_cast<std::uint32_t>(*info & 0xffffffffull) == *type)
                    out.copyRelocations.insert(*offset);
            }
        }
    }
    return out;
}

namespace {
std::expected<std::vector<std::string>, std::string>
object_symbols(const std::filesystem::path& object, bool defined);
}

std::expected<std::vector<std::string>, std::string>
defined_object_symbols(const std::filesystem::path& object) {
    return object_symbols(object, true);
}

std::expected<std::vector<std::string>, std::string>
undefined_object_symbols(const std::filesystem::path& object) {
    return object_symbols(object, false);
}

std::optional<BuildId> build_id(const std::filesystem::path& image) {
    detail::Reader r;
    if (!r.load(image) || !r.range(0, 0x34) || r.bytes[0] != 0x7f || r.bytes[1] != 'E' || r.bytes[2] != 'L'
        || r.bytes[3] != 'F' || r.bytes[5] != 1)
        return std::nullopt;
    constexpr std::uint32_t kPtNote = 4, kNtGnuBuildId = 3;
    const bool wide = r.bytes[4] == 2;
    const auto word = [&](std::uint64_t at) { return wide ? r.u64(at).value_or(0) : std::uint64_t{r.u32(at).value_or(0)}; };
    const auto padded = [](std::uint64_t n) { return (n + 3) & ~std::uint64_t{3}; };
    const auto table = word(wide ? 0x20 : 0x1c);
    const std::uint64_t stride = r.u16(wide ? 0x36 : 0x2a).value_or(0), count = r.u16(wide ? 0x38 : 0x2c).value_or(0);
    for (std::uint64_t i = 0; i < count; ++i) {
        const auto header = table + i * stride;
        if (r.u32(header).value_or(0) != kPtNote) continue;
        const auto begin = word(header + (wide ? 0x08 : 0x04)), size = word(header + (wide ? 0x20 : 0x10));
        if (!r.range(begin, size)) continue;
        for (auto at = begin; at + 12 <= begin + size;) {
            const auto name = *r.u32(at), length = *r.u32(at + 4), type = *r.u32(at + 8);
            const auto text = at + 12 + padded(name);
            if (!r.range(text, length)) break;
            if (type == kNtGnuBuildId && r.cstr(at + 12, name) == "GNU") {
                BuildId id{text, {}};
                for (std::uint64_t k = 0; k < length; ++k) id.bytes.push_back(static_cast<char>(r.bytes[text + k]));
                return id;
            }
            at = text + padded(length);
        }
    }
    return std::nullopt;
}

namespace {

// The dynamic symbol table of an ELF64 image and the sections that version it.
struct VersionedTable {
    struct Sec { std::uint32_t type = 0; std::uint64_t offset = 0, size = 0; std::uint32_t link = 0; };
    detail::Reader   reader;
    std::vector<Sec> secs;
    Sec              dynsym, dynstr, versym, verneed, verdef;   // `type` 0: the image has none
};

std::expected<VersionedTable, std::string> versioned_table(const std::filesystem::path& image) {
    VersionedTable t;
    auto& reader = t.reader;
    if (!reader.load(image)) return std::unexpected(std::format(
        "cannot open ELF image '{}'", image.string()));
    if (reader.bytes.size() < 0x40 || reader.bytes[0] != 0x7f || reader.bytes[1] != 'E'
        || reader.bytes[2] != 'L' || reader.bytes[3] != 'F')
        return std::unexpected(std::format("image '{}' is not ELF", image.string()));
    if (reader.bytes[4] != 2 || reader.bytes[5] != 1)
        return std::unexpected(std::format("image '{}' is not ELF64 little-endian", image.string()));
    auto shoff = reader.u64(0x28);
    auto shentsize = reader.u16(0x3A);
    auto shnum = reader.u16(0x3C);
    if (!shoff || !shentsize || !shnum || *shentsize < 0x40 || *shnum > 65000
        || !reader.range(*shoff, static_cast<std::uint64_t>(*shentsize) * *shnum))
        return std::unexpected(std::format("image '{}' has a truncated section table", image.string()));
    t.secs.resize(*shnum);
    for (std::uint16_t i = 0; i < *shnum; ++i) {
        const auto at = *shoff + static_cast<std::uint64_t>(i) * *shentsize;
        t.secs[i] = {reader.u32(at + 0x04).value_or(0), reader.u64(at + 0x18).value_or(0),
                     reader.u64(at + 0x20).value_or(0), reader.u32(at + 0x28).value_or(0)};
    }
    constexpr std::uint32_t kShtDynsym = 11, kVersym = 0x6fffffff, kVerneed = 0x6ffffffe, kVerdef = 0x6ffffffd;
    for (auto const& sec : t.secs) {
        if (sec.type == kShtDynsym) t.dynsym = sec;
        else if (sec.type == kVersym) t.versym = sec;
        else if (sec.type == kVerneed) t.verneed = sec;
        else if (sec.type == kVerdef) t.verdef = sec;
    }
    if (t.dynsym.type && t.dynsym.link < t.secs.size()) t.dynstr = t.secs[t.dynsym.link];
    else t.dynsym = {};
    return t;
}

// The entry `i` of the dynamic symbol table: its name, whether it is defined, and its version index.
struct VersionedEntry { std::string name; std::uint16_t shndx = 0, version = 0; unsigned char bind = 0, visibility = 0; };

std::optional<VersionedEntry> versioned_entry(const VersionedTable& t, std::uint64_t i) {
    auto const& reader = t.reader;
    const auto sym = t.dynsym.offset + i * detail::kSymEntrySize;
    auto nameOff = reader.u32(sym);
    auto shndx = reader.u16(sym + 6);
    if (!nameOff || !shndx || *nameOff >= t.dynstr.size) return std::nullopt;
    auto name = reader.cstr(t.dynstr.offset + *nameOff, t.dynstr.size - *nameOff);
    if (!name || name->empty()) return std::nullopt;
    VersionedEntry out{std::move(*name), *shndx, 0, static_cast<unsigned char>(reader.bytes[sym + 4] >> 4),
                       static_cast<unsigned char>(reader.bytes[sym + 5] & 3)};
    if (t.versym.type && reader.range(t.versym.offset + i * 2, 2))
        out.version = reader.u16(t.versym.offset + i * 2).value_or(0);
    return out;
}

}  // namespace

std::expected<std::vector<VersionedImport>, std::string>
versioned_dynamic_imports(const std::filesystem::path& image) {
    auto table = versioned_table(image);
    if (!table) return std::unexpected(table.error());
    auto const& t = *table;
    auto const& reader = t.reader;
    std::vector<VersionedImport> out;
    if (!t.dynsym.type) return out;   // static: no imports
    // Version index -> name, from the needed-version records.
    std::map<std::uint16_t, std::string> versionName, versionLibrary;
    if (t.verneed.type && t.verneed.link < t.secs.size() && reader.range(t.verneed.offset, t.verneed.size)) {
        const auto& vstr = t.secs[t.verneed.link];
        std::uint64_t at = t.verneed.offset;
        for (int guard = 0; guard < 4096; ++guard) {
            auto cnt = reader.u16(at + 2); auto aux = reader.u32(at + 8); auto next = reader.u32(at + 12);
            if (!cnt || !aux || !next) break;
            std::string file;
            if (auto off = reader.u32(at + 4); off && *off < vstr.size)
                file = reader.cstr(vstr.offset + *off, vstr.size - *off).value_or("");
            std::uint64_t a = at + *aux;
            for (std::uint16_t k = 0; k < *cnt; ++k) {
                auto other = reader.u16(a + 6); auto nameOff = reader.u32(a + 8); auto anext = reader.u32(a + 12);
                if (!other || !nameOff || !anext) break;
                if (*nameOff < vstr.size)
                    if (auto n = reader.cstr(vstr.offset + *nameOff, vstr.size - *nameOff))
                        versionName[static_cast<std::uint16_t>(*other & 0x7fff)] = *n;
                versionLibrary[static_cast<std::uint16_t>(*other & 0x7fff)] = file;
                if (*anext == 0) break;
                a += *anext;
            }
            if (*next == 0) break;
            at += *next;
        }
    }
    const auto count = t.dynsym.size / detail::kSymEntrySize;
    for (std::uint64_t i = 1; i < count; ++i) {
        auto entry = versioned_entry(t, i);
        if (!entry || entry->shndx != 0) continue;           // defined
        std::string version, library;
        if (auto it = versionName.find(static_cast<std::uint16_t>(entry->version & 0x7fff)); it != versionName.end()) {
            version = it->second;
            library = versionLibrary[it->first];
        }
        out.push_back({std::move(entry->name), std::move(version), std::move(library)});
    }
    return out;
}

std::expected<std::map<std::string, DynamicExport>, std::string>
versioned_dynamic_exports(const std::filesystem::path& image) {
    auto table = versioned_table(image);
    if (!table) return std::unexpected(table.error());
    auto const& t = *table;
    auto const& reader = t.reader;
    std::map<std::string, DynamicExport> out;
    if (!t.dynsym.type) return out;
    // Version index -> name, from the version definitions; the base one (the file's own) names none.
    std::map<std::uint16_t, std::string> versionName;
    if (t.verdef.type && t.verdef.link < t.secs.size() && reader.range(t.verdef.offset, t.verdef.size)) {
        const auto& vstr = t.secs[t.verdef.link];
        std::uint64_t at = t.verdef.offset;
        for (int guard = 0; guard < 4096; ++guard) {
            auto flags = reader.u16(at + 2); auto index = reader.u16(at + 4);
            auto aux = reader.u32(at + 12); auto next = reader.u32(at + 16);
            if (!flags || !index || !aux || !next) break;
            if (auto off = reader.u32(at + *aux); off && *off < vstr.size && !(*flags & 1))
                if (auto n = reader.cstr(vstr.offset + *off, vstr.size - *off))
                    versionName[static_cast<std::uint16_t>(*index & 0x7fff)] = *n;
            if (*next == 0) break;
            at += *next;
        }
    }
    const auto count = t.dynsym.size / detail::kSymEntrySize;
    for (std::uint64_t i = 1; i < count; ++i) {
        auto entry = versioned_entry(t, i);
        if (!entry || entry->shndx == 0 || entry->bind == detail::kStbLocal) continue;
        const auto it = versionName.find(static_cast<std::uint16_t>(entry->version & 0x7fff));
        const bool isDefault = !(entry->version & 0x8000);
        auto version = it == versionName.end() ? std::string{} : it->second;
        auto [at, anew] = out.try_emplace(std::move(entry->name));
        auto& found = at->second;
        found.versions.push_back(version);
        if (!anew && !isDefault) continue;
        found.version = std::move(version);
        found.isProtected = entry->visibility == 3;   // STV_PROTECTED
    }
    return out;
}

namespace {
std::expected<std::vector<std::string>, std::string>
object_symbols(const std::filesystem::path& object, bool defined) {
    detail::Reader reader;
    if (!reader.load(object)) return std::unexpected(std::format(
        "cannot open ELF object '{}'", object.string()));

    if (reader.bytes.size() < 0x40
        || reader.bytes[0] != 0x7f || reader.bytes[1] != 'E'
        || reader.bytes[2] != 'L' || reader.bytes[3] != 'F')
        return std::unexpected(std::format(
            "object '{}' is not ELF", object.string()));
    if (reader.bytes[4] != 2 || reader.bytes[5] != 1)
        return std::unexpected(std::format(
            "object '{}' is not ELF64 little-endian", object.string()));

    // Section headers: e_shoff at 0x28, e_shentsize at 0x3A, e_shnum at 0x3C.
    auto shoff     = reader.u64(0x28);
    auto shentsize = reader.u16(0x3A);
    auto shnum     = reader.u16(0x3C);
    if (!shoff || !shentsize || !shnum || *shentsize < 0x40 || *shnum > 65000
        || !reader.range(*shoff, static_cast<std::uint64_t>(*shentsize) * *shnum))
        return std::unexpected(std::format(
            "object '{}' has a truncated section table", object.string()));

    constexpr std::uint32_t kShtSymtab = 2;
    std::vector<std::string> names;
    for (std::uint16_t i = 0; i < *shnum; ++i) {
        const auto at = *shoff + static_cast<std::uint64_t>(i) * *shentsize;
        auto type = reader.u32(at + 0x04);
        if (!type || *type != kShtSymtab) continue;
        auto offset  = reader.u64(at + 0x18);
        auto size    = reader.u64(at + 0x20);
        auto link    = reader.u32(at + 0x28);
        auto entsize = reader.u64(at + 0x38);
        if (!offset || !size || !link || !entsize
            || *entsize != detail::kSymEntrySize || *link >= *shnum
            || !reader.range(*offset, *size))
            return std::unexpected(std::format(
                "object '{}' has a malformed symbol table", object.string()));
        const auto strAt = *shoff + static_cast<std::uint64_t>(*link) * *shentsize;
        auto strOffset = reader.u64(strAt + 0x18);
        auto strSize   = reader.u64(strAt + 0x20);
        if (!strOffset || !strSize || !reader.range(*strOffset, *strSize))
            return std::unexpected(std::format(
                "object '{}' has a malformed string table", object.string()));
        for (std::uint64_t off = 0; off + detail::kSymEntrySize <= *size;
             off += detail::kSymEntrySize) {
            const auto sym = *offset + off;
            auto nameOffset = reader.u32(sym);
            auto shndx      = reader.u16(sym + 6);
            if (!nameOffset || !shndx) break;
            if ((*shndx == 0) == defined) continue;       // SHN_UNDEF: wanted only when !defined
            const unsigned char bind =
                static_cast<unsigned char>(reader.bytes[sym + 4] >> 4);
            if (bind == detail::kStbLocal) continue;
            if (*nameOffset >= *strSize) continue;
            auto name = reader.cstr(*strOffset + *nameOffset, *strSize - *nameOffset);
            if (name && !name->empty()) names.push_back(std::move(*name));
        }
    }
    std::ranges::sort(names);
    names.erase(std::ranges::unique(names).begin(), names.end());
    return names;
}
}  // namespace

std::expected<ElfRuntimeFacts, std::string>
inspect_elf_runtime(const std::filesystem::path& artifact) {
    detail::Reader reader;
    if (!reader.load(artifact)) return std::unexpected(std::format(
        "cannot open ELF artifact '{}'", artifact.string()));

    if (reader.bytes.size() < 0x40
        || reader.bytes[0] != 0x7f || reader.bytes[1] != 'E'
        || reader.bytes[2] != 'L' || reader.bytes[3] != 'F')
        return std::unexpected(std::format(
            "artifact '{}' is not ELF", artifact.string()));
    // Either class (i386's programs and images are ELF32): the header, the
    // program headers and the dynamic entries differ in width and place; the
    // strings and the version-need records do not.
    if ((reader.bytes[4] != 1 && reader.bytes[4] != 2) || reader.bytes[5] != 1)
        return std::unexpected(std::format(
            "artifact '{}' is not little-endian ELF", artifact.string()));
    const bool wide = reader.bytes[4] == 2;
    auto word = [&](std::uint64_t off) -> std::optional<std::uint64_t> {
        if (wide) return reader.u64(off);
        if (auto v = reader.u32(off)) return *v;
        return std::nullopt;
    };

    auto type = reader.u16(0x10);
    auto phoff = word(wide ? 0x20 : 0x1c);
    auto phentsize = reader.u16(wide ? 0x36 : 0x2a);
    auto phnum = reader.u16(wide ? 0x38 : 0x2c);
    if (!type || !phoff || !phentsize || !phnum || *phentsize < (wide ? 0x38 : 0x20)
        || *phnum > 4096
        || !reader.range(*phoff, static_cast<std::uint64_t>(*phentsize) * *phnum))
        return std::unexpected(std::format(
            "artifact '{}' has a truncated ELF program table", artifact.string()));

    ElfRuntimeFacts out;
    out.artifact = artifact;
    out.elfType = *type;
    std::vector<detail::Segment> segments;
    std::optional<detail::Segment> dynamic;
    for (std::uint16_t i = 0; i < *phnum; ++i) {
        auto off = *phoff + static_cast<std::uint64_t>(i) * *phentsize;
        auto ptype = reader.u32(off);
        auto poff = word(off + (wide ? 0x08 : 0x04));
        auto pvaddr = word(off + (wide ? 0x10 : 0x08));
        auto pfilesz = word(off + (wide ? 0x20 : 0x10));
        if (!ptype || !poff || !pvaddr || !pfilesz
            || !reader.range(*poff, *pfilesz))
            return std::unexpected(std::format(
                "artifact '{}' has a truncated ELF segment", artifact.string()));
        detail::Segment segment{*ptype, *poff, *pvaddr, *pfilesz};
        segments.push_back(segment);
        if (*ptype == detail::kPtDynamic) dynamic = segment;
        if (*ptype == detail::kPtTls)
            if (auto memsz = word(off + (wide ? 0x28 : 0x14))) out.tlsSize = *memsz;
        if (*ptype == detail::kPtInterp) {
            auto value = reader.cstr(*poff, *pfilesz);
            if (!value || value->empty()) return std::unexpected(std::format(
                "artifact '{}' has an invalid PT_INTERP", artifact.string()));
            out.interp = std::move(*value);
        }
    }

    if (!dynamic) return out; // static ELF or relocatable object
    const std::uint64_t entry = wide ? 16 : 8;
    if (dynamic->filesz % entry != 0) return std::unexpected(std::format(
        "artifact '{}' has a malformed PT_DYNAMIC", artifact.string()));

    std::vector<std::pair<std::uint64_t, std::uint64_t>> entries;
    for (std::uint64_t off = dynamic->offset;
         off + entry <= dynamic->offset + dynamic->filesz; off += entry) {
        auto tag = word(off);
        auto value = word(off + entry / 2);
        if (!tag || !value) return std::unexpected(std::format(
            "artifact '{}' has a truncated dynamic entry", artifact.string()));
        if (*tag == detail::kDtNull) break;
        entries.emplace_back(*tag, *value);
    }
    auto first = [&](std::uint64_t tag) -> std::optional<std::uint64_t> {
        for (auto const& [candidate, value] : entries)
            if (candidate == tag) return value;
        return std::nullopt;
    };
    if (auto flags = first(detail::kDtFlags)) out.staticTls = (*flags & detail::kDfStaticTls) != 0;
    auto strtabAddr = first(detail::kDtStrtab);
    auto strtabSize = first(detail::kDtStrsz);
    if (!strtabAddr || !strtabSize) return std::unexpected(std::format(
        "artifact '{}' has no usable dynamic string table", artifact.string()));
    auto strtab = detail::vaddr_to_offset(segments, *strtabAddr, *strtabSize);
    if (!strtab || !reader.range(*strtab, *strtabSize))
        return std::unexpected(std::format(
            "artifact '{}' has an unmappable dynamic string table", artifact.string()));
    auto dynstr = [&](std::uint64_t offset) -> std::optional<std::string> {
        if (offset >= *strtabSize) return std::nullopt;
        return reader.cstr(*strtab + offset, *strtabSize - offset);
    };

    std::vector<std::string> legacyRpaths;
    std::vector<std::string> modernRunpaths;
    for (auto const& [tag, value] : entries) {
        if (tag == detail::kDtNeeded) {
            auto name = dynstr(value);
            if (!name || name->empty()) return std::unexpected(std::format(
                "artifact '{}' has an invalid DT_NEEDED", artifact.string()));
            out.needed.push_back(std::move(*name));
        } else if (tag == detail::kDtSoname) {
            auto name = dynstr(value);
            if (!name || name->empty()) return std::unexpected(std::format(
                "artifact '{}' has an invalid DT_SONAME", artifact.string()));
            out.soname = std::move(*name);
        } else if (tag == detail::kDtRpath || tag == detail::kDtRunpath) {
            auto path = dynstr(value);
            if (!path) return std::unexpected(std::format(
                "artifact '{}' has an invalid DT_RPATH/DT_RUNPATH", artifact.string()));
            detail::append_path_list(
                tag == detail::kDtRunpath ? modernRunpaths : legacyRpaths, *path);
        }
    }
    // Record WHICH tag was present before collapsing the two lists -- the
    // collapse below is lossy and the lost bit is the one the loader-tag
    // contract is about (see SearchPathTag). Presence is keyed on the tag
    // having been seen, so a DT_RPATH holding an empty string still counts as
    // present: the loader saw the tag either way.
    if (!legacyRpaths.empty() && !modernRunpaths.empty())
        out.searchPathTag = SearchPathTag::Both;
    else if (!modernRunpaths.empty())
        out.searchPathTag = SearchPathTag::Runpath;
    else if (!legacyRpaths.empty())
        out.searchPathTag = SearchPathTag::Rpath;

    // glibc ignores legacy DT_RPATH when DT_RUNPATH exists. Preserve that
    // effective distinction while exposing one ordered search-path vector.
    out.runpaths = modernRunpaths.empty()
        ? std::move(legacyRpaths) : std::move(modernRunpaths);

    if (auto address = first(detail::kDtVerneed)) {
        auto count = first(detail::kDtVerneednum).value_or(0);
        auto table = detail::vaddr_to_offset(segments, *address, 16);
        if (!table || count > 4096) return std::unexpected(std::format(
            "artifact '{}' has an invalid GNU version-need table", artifact.string()));
        auto current = *table;
        for (std::uint64_t i = 0; i < count; ++i) {
            auto auxCount = reader.u16(current + 2);
            auto auxDelta = reader.u32(current + 8);
            auto next = reader.u32(current + 12);
            if (!auxCount || !auxDelta || !next || *auxCount > 4096
                || !reader.range(current, 16))
                return std::unexpected(std::format(
                    "artifact '{}' has a truncated GNU version-need table",
                    artifact.string()));
            auto aux = current + *auxDelta;
            for (std::uint16_t j = 0; j < *auxCount; ++j) {
                auto nameOffset = reader.u32(aux + 8);
                auto auxNext = reader.u32(aux + 12);
                if (!nameOffset || !auxNext || !reader.range(aux, 16))
                    return std::unexpected(std::format(
                        "artifact '{}' has a truncated GNU version requirement",
                        artifact.string()));
                if (auto name = dynstr(*nameOffset); name && name->starts_with("GLIBC_"))
                    out.requiredGlibcVersions.push_back(std::move(*name));
                if (j + 1 < *auxCount) {
                    if (*auxNext == 0) return std::unexpected(std::format(
                        "artifact '{}' has a broken GNU version requirement chain",
                        artifact.string()));
                    aux += *auxNext;
                }
            }
            if (i + 1 < count) {
                if (*next == 0) return std::unexpected(std::format(
                    "artifact '{}' has a broken GNU version-need chain",
                    artifact.string()));
                current += *next;
            }
        }
    }

    if (auto address = first(detail::kDtVerdef)) {
        auto count = first(detail::kDtVerdefnum).value_or(0);
        auto table = detail::vaddr_to_offset(segments, *address, 20);
        if (!table || count > 65536) return std::unexpected(std::format(
            "artifact '{}' has an invalid GNU version-definition table",
            artifact.string()));
        auto current = *table;
        for (std::uint64_t i = 0; i < count; ++i) {
            auto auxDelta = reader.u32(current + 12);
            auto next = reader.u32(current + 16);
            if (!auxDelta || !next || !reader.range(current, 20))
                return std::unexpected(std::format(
                    "artifact '{}' has a truncated GNU version-definition table",
                    artifact.string()));
            auto nameOffset = reader.u32(current + *auxDelta);
            if (!nameOffset || !reader.range(current + *auxDelta, 8))
                return std::unexpected(std::format(
                    "artifact '{}' has a truncated GNU version definition",
                    artifact.string()));
            if (auto name = dynstr(*nameOffset); name && name->starts_with("GLIBC_"))
                out.definedGlibcVersions.push_back(std::move(*name));
            if (i + 1 < count) {
                if (*next == 0) return std::unexpected(std::format(
                    "artifact '{}' has a broken GNU version-definition chain",
                    artifact.string()));
                current += *next;
            }
        }
    }

    // Search order is loader physics, not presentation: sorting RUNPATH would
    // be capable of selecting a different libc than the process itself.
    detail::stable_unique(out.runpaths);
    // DT_NEEDED order is loader semantics. Reordering it can change which
    // payload wins when two dependency search paths contain the same SONAME.
    detail::stable_unique(out.needed);
    detail::sort_unique(out.requiredGlibcVersions);
    detail::sort_unique(out.definedGlibcVersions);
    return out;
}

std::optional<DlopenUnreachable> dlopen_unreachable(
    const RuntimeResolution& resolution,
    const mcpp::runtime::RuntimeBinding& binding,
    std::span<const std::filesystem::path> additionalSearchDirs,
    std::string_view soname,
    std::span<const std::filesystem::path> originDirs) {
    auto loaded = [&](const ElfRuntimeFacts& o) {
        return o.soname == soname || o.artifact.filename() == std::filesystem::path(soname);
    };
    if (std::ranges::any_of(resolution.objects, loaded)) return std::nullopt;
    std::vector<const ElfRuntimeFacts*> origins;
    for (auto const& o : resolution.objects)
        for (auto const& dir : originDirs)
            if (detail::same_path(o.artifact.parent_path(), dir)) { origins.push_back(&o); break; }
    if (origins.empty()) origins.push_back(&resolution.artifact);
    for (const auto* origin : origins) {
        auto dirs = detail::search_dirs_of(*origin, binding, additionalSearchDirs, origin->inheritedRpaths);
        std::error_code ec;
        const bool found = std::ranges::any_of(dirs, [&](auto const& d) {
            return std::filesystem::exists(d / std::string(soname), ec);
        });
        if (!found) return DlopenUnreachable{ origin->artifact, std::move(dirs) };
    }
    return std::nullopt;
}

RuntimeResolution resolve_runtime_closure(
    const std::filesystem::path& artifact,
    const mcpp::runtime::RuntimeBinding& binding,
    std::span<const std::filesystem::path> additionalSearchDirs) {
    RuntimeResolution resolution;
    auto root = inspect_elf_runtime(artifact);
    if (!root) {
        resolution.artifact.artifact = artifact;
        resolution.unresolved.push_back(root.error());
        return resolution;
    }
    resolution.artifact = std::move(*root);
    resolution.artifactIsElf = true;

    // Each queued object carries the DT_RPATHs it inherited from the chain
    // that loaded it. Kept beside the facts rather than inside them: it is a
    // property of HOW this object was reached, and the same file reached twice
    // is one loaded object with the first arrival's chain.
    struct Pending {
        ElfRuntimeFacts          facts;
        std::vector<std::string> inheritedRpaths;
    };
    std::deque<Pending> queue;
    queue.push_back({resolution.artifact, {}});
    std::set<std::filesystem::path> visited;
    visited.insert(detail::comparable_path(artifact));
    // The ELF loader maintains one process-global loaded-object namespace.
    // Once a SONAME has been mapped, a later requester reuses that object;
    // its own RUNPATH does not load a second file with the same SONAME.
    std::map<std::string, std::filesystem::path> loadedBySoname;
    if (!resolution.artifact.interp.empty()) {
        auto interp = detail::comparable_path(resolution.artifact.interp);
        loadedBySoname.emplace(interp.filename().string(), std::move(interp));
    }
    constexpr std::size_t kMaxClosureObjects = 512;
    while (!queue.empty() && resolution.objects.size() < kMaxClosureObjects) {
        auto pending = std::move(queue.front());
        queue.pop_front();
        const auto& requester = pending.facts;
        // What this object hands to the objects it loads: its own DT_RPATH
        // when that is the tag it carries, on top of whatever it inherited.
        // DT_RUNPATH never propagates, and a `Both` object's DT_RPATH is dead
        // to the loader, so neither contributes.
        std::vector<std::string> childRpaths = pending.inheritedRpaths;
        if (requester.searchPathTag == SearchPathTag::Rpath)
            for (auto const& raw : requester.runpaths)
                if (std::ranges::find(childRpaths, raw) == childRpaths.end())
                    childRpaths.push_back(raw);
        for (auto const& soname : requester.needed) {
            // The object is identified by the file it is (`path`), and
            // searches from the directory it was opened in (`opened`).
            std::optional<std::filesystem::path> path;
            std::filesystem::path opened;
            if (auto loaded = loadedBySoname.find(soname);
                loaded != loadedBySoname.end()) {
                path = loaded->second;
            } else {
                auto found = detail::resolve_needed(
                    soname, requester, binding, additionalSearchDirs,
                    pending.inheritedRpaths);
                if (!found) {
                    resolution.unresolved.push_back(soname);
                    resolution.unresolvedSonames.push_back(soname);
                    continue;
                }
                opened = *found;
                path = detail::comparable_path(*found);
                loadedBySoname.emplace(soname, *path);
            }
            if (soname == "libc.so.6") {
                if (resolution.artifact.resolvedLibc.empty())
                    resolution.artifact.resolvedLibc = *path;
                if (std::ranges::find(resolution.resolvedLibcs, *path)
                    == resolution.resolvedLibcs.end())
                    resolution.resolvedLibcs.push_back(*path);
            }
            resolution.artifact.resolvedObjects.push_back(*path);
            if (!visited.insert(*path).second) continue;
            auto parsed = inspect_elf_runtime(*path);
            if (!parsed) {
                resolution.unresolved.push_back(std::format(
                    "{} ({})", soname, parsed.error()));
                continue;
            }
            if (!parsed->soname.empty()) {
                if (auto loaded = loadedBySoname.find(parsed->soname);
                    loaded != loadedBySoname.end()
                    && !detail::same_path(loaded->second, *path)) {
                    // The file reached through this request aliases a SONAME
                    // that is already mapped. Model the loader's reuse and do
                    // not add a second closure object.
                    loadedBySoname[soname] = loaded->second;
                    continue;
                }
                loadedBySoname.emplace(parsed->soname, *path);
            }
            parsed->inheritedRpaths = childRpaths;
            if (!opened.empty()) parsed->origin = opened.parent_path();
            queue.push_back({*parsed, childRpaths});
            resolution.objects.push_back(std::move(*parsed));
        }
    }
    if (!queue.empty())
        resolution.unresolved.push_back("runtime closure exceeds 512 ELF objects");
    detail::sort_unique(resolution.unresolved);
    detail::sort_unique(resolution.unresolvedSonames);
    std::sort(resolution.artifact.resolvedObjects.begin(),
              resolution.artifact.resolvedObjects.end());
    resolution.artifact.resolvedObjects.erase(
        std::unique(resolution.artifact.resolvedObjects.begin(),
                    resolution.artifact.resolvedObjects.end()),
        resolution.artifact.resolvedObjects.end());
    return resolution;
}

RuntimeVerdict validate_runtime_artifact(
    const std::filesystem::path& artifact,
    const mcpp::runtime::RuntimeBinding& binding,
    const RuntimeResolution& resolution,
    bool hostLibsAllowed) {
    RuntimeVerdict verdict;
    // Provider dispatch, not a prefix match. These are ELF/glibc physics —
    // PT_INTERP, DT_RUNPATH, a private loader — and a `ucrt@…` identity is
    // not a glibc that is missing, it is a different provider whose runtime
    // this validator has no rules for.
    const bool isGlibc =
        mcpp::runtime::runtime_provider(binding.runtimeId) == "glibc";
    if (mcpplibs::os::host() != mcpplibs::os::platform::linux) {
        verdict.diagnostics.push_back(
            "runtime physics: non-Linux platform; ELF/glibc rules are not applicable");
        return verdict;
    }
    if (binding.platform != "linux" || !isGlibc) {
        // Two different reasons land here and they are not the same news.
        //
        //   declared, not glibc   the rules DO NOT APPLY (musl, macOS SDK,
        //                         ucrt) — nothing to check, so Pass.
        //   not declared          the rules CANNOT BE EVALUATED — the SubOS
        //                         never said what it is, so Inconclusive.
        //
        // Reporting the second as the first sends the reader looking for a
        // runtime they did not select, and quietly counts "unknown" as "fine".
        if (!binding.declared) {
            verdict.status = RuntimeVerdict::Status::Inconclusive;
            verdict.diagnostics.push_back(std::format(
                "runtime rules inconclusive: SubOS '{}' does not describe its "
                "runtime, so there is no identity to check the artifact against",
                binding.selection.subosName));
            return verdict;
        }
        verdict.diagnostics.push_back(
            "runtime physics: selected runtime is not Linux/glibc; rules A/B are not applicable");
        return verdict;
    }

    const auto artifactPath = detail::canonical_text(artifact);
    const auto& facts = resolution.artifact;

    // THE ARTIFACT'S FORMAT DECIDES, NOT THE BINDING'S.
    //
    // The binding describes this HOST — Linux, glibc, a private loader. A cross
    // build's artifact is a different format entirely, and ELF rules say
    // nothing about it. Without this, a Linux→Windows cross build reached the
    // ELF validator with `crosswin.exe`, the "not an ELF file" parse error sat
    // in `unresolved`, and the build was failed for a missing library on a file
    // that has no DT_NEEDED at all.
    if (!resolution.artifactIsElf) {
        verdict.diagnostics.push_back(std::format(
            "runtime physics: {} is not ELF; ELF/glibc rules are not applicable",
            artifactPath));
        return verdict;
    }

    // ET_REL and static ET_EXEC/ET_DYN files carry no dynamic closure.
    if (facts.interp.empty() && facts.needed.empty() && resolution.unresolved.empty())
        return verdict;

    auto inconclusive = [&](std::string diagnostic) {
        if (verdict.status == RuntimeVerdict::Status::Pass)
            verdict.status = RuntimeVerdict::Status::Inconclusive;
        verdict.diagnostics.push_back(std::move(diagnostic));
    };
    auto mismatch = [&](std::string diagnostic) {
        verdict.status = RuntimeVerdict::Status::ProvenMismatch;
        verdict.diagnostics.push_back(std::move(diagnostic));
    };

    // Rule B: PT_INTERP, the libc actually found by the artifact's search
    // order, and the RuntimeBinding payload must all name one directory.
    std::filesystem::path expectedLoader = binding.loader.value_or(
        std::filesystem::path{});
    std::filesystem::path expectedLibDir;
    if (!expectedLoader.empty()) expectedLibDir = expectedLoader.parent_path();
    // The host's base: `/lib64/ld-linux-x86-64.so.2` is the standard name of a
    // loader that lives beside the C library somewhere else (Debian multiarch),
    // so the binding names the C library's directory itself.
    if ((expectedLibDir.empty() || binding.provenance == "host-sysroot")
        && !binding.libraryDirs.empty())
        expectedLibDir = binding.libraryDirs.front();

    if (!facts.interp.empty()) {
        if (expectedLoader.empty()) {
            inconclusive(std::format(
                "rule B inconclusive for {}: RuntimeBinding {} has no loader path",
                artifactPath, binding.runtimeId));
        } else if (!detail::same_path(facts.interp, expectedLoader)) {
            mismatch(std::format(
                "rule B: artifact {} uses PT_INTERP {} but RuntimeBinding {} "
                "selects {}; one process cannot mix runtime payloads.\n"
                "       Fix: select/create a compatible SubOS in mcpp.toml "
                "([xlings] subos = \"<name>\").",
                artifactPath, detail::canonical_text(facts.interp), binding.runtimeId,
                detail::canonical_text(expectedLoader)));
        }
    }
    if (facts.resolvedLibc.empty()) {
        inconclusive(std::format(
            "rule B inconclusive for {}: libc.so.6 could not be resolved from "
            "the artifact search path", artifactPath));
    } else if (expectedLibDir.empty()) {
        inconclusive(std::format(
            "rule B inconclusive for {}: RuntimeBinding {} has no library directory",
            artifactPath, binding.runtimeId));
    } else if (!detail::same_path(facts.resolvedLibc.parent_path(), expectedLibDir)) {
        mismatch(std::format(
            "rule B: artifact {} resolves libc from {} while RuntimeBinding {} "
            "selects {}; one process cannot have two libcs.\n"
            "       Fix: rebuild after selecting a compatible SubOS in mcpp.toml "
            "([xlings] subos = \"<name>\").",
            artifactPath, detail::canonical_text(facts.resolvedLibc),
            binding.runtimeId, detail::canonical_text(expectedLibDir)));
    }
    for (auto const& libc : resolution.resolvedLibcs) {
        if (facts.resolvedLibc.empty() || detail::same_path(libc, facts.resolvedLibc))
            continue;
        mismatch(std::format(
            "rule B: artifact closure {} resolves more than one libc payload: "
            "{} and {}; one process cannot have two libcs.",
            artifactPath, detail::canonical_text(facts.resolvedLibc),
            detail::canonical_text(libc)));
    }

    // A proven Rule B mismatch is already terminal and does not need version
    // arithmetic to make it more true. Continue only for same-payload data.
    if (verdict.status == RuntimeVerdict::Status::ProvenMismatch) return verdict;

    const ElfRuntimeFacts* selectedLibc = nullptr;
    for (auto const& object : resolution.objects) {
        if (detail::same_path(object.artifact, facts.resolvedLibc)) {
            selectedLibc = &object;
            break;
        }
    }
    std::optional<std::vector<unsigned>> providedFloor;
    std::string providedName;
    if (selectedLibc) {
        for (auto const& name : selectedLibc->definedGlibcVersions) {
            auto parsed = detail::glibc_version(name);
            if (!parsed) continue;
            if (!providedFloor
                || detail::compare_versions(*providedFloor, *parsed) < 0) {
                providedFloor = std::move(*parsed);
                providedName = name;
            }
        }
    }
    if (!providedFloor) {
        inconclusive(std::format(
            "rule A inconclusive for {}: selected libc {} has no readable GNU "
            "version definitions", artifactPath,
            detail::canonical_text(facts.resolvedLibc)));
    } else {
        auto check_requester = [&](const ElfRuntimeFacts& requester) {
            for (auto const& name : requester.requiredGlibcVersions) {
                auto required = detail::glibc_version(name);
                if (!required) continue;
                if (detail::compare_versions(*providedFloor, *required) >= 0) continue;
                mismatch(std::format(
                    "rule A: requester {} needs {} but selected provider {} "
                    "exports only through {} (artifact {}).\n"
                    "       Fix: create/select a runtime at least {} and rebuild, e.g. "
                    "`xlings subos new <name> --runtime glibc@{}` then set "
                    "`[xlings] subos = \"<name>\"` in mcpp.toml.",
                    detail::canonical_text(requester.artifact), name,
                    detail::canonical_text(facts.resolvedLibc), providedName,
                    artifactPath, name.substr(std::string_view("GLIBC_").size()),
                    name.substr(std::string_view("GLIBC_").size())));
            }
        };
        check_requester(facts);
        for (auto const& object : resolution.objects) check_requester(object);
    }

    if (verdict.status != RuntimeVerdict::Status::ProvenMismatch
        && !resolution.unresolved.empty()) {
        auto join = [](std::span<const std::string> values) {
            std::string out;
            for (auto const& value : values) {
                if (!out.empty()) out += ", ";
                out += value;
            }
            return out;
        };
        // PROVEN under a hermetic binding, merely UNKNOWN otherwise.
        //
        // Hermetic means the artifact's PT_INTERP is a private loader whose
        // entire search path mcpp computed: RPATH/RUNPATH + payloads + farm,
        // with no host defaults and no ld.so.cache. Nothing else will be
        // consulted, so "not found here" is the same answer the loader will
        // give — and the artifact cannot start. Saying `inconclusive` for that
        // is reporting a measurement as the absence of one, and it is exactly
        // how a GL program that exits 127 was shipped as `validation: pass`.
        //
        // A non-hermetic artifact runs under the host loader, which also
        // consults `ld.so.cache` — something mcpp deliberately does not parse.
        // There, unresolved really is unknown.
        //
        // And it must be an unfindable SONAME, not merely "something stopped
        // the walk": an unreadable object or the 512-object cap are statements
        // about the CHECK, and a check that could not look has proven nothing.
        if (binding.hermetic() && !resolution.unresolvedSonames.empty()
            && !hostLibsAllowed) {
            verdict.status = RuntimeVerdict::Status::Unresolvable;
            verdict.diagnostics.push_back(std::format(
                "runtime closure for {} cannot be satisfied: {} not found on the "
                "search path this artifact will actually use.\n"
                "       Its PT_INTERP is a private loader, so the host's "
                "/usr/lib is NOT consulted — the program will fail to start with "
                "\"cannot open shared object file\".\n"
                "       Fix: install the provider into the selected SubOS "
                "(`xlings install <pkg>`), or declare the dependency so mcpp "
                "resolves it.",
                artifactPath, join(resolution.unresolvedSonames)));
        } else if (hostLibsAllowed && !resolution.unresolvedSonames.empty()) {
            inconclusive(std::format(
                "runtime closure for {} is inconclusive: {} is not on the search "
                "path this artifact will use, but [build] allow_host_libs is set "
                "— resolution at run time is yours to arrange (e.g. "
                "LD_LIBRARY_PATH, or installing it where the private loader "
                "looks).\n"
                "       Measured: this loader's built-in default path is the "
                "glibc payload's own prefix, NOT /usr/lib.",
                artifactPath, join(resolution.unresolvedSonames)));
        } else {
            inconclusive(std::format(
                "runtime closure for {} is inconclusive; unresolved objects: {}",
                artifactPath, join(resolution.unresolved)));
        }
    }
    return verdict;
}

DlopenSurfaceReport inspect_dlopen_surface(
    std::span<const std::filesystem::path> surfaceDirs,
    const mcpp::runtime::RuntimeBinding& binding,
    std::span<const std::filesystem::path> searchDirs,
    std::span<const std::string> alsoProvided) {
    DlopenSurfaceReport report;

    // A versioned SONAME is what a farm links and what dlopen asks for; an
    // unversioned `libfoo.so` in such a directory is a LINK-time name and is
    // not part of this surface. `-gdb.py` sidecars sit beside the payload's
    // libraries and match a looser test.
    auto versioned = [](const std::string& name) {
        auto so = name.find(".so.");
        if (so == std::string::npos || name.size() < so + 5) return false;
        if (name.ends_with(".py")) return false;
        return name[so + 4] >= '0' && name[so + 4] <= '9';
    };

    // Every entry in every surface directory, indexed by SONAME, so that a
    // member needing another member is answered from the surface itself.
    std::map<std::string, std::filesystem::path> entries;
    std::error_code ec;
    for (auto const& dir : surfaceDirs) {
        if (dir.empty() || !std::filesystem::is_directory(dir, ec)) continue;
        for (auto const& item : std::filesystem::directory_iterator(dir, ec)) {
            auto name = item.path().filename().string();
            if (!versioned(name)) continue;
            entries.emplace(name, item.path());
        }
    }

    // ONE LIBRARY, NOT ITS TWO NAMES. A farm carries `libfoo.so.N` and
    // `libfoo.so.N.M.P` as two links to one file, so walking the entries
    // reports every finding twice and calls thirteen libraries twenty-five.
    // Keyed by the file both resolve to; the SHORTEST name is kept, which is
    // the one a dlopen asks for.
    std::map<std::filesystem::path, std::pair<std::string, std::filesystem::path>>
        libraries;
    for (auto const& [name, path] : entries) {
        const auto real = mcpp::libs::path_identity::resolved(path);
        auto it = libraries.find(real);
        if (it == libraries.end()) libraries.emplace(real, std::pair{name, path});
        else if (name.size() < it->second.first.size())
            it->second = {name, path};
    }
    report.members = libraries.size();

    for (auto const& [name, path] : std::views::values(libraries)) {
        // A dangling entry is the sentinel's self-heal shape: the package did
        // its part and the target is the machine's answer. Nothing to read.
        if (!std::filesystem::exists(path, ec)) continue;
        auto facts = inspect_elf_runtime(path);
        if (!facts) continue;   // not an ELF this reader understands; a
                                // statement about the CHECK, not the surface
        ++report.walked;
        for (auto const& soname : facts->needed) {
            // Resolved the way the loader will resolve it, from this member's
            // own tags plus the search path the artifact actually carries.
            if (detail::resolve_needed(soname, *facts, binding, searchDirs, {}))
                continue;
            // A SONAME this build produces under another filename.
            if (std::ranges::find(alsoProvided, soname) != alsoProvided.end())
                continue;
            // DANGLING IS A PROPERTY OF THE FILE, NOT OF THE NAME. An entry
            // that exists and still did not resolve is a third thing -- an
            // unreadable file, a directory the search does not reach -- and
            // calling it "the machine has no driver" would silence it.
            auto entry = entries.find(soname);
            const bool dangling = entry != entries.end()
                               && !std::filesystem::exists(entry->second, ec);
            report.findings.push_back({
                .member   = path,
                .soname   = soname,
                .dangling = dangling,
            });
        }
    }
    std::ranges::sort(report.findings, [](auto const& a, auto const& b) {
        return std::tie(a.member, a.soname) < std::tie(b.member, b.soname);
    });
    return report;
}

} // namespace mcpp::runtime::elf
