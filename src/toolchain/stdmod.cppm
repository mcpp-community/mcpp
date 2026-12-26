module;

// mcpp.toolchain.stdmod — pre-build the `import std` BMI and cache it.
//
// GCC 15 flow (see docs/91-toolchain-internals.md):
//   g++ -std=c++23 -fmodules -Og -c <std.cc> -o std.o
//     ⇒ produces gcm.cache/std.gcm + std.o
//
// Clang/libc++ flow:
//   clang++ -std=c++23 --precompile <std.cppm> -o pcm.cache/std.pcm
//   clang++ -std=c++23 pcm.cache/std.pcm -c -o std.o
//
// We invoke the compiler in a dedicated cache directory so the produced
// BMI is owned by mcpp and reused across every build with the same std identity.
//
// Output layout:
//   <cache_root>/std/<std_identity_key>/
//      gcm.cache/std.gcm        ← GCC BMI
//      pcm.cache/std.pcm        ← Clang BMI
//      std.o                    ← linked into final binaries
//
// The directory used to be named by the WHOLE-PROJECT fingerprint, which folds
// in the root package's name, version and flags — none of which reach the std
// module's compile commands. The metadata written next to the artifacts
// (metadata_for below) has always been the correct identity and has always been
// what validates a hit; only the directory name was wrong. On one machine that
// cost 1014 directories holding 15 distinct identities: 16.1 GB where ~0.5 GB
// was needed, and a `mcpp version bump` re-precompiled std from scratch.

export module mcpp.toolchain.stdmod;

import std;
import mcpp.home;
import mcpp.toolchain.detect;
import mcpp.toolchain.dialect;

export namespace mcpp::toolchain {

struct StdModule {
    std::filesystem::path           cacheDir;            // <cache_root>/std/<key>/
    std::filesystem::path           bmiPath;             // <cacheDir>/gcm.cache/std.gcm
    std::filesystem::path           objectPath;          // <cacheDir>/std.o
    std::filesystem::path           compatBmiPath;       // <cacheDir>/pcm.cache/std.compat.pcm
    std::filesystem::path           compatObjectPath;    // <cacheDir>/std.compat.o
};

struct StdModError { std::string message; };

// The note a failed precompile of the std module carries after its diagnostics, where they name
// a known cause (a non-ASCII path in gcc's module mapper; the UP-18 defect of clang with Visual
// Studio 2026's STL for aarch64), else empty. `diagnostics` are both of the compiler's streams.
std::string precompile_failure_note(std::string_view diagnostics, std::string_view command);

// WHAT ensure_built WOULD BUILD, WITHOUT BUILDING IT.
//
// The cache directory, the artifact paths and the build commands are all
// derived before any compiler runs; deriving them creates no directory and
// starts no process. A caller that describes a build rather than performing it
// (the build database) reads this, and ensure_built reads the same derivation,
// so the two cannot name different directories or commands.
struct StdModuleDescription {
    std::filesystem::path           cacheDir;
    std::filesystem::path           bmiPath;
    std::filesystem::path           objectPath;
    std::filesystem::path           compatBmiPath;       // empty without std.compat
    std::filesystem::path           compatObjectPath;    // empty without std.compat
    std::vector<std::string>        stdCommands;         // as run, in order
    std::vector<std::string>        compatCommands;      // as run, in order
};

std::filesystem::path default_cache_root();

// Build std module if not already cached. Returns paths to BMI + object.
// `macos_deployment_target` is the RESOLVED value from
// platform::macos::deployment_target() — it must match what flags.cppm
// emits for normal TUs, or the produced std.pcm targets a different
// arm64-apple-macosxNN triple than the code importing it.
std::expected<StdModule, StdModError> ensure_built(
    const Toolchain&                  tc,
    std::string_view                  cpp_standard,
    std::string_view                  cpp_standard_flag,
    std::string_view                  macos_deployment_target = {},
    const std::filesystem::path&      cache_root = default_cache_root(),
    // MSVC only: the CRT model (`/MT` or `/MD`) the project's TUs use. Same
    // contract as `macos_deployment_target` above and for the same reason —
    // cl bakes `_MSVC_MT` / `_MSVC_MD` into the module, so a std built with the
    // other one makes every importing TU fail in the ucrt headers. It also
    // enters `std_build_commands`, which is part of the cache identity, so two
    // CRT models cannot share a cache directory.
    std::string_view                  msvc_crt_flag = {},
    // Whether `std.compat` is built (2026.10.5.2): only when a unit imports
    // it. The derivation, and so the cache identity and metadata, is the same
    // either way, so a later build that does import it adds the BMI to the
    // same directory and leaves `std` as it is.
    bool                              want_compat = true);

// The derivation ensure_built builds from, with the same parameters. Without
// `want_compat` the description names no `std.compat` unit.
std::expected<StdModuleDescription, StdModError> describe_std_module(
    const Toolchain&                  tc,
    std::string_view                  cpp_standard,
    std::string_view                  cpp_standard_flag,
    std::string_view                  macos_deployment_target = {},
    const std::filesystem::path&      cache_root = default_cache_root(),
    std::string_view                  msvc_crt_flag = {},
    bool                              want_compat = true);

} // namespace mcpp::toolchain

module :private;

import mcpp.home.files;   // mark_used, FileLock
import mcpp.libs.blob_store;
import mcpp.libs.entry_payloads;
import mcpp.libs.entry_sizes;
import mcpp.build.dirlock;
import mcpp.ui;
import nlohmann.json;
import mcpplibs.os.platform;
import mcpp.build.command_line;
import mcpp.run;
import mcpp.toolchain.clang;
import mcpp.toolchain.fingerprint;
import mcpp.toolchain.gcc;
import mcpp.toolchain.hostflags;
import mcpp.toolchain.linkmodel;
import mcpp.toolchain.msvc;
import mcpp.toolchain.msvc_coroutines;

namespace mcpp::toolchain {

namespace {

std::expected<std::string, StdModError> run_capture_command(
    const std::string& cmd,
    const std::vector<std::pair<std::string, std::string>>& env,
    mcpplibs::os::text::encoding text) {
    // BOTH STREAMS ARE READ (mcpp#1115 W3). A compiler writes its diagnostics on its standard
    // error, which went to the terminal while only the standard output was read: the notes that
    // name a known cause from the diagnostics (precompile_failure_note) never saw them, on any path that precompiles
    // the std module (a build program's as the project's). The standard error of a precompile
    // that succeeds is shown as before.
    const auto sh = mcpp::run::shell(cmd);
    auto r = mcpp::run::execute(sh.argv, {.env = env, .streams = mcpp::run::Streams::output_error_kept,
                                          .one_string = sh.one_string, .text = text});
    if (r.exit_code == 0 && !r.error_output.empty()) mcpp::ui::block(r.error_output);
    if (r.exit_code != 0 && r.output.empty()) r.output = std::move(r.error_output);
    else if (r.exit_code != 0 && !r.error_output.empty()) r.output += "\n" + r.error_output;
    if (r.exit_code != 0) {
        // Include the command: its --sysroot/-isystem flags are the first
        // thing needed to diagnose header-resolution failures.
        const auto note = precompile_failure_note(r.output, cmd);
        return std::unexpected(StdModError{
            std::format("std module precompile failed (rc={}):\n{}\ncommand: {}{}",
                        r.exit_code, r.output, cmd, note)});
    }
    return r.output;
}

// A precompile of the MSVC STL's std module that cannot succeed because the
// compiler does not support coroutines on this MSVC ABI says so after the
// error (mcpp.toolchain.msvc_coroutines). Decided from the command, which
// states the ABI whatever the compiler printed.
StdModError with_coroutine_note(StdModError e) {
    e.message += msvc_coroutines::std_module_advice(e.message);
    return e;
}

std::filesystem::path metadata_path(const std::filesystem::path& cacheDir) {
    return cacheDir / "std-module.json";
}

// The directory segment used while deriving the identity, so the build commands
// folded into it do not contain the identity they are about to produce.
constexpr std::string_view kStdKeyPlaceholder = "@std-key@";

// The std module's cache directory name. Derived from the metadata that already
// defines std identity (metadata_for below: compiler, version, driver identity,
// target triple, stdlib, standard + flag, source hashes, build commands) — the
// same object metadata_matches validates a hit against. Naming the directory
// after the whole-project fingerprint instead is what let 15 real identities
// occupy 1014 directories.
//
// Format compatibility is carried by the `build-cache/v1` path segment above
// one, not by an epoch field: a std BMI's validity depends on the toolchain,
// never on mcpp's cache bookkeeping.
std::string std_identity_key(const nlohmann::json& normalized) {
    return hash_string("mcpp-std-key-v1\x1f" + normalized.dump());
}

nlohmann::json metadata_for(const Toolchain& tc,
                            std::string_view cppStandard,
                            std::string_view cppStandardFlag,
                            const std::vector<std::string>& stdCommands,
                            const std::vector<std::string>& compatCommands) {
    nlohmann::json j;
    j["schema"] = 1;
    j["compiler"] = std::string(tc.compiler_name());
    j["compiler_version"] = tc.version;
    j["driver_identity"] = tc.driverIdent.empty()
        ? (tc.binaryPath.empty() ? "" : hash_file(tc.binaryPath))
        : hash_string(tc.driverIdent);
    j["target_triple"] = tc.targetTriple;
    j["stdlib"] = tc.stdlibId;
    j["stdlib_version"] = tc.stdlibVersion;
    j["cpp_standard"] = std::string(cppStandard);
    j["std_flag"] = std::string(cppStandardFlag);
    j["std_module_source"] = tc.stdModuleSource.generic_string();
    j["std_module_source_hash"] = hash_file(tc.stdModuleSource);
    j["std_compat_source"] = tc.stdCompatSource.generic_string();
    j["std_compat_source_hash"] = tc.stdCompatSource.empty() ? "" : hash_file(tc.stdCompatSource);
    j["std_build_commands"] = stdCommands;
    j["std_compat_build_commands"] = compatCommands;
    return j;
}

bool metadata_matches(const std::filesystem::path& path, const nlohmann::json& expected) {
    std::ifstream is(path);
    if (!is) return false;
    nlohmann::json actual;
    try {
        is >> actual;
    } catch (...) {
        return false;
    }
    static constexpr std::array<std::string_view, 14> keys = {
        "schema",
        "compiler",
        "compiler_version",
        "driver_identity",
        "target_triple",
        "stdlib",
        "stdlib_version",
        "cpp_standard",
        "std_flag",
        "std_module_source",
        "std_module_source_hash",
        "std_compat_source",
        "std_compat_source_hash",
        "std_build_commands",
    };
    for (auto key : keys) {
        auto k = std::string(key);
        if (!actual.contains(k) || actual[k] != expected[k]) return false;
    }
    return actual.value("std_compat_build_commands", nlohmann::json::array())
        == expected["std_compat_build_commands"];
}

// THE RECORD IS THE ENTRY'S COMPLETION MARKER (design 2026-11-27 §3.7 point 1):
// written by the process that built the entry once every file of the parts it
// lists is in place, by a rename, so a reader sees the previous record or this
// one and never a part. `parts` lists what is complete: `std`, `std.compat`.
std::expected<void, StdModError> write_metadata(const std::filesystem::path& path,
                                                nlohmann::json metadata,
                                                const std::vector<std::string>& parts) {
    metadata["parts"] = parts;
    if (!mcpp::home::write_replacing(path, metadata.dump(2) + "\n"))
        return std::unexpected(StdModError{
            std::format("cannot write std module metadata '{}'", path.string())});
    return {};
}

// The parts a record states complete; none for a record before 2026.12.4.1,
// which states none.
std::vector<std::string> recorded_parts(const std::filesystem::path& path) {
    const auto text = mcpp::home::read_whole(path);
    if (!text) return {};
    auto doc = nlohmann::json::parse(*text, nullptr, false);
    std::vector<std::string> out;
    if (doc.is_object() && doc.contains("parts") && doc["parts"].is_array())
        for (auto const& p : doc["parts"])
            if (p.is_string()) out.push_back(p.get<std::string>());
    return out;
}

// Toolchain-declared env (MSVC's INCLUDE/LIB/PATH) applies to every std
// module build command; empty for GCC/Clang, whose LD_LIBRARY_PATH need is
// part of the recorded command text (an `env` prefix on Linux).
std::expected<std::string, StdModError> run_commands(
    const std::vector<std::string>& commands, const Toolchain& tc) {
    std::vector<std::pair<std::string, std::string>> env;
    for (auto& ev : tc.envOverrides) env.emplace_back(ev.key, ev.value);
    // The compiler's text in the encoding its dialect states (design
    // 2026-11-19 §20 T2): cl.exe's in the console's code page.
    const auto text = mcpp::toolchain::dialect_for(tc).textEncoding == std::string_view("console")
        ? mcpplibs::os::text::encoding::console : mcpplibs::os::text::encoding::utf8;
    std::string out;
    for (auto const& cmd : commands) {
        if (auto r = run_capture_command(cmd, env, text); !r) return std::unexpected(r.error());
        else out += *r;
    }
    return out;
}

} // namespace

std::string precompile_failure_note(std::string_view diagnostics, std::string_view command) {
    // GCC'S MODULE MAPPER CANNOT CARRY A NON-ASCII PATH. Its protocol
    // (libcody) quotes a header's path into an `INCLUDE-TRANSLATE`
    // request and cannot parse its own encoding of a byte outside ASCII,
    // so every `#include` of the standard library fails with
    // `malformed string` when the toolchain lives under such a path --
    // measured with gcc 16.1.0 under `/tmp/家/` (a path with a space
    // builds). The cause is the path, and the message says so.
    if (diagnostics.find("malformed string") != std::string_view::npos
        && diagnostics.find("INCLUDE-TRANSLATE") != std::string_view::npos
        && std::ranges::any_of(command, [](char c) { return static_cast<unsigned char>(c) >= 0x80; }))
        return "\nnote: gcc's module mapper cannot carry a path outside ASCII, and this "
               "toolchain's path has one (the mcpp home, or the tree it was named by).\n"
               "      Put the home on an ASCII path (`mcpp self init --home <dir>`), or build "
               "with llvm, whose modules do not go through that protocol.";
    // CLANG AND THE MSVC STL OF VISUAL STUDIO 2026 FOR ARM64. clang 23.1.3
    // stops in the UCRT's malloc.h, which the STL's <exception> includes in
    // the module's purview and which declares _alloca once: measured with
    // MSVC 14.52.37025 for aarch64-pc-windows-msvc on x86_64 and ARM64
    // machines; x86_64 with the same headers, and Visual Studio 2022's STL
    // for aarch64, build (design 2026-12-18 VW5; an LLVM defect, mcpp#1027).
    if (diagnostics.find("declaration of '_alloca' in the global module follows declaration in module std")
        != std::string_view::npos)
        return "\nnote: clang does not precompile this Visual Studio's std module for "
               "aarch64-pc-windows-msvc (an LLVM defect, mcpp#1027).\n"
               "      Build with Visual Studio's compiler (`--toolchain msvc@system`, the "
               "default of Windows on ARM64), or for `aarch64-windows-gnu`.";
    return {};
}

std::filesystem::path default_cache_root() {
    // Single resolver (#311). This used to be a private copy of the home
    // resolution that predated Windows' USERPROFILE branch and self-contained
    // installs, so the std BMI cache could land in the *current working
    // directory* (`.mcpp-bmi/`) while dep BMIs went to $MCPP_HOME/bmi.
    return mcpp::home::cache_root();
}

namespace {

struct StdDerivation {
    StdModuleDescription description;
    nlohmann::json       metadata;
};

std::expected<StdDerivation, StdModError> derive_std_module(
    const Toolchain&                  tc,
    std::string_view                  cpp_standard,
    std::string_view                  cpp_standard_flag,
    std::string_view                  macos_deployment_target,
    const std::filesystem::path&      cache_root,
    std::string_view                  msvc_crt_flag)
{
    if (tc.stdModuleSource.empty()) {
        return std::unexpected(StdModError{
            "toolchain has no std module source (import std unsupported on this compiler)"});
    }

    const bool isMsvc = tc.compiler == CompilerId::MSVC;

    // Build sysroot + include flags for std module precompilation, derived
    // from the shared toolchain link model (same resolver as flags.cppm —
    // identical flags also keep the std_build_commands cache key honest).
    // Std module precompilation only needs compile flags (no linker flags),
    // so --no-default-config is safe here on all platforms.
    // Quoted for the shell that runs this command. POSIX keeps the single
    // quotes it always had, byte for byte (the std BMI's cache key includes the
    // command). Windows runs it through cmd.exe, which does not read single
    // quotes: a path with a space -- the MSVC toolset of the clang row, always
    // under `C:\Program Files` -- has to arrive in double quotes.
    const PathEscape shellEsc = [](const std::filesystem::path& p) {
        if (mcpplibs::os::host() == mcpplibs::os::platform::windows)
            return mcpp::build::command_line::quote(p.string());
        else
            return std::format("'{}'", p.string());
    };
    // The shared producer (mcpp.toolchain.hostflags) — the same assembly
    // flags.cppm and the build.mcpp host compile use. This block used to
    // hand-write the clang cfg bypass, which is how it could drift from the
    // other two.
    HostFlagOptions hopt;
    hopt.cfgBypass = HostFlagOptions::CfgBypass::Always;
    hopt.clangStdlibSelect = true;
    // THE STD MODULE IS A TRANSLATION UNIT OF THIS BUILD, so it must see the
    // same header set every unit importing it sees. Taken from the toolchain
    // rather than re-derived: prepare records the resolved answer there once,
    // and a std BMI built against a different C library than its importers is
    // the failure e2e 181 exists for.
    hopt.cAbiPrebuilt = tc.cAbiPrebuilt;
    std::string sysroot_flag =
        render_tokens(host_compile_tokens(tc, hopt, shellEsc));
    // Single-quoted for the shell that runs this command; the value holds `"`
    // and parentheses. Apple targets only (hostflags.cppm).
    for (auto const& w : apple_float_macro_words(tc))
        sysroot_flag += std::format(" '{}'", w);

    // Deployment target appended here rather than passed to the producer
    // ONLY to keep this command string byte-identical to what earlier
    // releases emitted: the string is part of the std cache identity
    // (std_build_commands feeds the cache directory name), so reordering a
    // flag would invalidate every user's std BMIs for no behavioural gain.
    // The VALUE still comes from the one resolver
    // (platform::macos::deployment_target) that flags.cppm and
    // build_program.cppm read — only its position is local.
    if (!macos_deployment_target.empty()) {
        sysroot_flag += std::format(" -mmacosx-version-min={}",
                                    macos_deployment_target);
    }

    // All three providers expose the same command-sequence shape (A5 backend
    // surface normalization) — no per-compiler arity branching here.
    //
    // Everything downstream of the cache directory is derived here, because the
    // directory NAME is derived from the metadata and the metadata contains the
    // build commands, which contain the directory. Resolving that circularity
    // by hand: run this once against a placeholder directory to obtain the
    // identity (that is what "normalized" means — the commands then name a
    // literal placeholder segment instead of a key-specific path), hash it,
    // then run it again against the real directory to get what goes on disk.
    struct Derived {
        std::filesystem::path bmiPath;
        std::filesystem::path objectPath;
        std::vector<std::string> stdCommands;
        std::vector<std::string> compatCommands;
        nlohmann::json metadata;
    };
    auto derive = [&](const std::filesystem::path& cacheDir) {
        Derived d;
        d.bmiPath = isMsvc ? mcpp::toolchain::msvc::std_bmi_path(cacheDir)
                  : is_clang(tc)
                    ? mcpp::toolchain::clang::std_bmi_path(cacheDir)
                    : mcpp::toolchain::gcc::std_bmi_path(cacheDir);
        d.objectPath = cacheDir / (isMsvc ? "std.obj" : "std.o");
        d.stdCommands =
            isMsvc ? mcpp::toolchain::msvc::std_module_build_commands(
                         tc, cacheDir, cpp_standard_flag, msvc_crt_flag)
          : is_clang(tc)
            // #718: `msvc_crt_flag` is empty off the MSVC ABI (every row
            // this build serves except the LLVM one), so passing it here
            // unconditionally changes nothing for a clang row that targets
            // anything else.
            ? mcpp::toolchain::clang::std_module_build_commands(
                  tc, cacheDir, d.bmiPath, sysroot_flag, cpp_standard_flag,
                  msvc_crt_flag)
            : mcpp::toolchain::gcc::std_module_build_commands(
                  tc, cacheDir, sysroot_flag, cpp_standard_flag);
        if (!tc.stdCompatSource.empty()) {
            if (isMsvc) {
                d.compatCommands = mcpp::toolchain::msvc::std_compat_build_commands(
                    tc, cacheDir, cpp_standard_flag, msvc_crt_flag);
            } else if (is_clang(tc)) {
                auto compatBmi = mcpp::toolchain::clang::std_compat_bmi_path(cacheDir);
                d.compatCommands = mcpp::toolchain::clang::std_compat_build_commands(
                    tc, cacheDir, compatBmi, d.bmiPath, sysroot_flag,
                    cpp_standard_flag, msvc_crt_flag);
            } else {
                d.compatCommands = mcpp::toolchain::gcc::std_compat_build_commands(
                    tc, cacheDir, sysroot_flag, cpp_standard_flag);
            }
        }
        d.metadata = metadata_for(tc, cpp_standard, cpp_standard_flag,
                                  d.stdCommands, d.compatCommands);
        return d;
    };

    const auto stdRoot = cache_root / "std";
    auto normalized = derive(stdRoot / kStdKeyPlaceholder).metadata;
    auto identity   = std_identity_key(normalized);

    StdDerivation out;
    auto& desc = out.description;
    desc.cacheDir = stdRoot / identity;
    auto derived = derive(desc.cacheDir);
    desc.bmiPath        = derived.bmiPath;
    desc.objectPath     = derived.objectPath;
    desc.stdCommands    = std::move(derived.stdCommands);
    desc.compatCommands = std::move(derived.compatCommands);
    if (!desc.compatCommands.empty()) {
        desc.compatBmiPath = isMsvc
            ? mcpp::toolchain::msvc::std_compat_bmi_path(desc.cacheDir)
            : is_clang(tc)
              ? mcpp::toolchain::clang::std_compat_bmi_path(desc.cacheDir)
              : mcpp::toolchain::gcc::std_compat_bmi_path(desc.cacheDir);
        desc.compatObjectPath =
            desc.cacheDir / (isMsvc ? "std.compat.obj" : "std.compat.o");
    }
    out.metadata = std::move(derived.metadata);
    return out;
}

} // namespace

std::expected<StdModuleDescription, StdModError> describe_std_module(
    const Toolchain&                  tc,
    std::string_view                  cpp_standard,
    std::string_view                  cpp_standard_flag,
    std::string_view                  macos_deployment_target,
    const std::filesystem::path&      cache_root,
    std::string_view                  msvc_crt_flag,
    bool                              want_compat)
{
    auto d = derive_std_module(tc, cpp_standard, cpp_standard_flag,
                               macos_deployment_target, cache_root, msvc_crt_flag);
    if (!d) return std::unexpected(d.error());
    if (!want_compat) {
        d->description.compatCommands.clear();
        d->description.compatBmiPath.clear();
        d->description.compatObjectPath.clear();
    }
    return std::move(d->description);
}

std::expected<StdModule, StdModError> ensure_built(
    const Toolchain&                  tc,
    std::string_view                  cpp_standard,
    std::string_view                  cpp_standard_flag,
    std::string_view                  macos_deployment_target,
    const std::filesystem::path&      cache_root,
    std::string_view                  msvc_crt_flag,
    bool                              want_compat)
{
    auto derivation = derive_std_module(tc, cpp_standard, cpp_standard_flag,
                                        macos_deployment_target, cache_root,
                                        msvc_crt_flag);
    if (!derivation) return std::unexpected(derivation.error());
    const auto& desc = derivation->description;

    StdModule sm;
    sm.cacheDir   = desc.cacheDir;
    sm.bmiPath    = desc.bmiPath;
    sm.objectPath = desc.objectPath;
    const auto& stdCommands    = desc.stdCommands;
    const auto& compatCommands = desc.compatCommands;
    const auto& metadata       = derivation->metadata;
    auto metaPath = metadata_path(sm.cacheDir);
    // ONE BUILDER PER ENTRY, AND NO LOCK FOR A READER (design 2026-11-27 §3.7,
    // SPEC-011 §3). The entry is shared by every build of this home, and two
    // processes that found it missing compiled into the same files at once: the
    // second clang read a std.pcm the first was rewriting (SIGBUS), and a build
    // went on with no std.o. A builder holds the entry's lock. A reader does
    // not: the record is written last, by a rename, and lists the parts it
    // completed, so a record that lists what this build needs, beside its
    // files, is a finished entry. Before, every build took the lock, a hit
    // included, and a holder that never let go stopped every build of the home
    // that used this toolchain.
    const bool wantCompat = want_compat && !compatCommands.empty();
    // Each file there, and of the size it was built with: a machine that stopped
    // while an entry was written leaves an empty one under its name (mcpp#1132).
    auto named = [&](const std::filesystem::path& file) {
        return file.lexically_relative(sm.cacheDir).generic_string();
    };
    auto whole = [&](std::initializer_list<std::filesystem::path> files) {
        std::vector<std::string> names;
        for (auto const& f : files) names.push_back(named(f));
        return mcpp::libs::entry_sizes::damaged(sm.cacheDir, names).empty();
    };
    auto files_of_std = [&] { return whole({sm.bmiPath, sm.objectPath}); };
    auto files_of_compat = [&] { return whole({desc.compatBmiPath}); };
    // The commands name payloads by path, and a packaging revision replaces what lies there (mcpp#1140).
    auto of_these = [&] {
        return metadata_matches(metaPath, metadata)
            && mcpp::libs::entry_payloads::made_against(sm.cacheDir, sm.bmiPath, tc.payloads);
    };
    auto complete = [&] {
        if (!of_these()) return false;
        const auto parts = recorded_parts(metaPath);
        auto listed = [&](std::string_view p) { return std::ranges::contains(parts, p); };
        return listed("std") && files_of_std() && (!wantCompat || (listed("std.compat") && files_of_compat()));
    };
    auto finished = [&]() -> StdModule {
        // A hit is a use, stated on the record (mcpp::home::mark_used).
        mcpp::home::mark_used(metaPath);
        if (wantCompat) {
            sm.compatBmiPath    = desc.compatBmiPath;
            sm.compatObjectPath = desc.compatObjectPath;
        }
        return sm;
    };
    if (complete()) return finished();

    {
        std::error_code ec;
        std::filesystem::create_directories(sm.cacheDir, ec);
    }
    auto entryLock = mcpp::home::FileLock::acquire(
        sm.cacheDir, ".mcpp-build.lock",
        {.resource = std::format("the std module entry of {} {}", tc.label(), cpp_standard),
         .doing = "building the std module"});
    if (!entryLock)
        return std::unexpected(StdModError{mcpp::build::dirlock::refused(entryLock.error())});
    // Another process may have finished it while this one waited.
    if (complete()) return finished();

    // What is already there, by a record that matches: a record written before
    // 2026.12.4.1 lists no parts, and its files are the parts it built -- they
    // are listed now, once, without compiling them again.
    const bool matches = of_these();
    bool stdDone = matches && files_of_std();
    bool compatDone = matches && stdDone && files_of_compat();
    if (!stdDone) {
        // Rebuilt: the record goes first, so no reader takes the entry while
        // its files are rewritten.
        std::error_code ec;
        std::filesystem::remove(metaPath, ec);
        // A payload may be a hard link to a blob shared with other entries (mcpp#1153). The
        // compiler writes its output in place, so the old name is removed first: writing through
        // the link would change the blob every other entry reads.
        std::filesystem::remove(sm.bmiPath, ec);
        std::filesystem::remove(sm.objectPath, ec);
        std::filesystem::create_directories(sm.bmiPath.parent_path(), ec);
        if (ec) return std::unexpected(StdModError{
            std::format("cannot create '{}': {}", sm.bmiPath.parent_path().string(), ec.message())});

        auto out = run_commands(stdCommands, tc);
        if (!out) return std::unexpected(with_coroutine_note(out.error()));

        if (!std::filesystem::exists(sm.bmiPath)) {
            return std::unexpected(StdModError{
                std::format("expected BMI at '{}' but it wasn't produced; output:\n{}",
                            sm.bmiPath.string(), *out)});
        }
        stdDone = true;
        compatDone = false;
    }

    // Build std.compat after std (std.compat imports std; Clang + MSVC), and
    // only for a build that imports it.
    if (wantCompat && !compatDone) {
        std::error_code ec;
        std::filesystem::remove(desc.compatBmiPath, ec);
        if (!desc.compatObjectPath.empty()) std::filesystem::remove(desc.compatObjectPath, ec);
        if (auto out = run_commands(compatCommands, tc); !out) {
            return std::unexpected(with_coroutine_note(out.error()));
        }
        compatDone = true;
    }

    std::vector<std::string> parts{"std"};
    std::vector<std::string> files{named(sm.bmiPath), named(sm.objectPath)};
    if (compatDone) {
        parts.push_back("std.compat");
        files.push_back(named(desc.compatBmiPath));
        if (!desc.compatObjectPath.empty()) files.push_back(named(desc.compatObjectPath));
    }
    std::vector<std::string> existing;
    for (const auto& f : files) {
        std::error_code ec;
        if (std::filesystem::exists(sm.cacheDir / f, ec)) existing.push_back(f);
    }
    mcpp::libs::blob_store::link_entry(cache_root, sm.cacheDir, existing);
    mcpp::libs::entry_sizes::state(sm.cacheDir, files);
    mcpp::libs::entry_payloads::state(sm.cacheDir, tc.payloads);
    if (auto r = write_metadata(metaPath, metadata, parts); !r) {
        return std::unexpected(r.error());
    }
    return finished();
}

} // namespace mcpp::toolchain
