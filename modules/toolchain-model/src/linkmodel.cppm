// mcpp.toolchain.linkmodel — the single resolver for "how do we compile and
// link against this toolchain's C library" on Linux (glibc payload / sysroot
// worlds) plus the Clang cfg-bypass driver model.
//
// Motivation (issue #195, .agents/docs/2026-07-07-hermetic-toolchain-link-model-design.md):
// this knowledge used to live in four divergent copies (flags.cppm,
// stdmod.cppm, build_program.cppm host_base_flags, post_install.cppm
// fixup_clang_cfg) — the link side of one copy lost the CRT discovery prefix
// (-B) and every copy hardcoded the x86_64 loader name. All consumers now
// derive their flags from ToolchainLinkModel / ClangDriverModel so they can
// never diverge again, and the loader comes from data (per-arch triple map,
// then a glob of the payload contents), never from a hardcoded string.
//
// Scope: the C-library axis only — CRT dir, libc lib dirs, dynamic linker,
// libc/kernel headers. Driver-level flags that are not about the C library
// (opt level, modules, macOS deployment target, …) stay with the consumers.

export module mcpp.toolchain.linkmodel;

import std;
import mcpp.toolchain.model;

export namespace mcpp::toolchain {

enum class CLibMode {
    None,          // nothing usable found — driver defaults (host) apply;
                   // the hermeticity check reports what actually leaked in.
    PayloadFirst,  // fine-grained glibc/linux-headers xpkg payloads
    Sysroot,       // --sysroot (GCC include-fixed world, musl, macOS SDK)
};

// Escaping differs per consumer (ninja `$`-escaping vs shell quoting), so the
// renderers take an escape callback instead of baking one in. The DEFAULT
// (identity) is only safe for paths already known to be quote-free.
using PathEscape = std::function<std::string(const std::filesystem::path&)>;

// Identity escape — for the argv consumers, which hand tokens straight to
// exec and must NOT carry ninja `$` escapes or shell quotes.
std::string no_escape(const std::filesystem::path& p);

// Render argv tokens as the leading-space-separated string the ninja and
// shell channels want.
//
// Tokens are the source of truth and the string is derived, not the other way
// round. Historically only the string form existed, so the one consumer that
// needs argv (build.mcpp, which execs directly with no shell) could not use
// this seam at all and hand-wrote the whole assembly a second time — the
// duplication that 2026-08-02-host-compile-single-producer-design.md exists to
// remove. Splitting a rendered string back into tokens is not a substitute:
// it cannot tell a space *inside* a token from a separator.
std::string render_tokens(const std::vector<std::string>& tokens);

struct ToolchainLinkModel {
    CLibMode mode = CLibMode::None;

    // PayloadFirst fields.
    std::filesystem::path crtDir;    // -B: Scrt1.o / crti.o / crtn.o discovery
    std::vector<std::filesystem::path> libDirs;  // -L (+ -rpath for clang)
    std::filesystem::path loader;    // -Wl,--dynamic-linker (clang only; GCC's
                                     // specs fixup owns the loader there)

    // Sysroot fields.
    std::filesystem::path sysroot;

    // GCC in PayloadFirst mode: the header-only sysroot (`-isysroot`) that
    // replaces the sysroot GCC recorded when it was built. Without it, GCC
    // still searches `<recorded>/usr/include` and `<recorded>/usr/local/include`
    // -- a path from the machine that built the compiler, which on another
    // machine either does not exist or belongs to someone else (gcc 15.1.0
    // records `/home/xlings/.xlings_data/subos/linux`). Pointing it at the C
    // library payload's root makes both directories absent; GCC's own include
    // directories are not sysroot-relative and are unaffected (measured,
    // LLVM 23.1.3 Part 3 §2.5).
    std::filesystem::path headerSysroot;

    // THE KERNEL HEADERS (design 2026-11-22 §3.5): the kernel-abi layer's
    // prebuilt supplier, or the toolchain's declaration over a base without
    // its own. `-isystem` on every driver and in every mode, ahead of the
    // base's directories: clang and gcc search `-isystem` before the
    // sysroot's system directories and continue past it file by file, so a
    // header the supplier lacks (`<scsi/sg.h>`, glibc's) is the base's. No
    // C++ header wraps these, so `-idirafter`'s reason below does not apply.
    std::vector<std::filesystem::path> kernelIncludes;

    // Compile-side C library headers (payload dirs).
    std::vector<std::filesystem::path> systemIncludes;

    // DEBIAN MULTIARCH, FOR A DRIVER THAT DOES NOT KNOW IT (design 2026-10-23
    // §4.3, scenario J). gcc built without multiarch support finds neither
    // `crt1.o` nor `bits/` in a Debian or Ubuntu root; the measurement records
    // the tuple and these name its directories. Headers go AFTER the system
    // directories (`-idirafter`), so libstdc++'s `#include_next` chains are
    // untouched. Empty unless measured -- clang resolves multiarch itself.
    std::vector<std::filesystem::path> multiarchIncludes;   // -idirafter
    std::vector<std::filesystem::path> multiarchLibDirs;    // -B, -L, -rpath-link

    // Rendering knobs derived from the toolchain at resolve time.
    // CLANG ON THE MSVC ABI: the toolset and SDK the build compiles against,
    // copied from the toolchain. Rendered by `msvc_driver_tokens`, not by
    // `compile_tokens`/`link_tokens`: those describe a C library located in a
    // prebuilt directory, and none of their modes applies to this row.
    std::filesystem::path msvcToolsDir;
    std::filesystem::path winSdkRoot;
    std::string           winSdkVersion;
    std::string           msvcCompilerVersion;

    // The linker is handed `--sysroot` by the driver flag above only on
    // clang; on gcc a stated base adds it explicitly (`link_tokens`).
    bool linkerSysroot = false;

    bool clangDriver   = false;  // clang: -isystem headers; gcc: -idirafter
                                 // gcc:   -idirafter (…#include_next), -B/-L only
    bool clangWithCfg  = false;  // sibling <driver>.cfg exists (bundled LLVM)

    // Compile-side flags as argv tokens. Each entry is ONE argv word.
    std::vector<std::string> compile_tokens(const PathEscape& esc) const {
        std::vector<std::string> out;
        for (auto& inc : kernelIncludes)
            out.push_back("-isystem" + esc(inc));
        // A managed libc supplies the complete system header surface. Keep
        // Clang's resource headers while refusing an ambient /usr/include
        // fallback, including when the driver cfg is explicitly bypassed.
        if (mode == CLibMode::PayloadFirst && clangDriver)
            out.push_back("-nostdlibinc");
        if (mode == CLibMode::PayloadFirst && !clangDriver && !headerSysroot.empty()) {
            out.push_back("-isysroot");
            out.push_back(esc(headerSysroot));
        }
        if (mode == CLibMode::Sysroot)
            out.push_back("--sysroot=" + esc(sysroot));
        // PayloadFirst headers: clang takes -isystem; GCC needs -idirafter so
        // libstdc++'s #include_next wrappers (which only search *after* the
        // current dir, and GCC's built-ins are last) can still reach libc.
        // In Sysroot mode these are -isystem for both: the libc headers come
        // from the sysroot there.
        const char* incFlag = (mode == CLibMode::Sysroot || clangDriver)
                            ? "-isystem" : "-idirafter";
        for (auto& inc : systemIncludes)
            out.push_back(incFlag + esc(inc));
        for (auto& inc : multiarchIncludes)
            out.push_back("-idirafter" + esc(inc));
        return out;
    }

    // The string channel, derived from the tokens above (leading-space
    // separated, matching the historical assembly style of
    // flags.cppm/stdmod.cppm byte for byte).
    std::string compile_flags(const PathEscape& esc) const {
        return render_tokens(compile_tokens(esc));
    }

    // `-Xmicrosoft-*` as separate words: clang's GNU driver accepts only the
    // separated form, and each is an alias of the clang-cl option that names
    // the directory (`/vctoolsdir`, `/winsdkdir`, `/winsdkversion`). With them
    // on the command line the driver neither reads VCToolsInstallDir or
    // %INCLUDE% nor asks the installer for the newest instance. The toolset
    // and the SDK always travel together: given only the toolset, the driver
    // stops reading %INCLUDE% and takes the registry's newest SDK instead.
    // Read by the compile line, the link line and the cache key alike.
    //
    // THE COMPILER VERSION TRAVELS WITH THEM (mcpp#746). Without
    // `-fms-compatibility-version` the driver reads it from a cl.exe it
    // locates itself and writes it into every BMI's target
    // (`x86_64-pc-windows-msvc19.51.36260`), and a BMI whose version differs
    // from the importer's is refused. Two runner images held different cl.exe
    // builds under one toolset directory name, so the directory, which was
    // the key's only view of the toolset, served one image's std module to
    // the other. Said here, the version is on every command and in every key.
    std::vector<std::string> msvc_driver_tokens(const PathEscape& esc) const {
        std::vector<std::string> out;
        if (msvcToolsDir.empty()) return out;
        out.push_back("-Xmicrosoft-visualc-tools-root");
        out.push_back(esc(msvcToolsDir));
        if (!winSdkRoot.empty() && !winSdkVersion.empty()) {
            out.push_back("-Xmicrosoft-windows-sdk-root");
            out.push_back(esc(winSdkRoot));
            out.push_back("-Xmicrosoft-windows-sdk-version");
            out.push_back(winSdkVersion);
        }
        if (!msvcCompilerVersion.empty())
            out.push_back("-fms-compatibility-version=" + msvcCompilerVersion);
        return out;
    }

    // Link-side flags as argv tokens. `-B` is the CRT-discovery fix for #195:
    // the driver resolves crt objects through -B prefixes and sysroot paths,
    // never through -L.
    std::vector<std::string> link_tokens(const PathEscape& esc) const {
        std::vector<std::string> out;
        if (mode == CLibMode::Sysroot) {
            out.push_back("--sysroot=" + esc(sysroot));
            // A STATED base tells the linker too (SPEC-006 §4.3). gcc's
            // clean link specs drop `%(sysroot_spec)`, so without this ld
            // never hears the sysroot and a sysroot's linker scripts
            // (`GROUP ( /lib64/libc.so.6 ... )`) resolve on the host, or not
            // at all (`cannot find /lib64/libm.so.6`, scenario C). clang hands
            // its `--sysroot` to the linker itself.
            if (linkerSysroot) out.push_back("-Wl,--sysroot=" + esc(sysroot));
            for (auto& dir : multiarchLibDirs) {
                out.push_back("-B" + esc(dir));
                out.push_back("-L" + esc(dir));
                out.push_back("-Wl,-rpath-link," + esc(dir));
            }
            // Sysroot mode still needs the interpreter named explicitly when
            // we know it. mcpp replaces gcc's `*link:` to stop the payload's
            // accumulated rpath entries reaching artifacts, and the pristine
            // spec it restores carries the HOST's default loader — so removing
            // the addressing without supplying a replacement would silently
            // hand every artifact /lib64/ld-linux. The hermeticity check
            // catches that, which is how it was found.
            if (!loader.empty())
                out.push_back("-Wl,--dynamic-linker=" + esc(loader));
            // ...and the runtime search path, for the same reason. Replacing
            // `*link:` removes the rpath the payload's specs used to inject
            // along with the loader; supplying one without the other produces
            // a binary whose interpreter is right and whose libm is not found.
            for (auto& dir : libDirs) {
                out.push_back("-L" + esc(dir));
                out.push_back("-Wl,-rpath," + esc(dir));
            }
            return out;
        }
        if (mode != CLibMode::PayloadFirst) return out;
        if (!crtDir.empty()) out.push_back("-B" + esc(crtDir));
        for (auto& dir : libDirs) {
            out.push_back("-L" + esc(dir));
            out.push_back("-Wl,-rpath," + esc(dir));
        }
        // Emitted for BOTH drivers.
        //
        // GCC used to be left to its specs here, on the theory that the
        // install-time fixup owned the loader. That made the RUN side a
        // per-toolchain-install decision while the COMPILE side stayed
        // per-build, and the two named different glibc versions the moment a
        // second one was installed.
        //
        // mcpp already refuses to depend on clang's install-time cfg
        // (`--no-default-config`, "reproducible builds, no dependence on the
        // install-time-generated cfg"). The same reasoning had simply never
        // been applied to gcc. Measured: an explicit -Wl,--dynamic-linker
        // overrides what the specs inject.
        if (!loader.empty())
            out.push_back("-Wl,--dynamic-linker=" + esc(loader));
        return out;
    }

    std::string link_flags(const PathEscape& esc) const {
        return render_tokens(link_tokens(esc));
    }
};

// Clang cfg-bypass driver model: everything a consumer needs to emit so that
// `--no-default-config` (reproducible builds, no dependence on the
// install-time-generated cfg) still yields a working libc++ toolchain.
struct ClangDriverModel {
    bool hasCfg = false;                       // sibling <driver>.cfg exists
    std::filesystem::path cfgPath;
    std::filesystem::path llvmRoot;            // <bin>/../
    std::vector<std::filesystem::path> cxxIncludes;  // the C++ layer's header dirs
    std::vector<std::filesystem::path> libDirs;      // libc++/compiler-rt libs
    // The library those headers are, as `-stdlib=` names it: the payload's
    // libc++, or a base package's library (empty: a name clang has no word for).
    std::string stdlib = "libc++";

    // "--no-default-config" "-nostdinc++" "-isystem<...>" (compile side), as
    // argv tokens. -stdlib=libc++ is deliberately left to callers: compile
    // commands for C files must not carry it.
    // `stdlibSelect` inserts `-stdlib=libc++` immediately after `-nostdinc++`,
    // where the std module build has always put it. Position is not free
    // here: the rendered string is part of the std cache identity, so moving
    // the flag would invalidate every user's std BMIs for no behavioural gain.
    std::vector<std::string> compile_tokens(const PathEscape& esc,
                                            bool stdlibSelect = false) const {
        std::vector<std::string> out{"--no-default-config"};
        for (auto& t : cxx_tokens(esc, stdlibSelect)) out.push_back(std::move(t));
        return out;
    }

    // The C++ layer's half of the above, without the cfg bypass: what a driver
    // with no cfg beside it is told when the C++ layer is not its own payload's
    // (a base package's, mcpp#965). The library selected is the layer's.
    std::vector<std::string> cxx_tokens(const PathEscape& esc,
                                        bool stdlibSelect = false) const {
        std::vector<std::string> out{"-nostdinc++"};
        if (stdlibSelect && !stdlib.empty()) out.push_back("-stdlib=" + stdlib);
        for (auto& inc : cxxIncludes) out.push_back("-isystem" + esc(inc));
        return out;
    }

    std::string compile_flags(const PathEscape& esc) const {
        return render_tokens(compile_tokens(esc));
    }

    // Link-side driver selection, matching the cfg xlings generates: the
    // linker, the compiler runtime and the unwinder. A tree named by path
    // states its own (`Toolchain::treeLinkWords`, design 2026-11-27 §3.1.2):
    // `-fuse-ld=lld` only when it has lld, a runtime word only when its driver
    // has that library.
    std::vector<std::string> linkWords{"-fuse-ld=lld", "--rtlib=compiler-rt",
                                       "--unwindlib=libunwind"};

    // The selection on a link line: with `-stdlib=libc++` for a link with C++
    // in it. A link that has no C++ (mcpp#426) takes the rest: the compiler
    // runtime and the unwinder are just as much a C decision, and dropping
    // them would make a C link resolve __udivti3 differently from every other
    // link in the same build.
    std::string link_driver_flags(bool cxx) const {
        std::string out = cxx ? " -stdlib=libc++" : "";
        for (auto const& w : linkWords) out += " " + w;
        return out;
    }

    // Same, as argv tokens, WITHOUT `-stdlib=libc++`: a driver invocation that
    // both compiles and links (build.mcpp) already carries it on the compile
    // side via HostFlagOptions::clangStdlibSelect, and repeating it is noise.
    // Plus the libc++/compiler-rt library dirs, which a self-contained host
    // helper needs to both link against and find at run time.
    std::vector<std::string> link_tokens(const PathEscape& esc) const {
        std::vector<std::string> out = linkWords;
        for (auto& d : libDirs) {
            out.push_back("-L" + esc(d));
            out.push_back("-Wl,-rpath," + esc(d));
        }
        return out;
    }
};

// ── loader resolution: the row's data ────────────────────────────────────
//
// A row states the program interpreter its dynamic programs name (`loader`,
// SPEC-016 §2.1): the path on the machine that runs them. The file name of
// that path is what a payload's library directory holds, and the path itself
// is what a shipped binary's PT_INTERP reads. A triple no row states one for
// has neither; `resolve_loader` then takes the first `ld-*.so*` of the
// directory.

// The distro-side loader path of a target (`mcpp pack`, the host's own root).
std::string distro_loader_path(std::string_view targetTriple);

// Its file name; empty when the row states none.
std::string loader_filename(std::string_view targetTriple);

std::filesystem::path resolve_loader(const std::filesystem::path& libDir,
                                     std::string_view targetTriple);

// Locate a glibc payload's lib dir (lib64 preferred, then lib) that actually
// carries a dynamic loader. Replaces the hand-rolled
// `exists(lib64/ld-linux-x86-64.so.2)` probes scattered through
// lifecycle/post_install.
std::filesystem::path payload_lib_dir_with_loader(
    const std::filesystem::path& payloadVersionRoot,
    std::string_view targetTriple = {});

ClangDriverModel resolve_clang_driver(const Toolchain& tc);

// THE NAME lld RUNS UNDER FOR A LINK OF `tc`'s TARGET: `lld-link` on the MSVC
// ABI, `ld64.lld` for Mach-O, `wasm-ld` for wasm, `ld.lld` otherwise (the MinGW
// driver runs the ELF name too). Without the host's executable suffix.
std::string_view lld_name(const Toolchain& tc);

// THE WORDS THAT HAND `tc.linker` TO A CLANG DRIVER, by the route each driver
// reads it (SPEC-006 §3.12; measured with `-###` on LLVM 23.1.3):
//   ELF, Mach-O, MinGW  `--ld-path=<path>`, after `-fuse-ld=lld` when the
//                       program is an lld, which tells the driver so
//   wasm                `-fuse-ld=<path>`: the wasm linker reads no `--ld-path`
//   MSVC ABI            `-B<directory> -fuse-ld=<name>`: this route reads no
//                       `--ld-path`, and prefixes a name that holds a directory
//                       with the triple; it finds `<name>` or `<name>.exe` in a
//                       `-B` directory before any other
// Empty when no linker is named.
std::vector<std::string> linker_words(const Toolchain& tc, const PathEscape& esc);

// A linker's file name without a trailing `.exe`: the name the MSVC route
// selects it by, and the name that tells an lld. On that route `link` and `lld`
// name programs the driver finds by its own rules, so a linker of either name
// cannot be selected by address.
std::string linker_name(const std::filesystem::path& linker);

ToolchainLinkModel resolve_link_model(const Toolchain& tc);

} // namespace mcpp::toolchain

module :private;

import mcpplibs.os.platform;
import mcpp.toolchain.apple_sdk;
import mcpp.toolchain.triple;
import mcpp.toolchain.target_rows;
import mcpp.toolchain.target_schema;

namespace mcpp::toolchain {

std::string no_escape(const std::filesystem::path& p) { return p.string(); }

namespace {

// The target's object format, with the architecture's word for a triple the
// vocabulary does not parse (`wasm32-wasip1`): the driver chooses its link by it.
bool links_wasm(const Toolchain& tc) {
    if (auto t = triple::parse(tc.targetTriple)) return t->is_wasm();
    return tc.targetTriple.starts_with("wasm");
}
bool links_mach_o(const Toolchain& tc) {
    if (auto t = triple::parse(tc.targetTriple)) return t->is_mach_o();
    return tc.targetTriple.contains("-apple-");
}

}  // namespace

std::string_view lld_name(const Toolchain& tc) {
    if (is_msvc_target(tc)) return "lld-link";
    if (links_mach_o(tc)) return "ld64.lld";
    if (links_wasm(tc)) return "wasm-ld";
    return "ld.lld";
}

std::string linker_name(const std::filesystem::path& linker) {
    auto name = linker.filename().string();
    if (name.size() > 4) {
        auto ext = name.substr(name.size() - 4);
        std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == ".exe") name.resize(name.size() - 4);
    }
    return name;
}

std::vector<std::string> linker_words(const Toolchain& tc, const PathEscape& esc) {
    if (tc.linker.empty()) return {};
    if (is_msvc_target(tc))
        return {"-B" + esc(tc.linker.parent_path()), "-fuse-ld=" + linker_name(tc.linker)};
    if (links_wasm(tc)) return {"-fuse-ld=" + esc(tc.linker)};
    // An lld, by the names lld answers to: the driver then passes what only lld takes.
    const auto name = linker_name(tc.linker);
    const bool lld = name == "ld.lld" || name == "ld64.lld" || name == "lld-link" || name == "wasm-ld";
    std::vector<std::string> out;
    if (lld) out.push_back("-fuse-ld=lld");
    out.push_back("--ld-path=" + esc(tc.linker));
    return out;
}

std::string render_tokens(const std::vector<std::string>& tokens) {
    std::string out;
    for (auto const& t : tokens) { out += ' '; out += t; }
    return out;
}

std::string distro_loader_path(std::string_view targetTriple) {
    auto t = triple::parse(targetTriple);
    auto const* r = target::find_row(t ? t->str() : std::string(targetTriple));
    return r ? std::string(r->loader) : std::string{};
}

std::string loader_filename(std::string_view targetTriple) {
    const auto p = distro_loader_path(targetTriple);
    const auto slash = p.rfind('/');
    return slash == std::string::npos ? p : p.substr(slash + 1);
}

std::filesystem::path resolve_loader(const std::filesystem::path& libDir,
                                     std::string_view targetTriple) {
    if (libDir.empty()) return {};
    std::error_code ec;

    // 1. The row's loader.
    if (auto name = loader_filename(targetTriple); !name.empty()) {
        auto p = libDir / name;
        if (std::filesystem::exists(p, ec)) return p;
    }

    // 2. Glob fallback: ld-*.so*
    for (auto it = std::filesystem::directory_iterator(libDir, ec);
         !ec && it != std::filesystem::directory_iterator{}; it.increment(ec)) {
        auto name = it->path().filename().string();
        if (name.starts_with("ld-") && name.find(".so") != std::string::npos
            && it->is_regular_file(ec))
            return it->path();
    }
    return {};
}

std::filesystem::path payload_lib_dir_with_loader(
    const std::filesystem::path& payloadVersionRoot,
    std::string_view targetTriple) {
    for (auto sub : {"lib64", "lib"}) {
        auto candidate = payloadVersionRoot / sub;
        if (!resolve_loader(candidate, targetTriple).empty())
            return candidate;
    }
    return {};
}

ClangDriverModel resolve_clang_driver(const Toolchain& tc) {
    ClangDriverModel dm;
    if (!is_clang(tc) || tc.binaryPath.empty()) return dm;
    dm.cfgPath = tc.binaryPath.parent_path()
               / (tc.binaryPath.stem().string() + ".cfg");
    dm.hasCfg = std::filesystem::exists(dm.cfgPath);
    // A TOOLCHAIN NAMED BY PATH HAS NO GENERATED CFG (mcpp#755). The cfg of a
    // managed payload is an OUTPUT of this machinery (docs/91 §5.1), written
    // so a direct invocation of the payload's clang works; mcpp's own
    // invocations bypass it and state every path themselves. A tree mcpp does
    // not own is not written into, so the model is opened by what the cfg
    // would have pointed at instead: libc++ beside the driver.
    if (!dm.hasCfg && !tc.localRoot.empty()) {
        std::error_code ec;
        const auto root = tc.binaryPath.parent_path().parent_path();
        dm.hasCfg = std::filesystem::exists(root / "include" / "c++" / "v1", ec);
    }
    if (dm.hasCfg) dm.llvmRoot = tc.binaryPath.parent_path().parent_path();
    if (tc.treeLinkWords) dm.linkWords = *tc.treeLinkWords;
    // A BASE PACKAGE'S C++ HEADERS STAND WHERE THE PAYLOAD'S WOULD (E5), so
    // every reader of this model -- a unit, the std module, a build program --
    // compiles against the library the base links.
    //
    // WHETHER OR NOT THE PAYLOAD CARRIES A CFG (mcpp#965). Which library is the
    // C++ layer is the target's fact; a cfg beside the driver is a fact of one
    // installation. The Windows LLVM payload carries none, and this answer was
    // taken only after the cfg was found: on a Windows host the std module of a
    // libstdc++ base (the Hurd and Haiku rows of mcpp-platforms) was
    // precompiled with neither the base's directories nor `-nostdinc++`, and
    // stopped at `'bits/stdc++.h' file not found`.
    if (!tc.base.layers.cxx.empty()) {
        dm.cxxIncludes = tc.base.layers.cxxIncludes;
        const auto& layer = tc.base.layers.cxx;
        dm.stdlib = layer == "libc++" || layer == "libstdc++" ? layer : std::string{};
        return dm;
    }
    if (!dm.hasCfg) return dm;
    // A TARGET WHOSE C LIBRARY A PLATFORM DESCRIBES TAKES NONE OF THE
    // PAYLOAD'S OWN TARGET SIDE (E1): its libc++ headers and runtime
    // directories are built for the payload's host. Measured on a FreeBSD row
    // a platform defined (2026-11-10): the payload's `include/c++/v1` reached C
    // units (`'__config_site' file not found`), and its `lib/<host triple>`
    // reached the link and the artifact's RPATH.
    if (auto t = mcpp::toolchain::triple::parse(tc.targetTriple); t && t->c_library_by_platform())
        return dm;
    auto libcxxInclude = dm.llvmRoot / "include" / "c++" / "v1";
    dm.cxxIncludes.push_back(libcxxInclude);

    // THE PAYLOAD'S DIRECTORIES ARE NAMED IN LLVM'S VOCABULARY, AND THIS
    // LOOKUP USED mcpp'S.
    //
    // `include/<triple>/c++/v1` and `lib/<triple>` are written by the LLVM
    // build, so they carry LLVM's spelling — `x86_64-unknown-linux-gnu`.
    // `tc.targetTriple` is mcpp's — `x86_64-linux-gnu`. The two coincide only
    // when the triple was PROBED (`-dumpmachine` answers in LLVM's form), and
    // they come apart the moment a target is named: prepare rewrites
    // `targetTriple` to mcpp's canonical spelling for a retargetable driver.
    //
    // AND THE MISS IS SILENT. Both lookups are `if (exists) push_back`, so
    // a directory that is not found simply does not appear. What is in the one
    // that goes missing is a single file — `__config_site` — which is why the
    // failure this produces reads `'__config_site' file not found` from inside
    // libc++'s own `__config`, names no decision mcpp made, and has been
    // mistaken for a broken payload more than once in this codebase.
    //
    // Measured 2026-08-27, same machine, same compiler, same target:
    //
    //     mcpp build                             include/x86_64-unknown-linux-gnu/c++/v1  
    //     mcpp build --target x86_64-linux-gnu   (absent)
    //
    // BOTH SPELLINGS ARE TRIED, and that is not a heuristic: they are two
    // vocabularies for one fact, and which one a given payload used is a
    // property of how it was built rather than of anything mcpp decides. The
    // LLVM spelling is tried first because it is the one an LLVM payload
    // writes.
    if (!tc.targetTriple.empty()) {
        std::vector<std::string> spellings;
        if (auto t = mcpp::toolchain::triple::parse(tc.targetTriple)) {
            auto llvmForm = t->llvm_triple();
            if (!llvmForm.empty()) spellings.push_back(std::move(llvmForm));
        }
        if (std::ranges::find(spellings, tc.targetTriple) == spellings.end())
            spellings.push_back(tc.targetTriple);

        for (auto const& spelling : spellings) {
            auto targetInclude = dm.llvmRoot / "include" / spelling / "c++" / "v1";
            if (std::filesystem::exists(targetInclude)) {
                dm.cxxIncludes.push_back(targetInclude);
                break;
            }
        }
        for (auto const& spelling : spellings) {
            auto targetLib = dm.llvmRoot / "lib" / spelling;
            if (std::filesystem::exists(targetLib)) {
                dm.libDirs.push_back(targetLib);
                break;
            }
        }
    }
    return dm;
}

ToolchainLinkModel resolve_link_model(const Toolchain& tc) {
    ToolchainLinkModel lm;
    // The kernel headers ahead of the base: one wiring for every mode below, a
    // toolchain's own sysroot included (a native musl toolchain's headers are
    // replaced the same way), and nothing where none were decided.
    lm.kernelIncludes = tc.base.kernel.dirs;
    lm.clangDriver  = is_clang(tc);
    lm.clangWithCfg = resolve_clang_driver(tc).hasCfg;

    // PE targets: no ELF loader, no rpath, no glibc payload/sysroot model.
    // MSVC-ABI Clang gets STL+SDK via the driver, MinGW is self-contained —
    // both want CLibMode::None. Keyed on the TARGET (not the host) so the
    // ELF resolution below stays testable anywhere and a future
    // cross-compile resolves by what it builds FOR.
    if (is_msvc_target(tc) || is_mingw_target(tc)) {
        if (is_msvc_target(tc) && tc.compiler == CompilerId::Clang) {
            lm.msvcToolsDir  = tc.base.msvc.toolsDir;
            lm.winSdkRoot    = tc.base.msvc.sdkRoot;
            lm.winSdkVersion = tc.base.msvc.sdkVersion;
            lm.msvcCompilerVersion = tc.base.msvc.compilerVersion;
        }
        return lm;
    }

    // AND A TARGET WHOSE TOOLCHAIN SHIPS ITS OWN SYSROOT, for the same reason
    // one sentence further up: nothing here describes its C library.
    //
    // THIS IS THE MODEL AND NOT A CHANNEL, and that distinction is the whole
    // reason the gate belongs here. The C-runtime group reaches the link line
    // through TWO of them -- `link_toolchain_flags` and `payload_ld`, both
    // rendering `lm.link_flags()` -- and the comment at the second one records
    // that a reader who fixed only the first "saw the identical error and could
    // reasonably conclude the fix had not worked". Measured here too, on
    // `--target wasm32-emscripten` with the compile side already correct:
    //
    //   wasm-ld: error: unknown argument:
    //     --dynamic-linker=<xim-x-glibc>/lib64/ld-linux-x86-64.so.2
    //   wasm-ld: error: unknown file type:
    //     <xim-x-gcc-runtime>/lib64/libatomic.so
    //
    // This host's loader and this host's libatomic, handed to a WebAssembly
    // linker. `CLibMode::None` is what both channels then render, because they
    // render the model.
    if (auto tt = triple::parse(tc.targetTriple); tt && tt->has_own_sysroot())
        return lm;

    // The compiler's OWN runtime lives beside it, not in the C library:
    // libgcc_s.so.1 for GCC. A produced binary links it whether or not the
    // build ever mentions it, so its directory has to be on the artifact's
    // RUNPATH -- and gcc's patched specs used to put it there, which is
    // exactly why removing that rewrite has to put it back.
    //
    // Both modes need this, and only one got it at first. PayloadFirst
    // artifacts came out with a single RUNPATH entry (the glibc payload) and
    // resolved libgcc_s.so.1 from the HOST -- or, on a machine without one,
    // not at all: `error while loading shared libraries: libgcc_s.so.1`. This
    // developer machine has a usable sysroot, so every local build took the
    // other branch and the gap only surfaced on CI (e2e 29).
    //
    // Not for musl (self-contained sysroot, static world) and not for clang,
    // which brings compiler-rt and libunwind instead.
    auto add_compiler_runtime_dir = [&] {
        if (is_musl_target(tc) || lm.clangDriver || tc.binaryPath.empty()) return;
        // The payload's runtime is built for its host, not for a target whose
        // C library a platform describes (E1).
        if (auto t = mcpp::toolchain::triple::parse(tc.targetTriple); t && t->c_library_by_platform())
            return;
        std::error_code lec;
        auto gccLib = tc.binaryPath.parent_path().parent_path() / "lib64";
        if (std::filesystem::exists(gccLib, lec))
            lm.libDirs.push_back(gccLib);
    };

    auto payload_first = [&] {
        auto& pp = *tc.base.payload;
        lm.mode   = CLibMode::PayloadFirst;
        lm.crtDir = pp.glibcLib;
        lm.libDirs.push_back(pp.glibcLib);
        add_compiler_runtime_dir();
        lm.systemIncludes.push_back(pp.glibcInclude);
        if (!lm.clangDriver && !pp.glibcInclude.empty())
            lm.headerSysroot = pp.glibcInclude.parent_path();
        // Resolved for both drivers now that both emit it.
        lm.loader = resolve_loader(pp.glibcLib, tc.targetTriple);
    };
    auto sysroot_mode = [&](const std::filesystem::path& root) {
        lm.mode    = CLibMode::Sysroot;
        lm.sysroot = root;
        // A STATED BASE IS THE C LIBRARY, AND IT SAYS WHAT A BINDING ARTIFACT
        // LOADS (design 2026-10-23 §4.5-§4.6). Its loader and the directories
        // that hold its libc, measured where it was resolved, replace the
        // ecosystem payload's -- which this artifact does not touch. A floor
        // (a cross target) names neither: the pristine spec's standard loader
        // path is the right one on the machine the artifact will run on.
        // #755 reused this branch for a stated sysroot with the payload
        // pointers cleared, so the artifact got the HOST's loader and the
        // SubOS farm's libc (scenario D); that is what this replaces.
        if (tc.base.stated()) {
            lm.linkerSysroot = !lm.clangDriver;
            if (tc.base.runtime == base::Runtime::Binding) {
                lm.loader = tc.base.loader;
                for (auto const& d : tc.base.runtimeDirs) lm.libDirs.push_back(d);
            }
            // A FLOOR'S DYNAMIC ARTIFACT NAMES THE ROW'S LOADER (SPEC-016 §6):
            // the path on the machine that runs it, which the base resolution
            // took from the row. No directory joins it: the artifact's
            // libraries are that machine's.
            else if (tc.base.runtime == base::Runtime::Floor && !tc.base.interpreter.empty()) {
                lm.loader = tc.base.interpreter;
            }
            if (tc.base.multiarch && !tc.base.multiarchTuple.empty()) {
                lm.multiarchIncludes.push_back(root / "usr" / "include" / tc.base.multiarchTuple);
                lm.multiarchLibDirs.push_back(root / "usr" / "lib" / tc.base.multiarchTuple);
                lm.multiarchLibDirs.push_back(root / "lib" / tc.base.multiarchTuple);
            }
            add_compiler_runtime_dir();
            return;
        }
        // Name the interpreter even here: see link_tokens. The payload is the
        // address (R6 — artifacts bind the payload, never the mutable view),
        // and it is known whenever a runtime binding resolved.
        //
        // The pair mirrors exactly what fixup_gcc_specs used to bake in
        // (`<glibcLib>:<gccLib>`): the C library, and the compiler's own
        // runtime (libgcc_s, libstdc++). Emitting it per build is the whole
        // point — the baked copy was a per-toolchain-install decision that no
        // longer matched the per-build one, and it accumulated one dead entry
        // per home that ever touched the shared payload.
        //
        // Never for a musl target. Its sysroot is self-contained -- it brings
        // its own libc, CRT and loader -- and the glibc payload here belongs
        // to the HOST toolchain, which merely happens to be probed alongside.
        // Putting it on the link path let ld pull glibc's static libc.a into a
        // musl link: `undefined reference to _DYNAMIC`, `hidden symbol
        // _DYNAMIC isn't defined`, from dl-reloc-static-pie.o. The musl branch
        // below already says this about headers; it holds for libraries and
        // the loader too.
        if (!is_musl_target(tc)
            && tc.base.payload && !tc.base.payload->glibcLib.empty()) {
            lm.loader = resolve_loader(tc.base.payload->glibcLib, tc.targetTriple);
            lm.libDirs.push_back(tc.base.payload->glibcLib);
        }
        add_compiler_runtime_dir();
    };

    // A target that parses and is not Mach-O; a target that says nothing is the
    // machine's own.
    const auto parsedTarget = triple::parse(tc.targetTriple);
    const bool names_another_system = parsedTarget && !parsedTarget->is_mach_o();

    if (lm.clangWithCfg) {
        // Bundled LLVM: payload first (PR #62 principle — the sysroot comes
        // from the toolchain payload, not from an environment directory),
        // then the macOS SDK, then a probed sysroot.
        if (tc.base.payload) payload_first();
        else if (tc.base.stated() && tc.base.address == base::Address::AppleIsysroot) {
            // A stated macOS SDK (`macosx@<version>`, `{ path }`), located
            // once by the base resolution.
            lm.mode = CLibMode::Sysroot;
            lm.sysroot = tc.base.root;
        }
        else if (auto sdk = (mcpplibs::os::host() == mcpplibs::os::platform::macos) && !names_another_system
                                ? mcpp::toolchain::apple::sdk_path() : std::nullopt) {
            // `macosx@system`: the SDK `xcrun` answers on an Apple host. Only
            // there -- `sdk_path` reads `SDKROOT` on every host now, and an
            // SDK must not become the sysroot of a Linux build. AND ONLY FOR A
            // MACH-O TARGET: the host alone used to decide, so a target of
            // another system whose base is a sysroot package compiled against
            // the macOS SDK on a macOS host (x86_64-netbsd, 2026-11-17:
            // `--sysroot=.../MacOSX.sdk`, then libc++'s `__locale` on
            // `use of undeclared identifier '_CTYPE_BL'`).
            lm.mode = CLibMode::Sysroot;
            lm.sysroot = *sdk;
        }
        else if (!tc.base.root.empty()) sysroot_mode(tc.base.root);
    } else if (!tc.base.root.empty()) {
        // GCC (or clang without cfg): --sysroot is required for GCC's
        // include-fixed headers (stdlib.h wrapper).
        sysroot_mode(tc.base.root);
    } else if (tc.base.payload) {
        payload_first();
    }
    return lm;
}

} // namespace mcpp::toolchain

