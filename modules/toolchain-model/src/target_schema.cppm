// mcpp.toolchain.target_schema — the shape of a target row and of a provider.
//
// One schema for both sources of rows and providers: the built-in table
// (data/builtin.toml, compiled into mcpp.toolchain.builtin_targets by this
// package's build.mcpp) and a platform package's `[[platform.define]]` and
// `[[platform.provider]]` (SPEC-016). A built-in entry views static storage; an
// entry read from a platform package views the strings of the definition set
// that owns it.

export module mcpp.toolchain.target_schema;

import std;

export namespace mcpp::toolchain::target {

// A ROW DEFINES AN IDENTITY (SPEC-016 §2). The fields after `standard` are the
// facts of a row that the engine's conventions for a built-in system do not
// already answer: the ISA profile of a bare-metal row, and -- for a row a
// platform defines -- everything a build of an unfamiliar system needs.
struct Row {
    std::string_view triple;          // canonical `arch-os[-env]`
    std::string_view arch, os, env;   // its segments
    std::string_view tier;            // verified | preview | planned
    std::string_view note;            // display note
    bool             standard = true; // an industry-standard identity
    bool             exact = false;   // reached only by a request that names it whole
    std::string_view march;           // -march= of a bare-metal row
    std::string_view mabi;            // -mabi=; empty: none given
    std::string_view codeModel;       // -mcmodel=; empty: the driver's
    std::string_view multilib;        // a C library's multilib directory
    std::span<const std::string_view> flags;   // extra compile flags
    std::string_view linkEmulation;   // `ld.lld -m`, when the driver reaches no lld
    // The facts a row states for itself. `objectFormat`, `exeSuffix` and
    // `sharedSuffix` left empty are its system's (`System`), then the
    // convention of the object format; the others, empty on a built-in row,
    // are answered by the engine's conventions for the row's system.
    std::string_view clangTriple;     // `{version}` / `{version:<default>}`
    // The target a cross GCC payload is built for, in GNU's spelling
    // (`i586-pc-msdosdjgpp`): the payload is `<gcc-triple>-gcc` and its
    // frontends are `<gcc-triple>-gcc` and `-g++`. Empty: the engine's
    // conventions for the row's system name the payload.
    std::string_view gccTriple;
    std::string_view objectFormat;    // elf | mach-o | pe | wasm
    std::string_view family;          // unix | windows | ""
    std::string_view dataModel;       // lp64 | llp64 | ilp32
    std::string_view exeSuffix;
    std::string_view sharedSuffix;
    std::string_view loader;          // the program interpreter a dynamic program names
    std::span<const std::string_view> descriptorKeys;
    // The system the artifact runs on: the row's os by default, `loader` for an
    // image a loader binds, `none` for bare metal.
    std::string_view execution;
    // FILES THE LINK MAY WRITE BESIDE A PROGRAM, NAMED AFTER IT (design
    // 2026-11-15 N33): the suffix replaces the program's (`.wasm` beside
    // `app.js`). Removed before each link and staged when the link wrote one;
    // their absence is not an error (`-sSINGLE_FILE=1` writes none).
    std::span<const std::string_view> companions;
    // HOW A PROGRAM WITH NO PROGRAM START IS LINKED (`main = false`, mcpp#981):
    // the link words that make an executable image whose starter enters it
    // through its exports alone (`--no-entry` on wasm32-emscripten, where the
    // page calls the module's exported functions). Empty: on this row an
    // executable image has a program start, and `main = false` is refused.
    std::span<const std::string_view> linkWithoutMain;
    // THE EXCEPTION MODEL OF THE ROW'S BUILDS when the project states none
    // (`[target.<sel>.abi] exceptions`; design 2026-11-15 N26): `wasm` on
    // wasm32-emscripten. Empty: the toolchain's default.
    std::string_view exceptions;
    // THE ROW'S EXECUTABLE SUFFIX IS PART OF HOW ITS PROGRAMS ARE LOADED (design
    // 2026-11-16 N48): `.js` of wasm32-emscripten, which pairs the launcher with
    // its module. A name template (`artifact_name("exe", "{name}")`) decides what
    // precedes it; the suffix ends the name, once.
    bool             exeSuffixFixed = false;
    // THE INTERFACES THE ROW PROVIDES where its kernel-abi layer is the system
    // itself (design 2026-11-22 §3.17), when its C library or its system
    // narrows them for this row (an iOS application starts no program).
    // Read before the system's `interfaces`; unstated: the system's.
    std::span<const std::string_view> interfaces;
    bool             interfacesStated = false;
    // THE STATIC TLS THE ROW'S LOADER SERVES AN IMAGE LOADED BY `dlopen`
    // (mcpp#907), in bytes: what is left of the static block for a library
    // whose objects use the initial-exec model (`DF_STATIC_TLS`). A shared
    // image above it is reported after the link. 0: unstated, not checked.
    std::int64_t     dlopenStaticTls = 0;
    bool             defined = false; // stated by a platform package
};

// A PROVIDER SERVES IDENTITIES (SPEC-016 §3). Several entries may share a name
// when one provider serves rows whose facts differ.
struct Provider {
    std::string_view name;
    std::span<const std::string_view> serves;   // `*` stands for the arch
    int              priority = 0;
    std::span<const std::string_view> hosts;    // `<os>-<arch>`, `*`, `{arch}`
    std::string_view probe;                     // msvc
    std::string_view toolchain;                 // empty: the host's default
    std::span<const std::string_view> pairs;    // empty: any family
    std::string_view sysroot;                   // a payload, or `toolchain`
    std::string_view linkage;                   // static | dynamic
    std::string_view platform;                  // a platform package reference
    std::string_view tier;                      // of this arrangement; empty: the row's
    // The package whose headers state the system's own interfaces, for the
    // steps that compile against them and not against the C library (a
    // resource compiler's `windows.h`).
    std::string_view systemHeaders;
    // HOW AN ARTIFACT OF THE ARRANGEMENT IS STARTED (SPEC-016 §6): the argv
    // template, the hosts on which that program exists (empty: every host),
    // and the packages it is installed from on the first run.
    std::span<const std::string_view> runner;
    std::span<const std::string_view> runnerHosts;
    std::span<const std::string_view> runnerRequires;
    // `same-arch` or `any` (empty: unstated), as a platform's runner states it,
    // and whether it is used before a project or this machine enables it (R1).
    std::string_view                  runnerHost;
    bool                              runnerEnabled = true;
    // Its runs cannot overlap (a device the runner starts at one address).
    bool                              runnerExclusive = false;
};

// A TOOLCHAIN PAYLOAD (design 2026-11-12 §16, T3): the package a family's
// toolchain is for a target on a host, and where its compiler is. The entries of
// a family are tried in order; the first that serves the target on the host is
// taken. `{triple}`, `{gcc-triple}`, `{host-arch}`, `{host-musl}`, `{ndk-host}`
// and `{exe}` are filled where the entry is used; an entry whose placeholder has
// no value does not apply.
struct Payload {
    std::string_view name;
    std::span<const std::string_view> aliases;   // other names a request may use
    std::string_view family;                     // gcc | llvm | msvc
    std::span<const std::string_view> serves;    // `serves` patterns, `*` any, `host`
    std::span<const std::string_view> hosts;     // host patterns, `!` excludes, last match wins
    std::string_view frontendDir;                // under the payload root; empty: bin
    std::span<const std::string_view> frontends;
    // The target a request naming this payload builds for (`musl-gcc@16.1.0`):
    // a triple, `host`, `host-musl`; empty: the request's. Also what
    // `toolchain list` reads an installed payload as.
    std::string_view buildsFor;
    bool             glibcFixup = false;          // the glibc payload's install-time specs fixup
    // The payload's version is its family's (`musl-gcc@16.1.0` is gcc 16.1.0):
    // a request naming it is the family for its target, and `toolchain list`
    // shows it. False where the version is the payload's own SDK's (emsdk).
    bool             familyVersion = true;
    // Its tools by role, each a program under the payload root, in pairs of role and
    // program (design 2026-12-21 D5): the same table as a project's `[toolchain] tools`
    // and a payload descriptor's `tools`, the answer where the payload's descriptor states
    // none. `scan-deps` names the dependency scan's program.
    std::span<const std::string_view> tools;
};

// A payload `toolchain list --available` offers on the hosts it matches.
struct Offer {
    std::string_view name;
    std::span<const std::string_view> hosts;
};

// THE NAMES A C LIBRARY ANSWERS FROM ITSELF (SPEC-013 §9.2), by its interface
// (`musl`): a link statement of one needs no library of its own.
struct CLibrary {
    std::string_view interfaceName;
    std::span<const std::string_view> linkNames;
};

// A DEFAULT (design 2026-11-21, offline and toolchain defaults §3.7): what a
// build that states nothing takes on a host -- the first run's toolchain, or a
// bootstrap tool. `of` names it (`toolchain`, `ninja`, `patchelf`), `use` is
// `<package>@<version>`; `when` narrows a Windows toolchain to a machine with
// (`msvc`) or without (`no-msvc`) a usable MSVC; `target` is the target the
// toolchain builds for when it is not the host's; `floor` is the oldest release
// of a tool that a registry which has one goes on with. The last entry whose
// hosts match stands, so a general entry precedes the narrower ones.
struct Default {
    std::string_view of;
    std::string_view use;
    std::span<const std::string_view> hosts;
    std::string_view when;
    std::string_view target;
    std::string_view floor;
};

// A SYSTEM (SPEC-016 §2.3): the facts of an operating system that no single
// row states. `uname` is the word `uname -s` answers there, which a file that
// carries one program per system selects by; a system without it joins no
// such file.
struct System {
    std::string_view name;
    std::string_view uname;
    // THE SYSTEM'S LOADER READS A PROGRAM'S RESOURCE SECTION (design
    // 2026-11-15 N16): a project's `[resources]` compile into the programs of
    // its rows. A PE image another system loads (a UEFI application) has none.
    bool             resources = false;
    // THE FILES THE SYSTEM STARTS THROUGH ITS COMMAND INTERPRETER (design
    // 2026-11-15 R2, A3), by suffix (`.bat`, `.cmd` on Windows): the
    // interpreter reads `%`, `^`, `&`, `|`, `<`, `>` and `"` in an argument
    // as its own syntax, so an argument holding one is refused before the
    // start rather than passed to be rewritten or run as a command.
    std::span<const std::string_view> commandScripts;
    // WHAT THE SYSTEM'S ROWS SHARE (design 2026-11-17 §12): the container its
    // objects come in and the suffixes of its programs and shared libraries.
    // A row's own statement precedes these; one neither states is the
    // convention of the object format (`triple::artifact_naming`).
    std::string_view objectFormat;    // elf | mach-o | pe | wasm | coff; empty: unstated
    std::string_view exeSuffix;
    std::string_view sharedSuffix;
    // THE KERNEL INTERFACE AS A PACKAGE OF ITS OWN (design 2026-11-22 §3.4,
    // §3.9). A system whose kernel headers are published apart from its C
    // library (Linux) states how they are measured and laid out; a system
    // whose kernel interface belongs to one SDK or base with its C library
    // states nothing, and its rows accept no prebuilt `kernel-abi` statement.
    struct KernelAbi {
        // The header a probe unit includes (`__has_include`) to measure the
        // headers in effect; empty: the system has no such package.
        std::string_view header;
        // The macros of the version's parts, most significant first; read
        // when every one is defined.
        std::span<const std::string_view> version;
        // The macro of the packed version and its parts' widths in bits,
        // most significant first: read when the macros above are absent.
        std::string_view packed;
        std::span<const int> bits;
        // A payload's layout, relative to its root: the headers common to
        // every architecture, and one architecture's (`{arch}` the target
        // architecture), searched first when present.
        std::string_view include;
        std::string_view archInclude;
        // The ecosystem package of the headers, which a toolchain's payload
        // declares as the headers its own runtime was built against.
        std::string_view package;
        bool stated() const { return !header.empty(); }
    } kernelAbi;
    // THE INTERFACES THE SYSTEM PROVIDES (design 2026-11-22 §3.17): the
    // answer of `cfg(interface = "<name>")` on rows whose kernel-abi layer is
    // the system itself, in openkal's vocabulary. Unstated: every interface.
    std::span<const std::string_view> interfaces;
    bool interfacesStated = false;
};

// AN ARCHITECTURE A MACHINE EXECUTES BESIDES ITS OWN (design 2026-11-15 N23):
// `host` is the machine, `<os>-<arch>`; `arches` the architectures whose
// programs it starts as its own. A runner that runs an artifact on a machine
// of the artifact's architecture (`host = "same-arch"`) runs there too. Only
// relations a CI has measured are stated.
struct Executes {
    std::string_view host;
    std::span<const std::string_view> arches;
};

// THE PATTERN OF `serves`: segment by segment, `*` standing for any one segment
// (`*-linux-musl`, `x86_64-linux-*`); a pattern and a triple of different
// numbers of segments do not match.
constexpr bool serves_triple(std::string_view pattern, std::string_view triple) {
    if (pattern == triple) return true;
    for (;;) {
        const auto pd = pattern.find('-'), td = triple.find('-');
        const auto ps = pattern.substr(0, pd), ts = triple.substr(0, td);
        if (ps != "*" && ps != ts) return false;
        if ((pd == std::string_view::npos) != (td == std::string_view::npos)) return false;
        if (pd == std::string_view::npos) return true;
        pattern.remove_prefix(pd + 1);
        triple.remove_prefix(td + 1);
    }
}

constexpr bool serves(const Provider& p, std::string_view triple) {
    for (auto s : p.serves)
        if (serves_triple(s, triple)) return true;
    return false;
}

// WHERE A PROVIDER'S PAYLOAD EXISTS. `host` is `<os>-<arch>` of the build machine;
// a pattern segment `*` matches anything, `{arch}` the target's architecture.
constexpr bool host_matches(std::string_view pattern, std::string_view host,
                            std::string_view targetArch) {
    if (pattern == "*") return true;
    const auto pd = pattern.find('-');
    const auto hd = host.find('-');
    if (pd == std::string_view::npos || hd == std::string_view::npos) return pattern == host;
    const auto po = pattern.substr(0, pd), pa = pattern.substr(pd + 1);
    const auto ho = host.substr(0, hd), ha = host.substr(hd + 1);
    const bool os = po == "*" || po == ho;
    const bool arch = pa == "*" || pa == ha || (pa == "{arch}" && ha == targetArch);
    return os && arch;
}

// HOST PATTERNS WITH EXCLUSION: each pattern decides when it matches, the last
// one that matches stands, and `!` before a pattern excludes what it matches
// (`["*", "!windows-*"]`: every host but Windows).
constexpr bool hosts_allow(std::span<const std::string_view> patterns, std::string_view host,
                           std::string_view targetArch) {
    bool allowed = false;
    for (auto p : patterns) {
        const bool exclude = p.starts_with('!');
        if (host_matches(exclude ? p.substr(1) : p, host, targetArch)) allowed = !exclude;
    }
    return allowed;
}

// THE DEFAULT OF `of` ON THE HOST `os`-`arch`: the last entry whose hosts
// match and whose `when` is empty or `when`; none when no entry matches.
constexpr const Default* default_of(std::span<const Default> defaults, std::string_view of,
                                    std::string_view os, std::string_view arch, std::string_view when = {}) {
    auto matches = [&](std::string_view p) {
        if (p == "*") return true;
        const auto dash = p.find('-');
        if (dash == std::string_view::npos) return false;
        const auto po = p.substr(0, dash), pa = p.substr(dash + 1);
        return (po == "*" || po == os) && (pa == "*" || pa == arch);
    };
    const Default* found = nullptr;
    for (auto const& d : defaults) {
        if (d.of != of || (!d.when.empty() && d.when != when)) continue;
        bool allowed = false;
        for (auto p : d.hosts)
            if (matches(p.starts_with('!') ? p.substr(1) : p)) allowed = !p.starts_with('!');
        if (allowed) found = &d;
    }
    return found;
}

// The version of `<package>@<version>`.
constexpr std::string_view version_of(std::string_view use) {
    const auto at = use.rfind('@');
    return at == std::string_view::npos ? std::string_view{} : use.substr(at + 1);
}

constexpr bool available_on(const Provider& p, std::string_view host, std::string_view targetArch) {
    for (auto h : p.hosts)
        if (host_matches(h, host, targetArch)) return true;
    return false;
}

} // namespace mcpp::toolchain::target

