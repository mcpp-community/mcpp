// mcpp.toolchain.fingerprint — 11-field fingerprint that gates BMI cache safety.
//
// Per docs/91-toolchain-internals.md, the fingerprint MUST cover:
//   1.  compiler id           2.  compiler version
//   3.  compiler driver identity  4.  target triple
//   5.  stdlib id+version     6.  C++ standard
//   7.  compile flags hash    8.  mcpp version
//   9.  dependency lock hash  10. std module BMI hash
//   11. runtime binding (which libc this targets)
//
// Field 11 is the prerequisite for building one project under two subos. The
// target triple says `x86_64-linux-gnu` for both glibc 2.39 and 2.44, so
// without it switching subos leaves `target/<fp>/` untouched: ninja replays a
// graph whose objects were compiled against the other libc, the link
// succeeds, and the result references symbols the interpreter cannot provide.
//
// MVP uses FNV-1a 64-bit (deterministic, collision-rare-enough for cache
// invalidation); spec calls for SHA-256 but for "did anything change?"
// FNV-1a is operationally sufficient. Swappable later.

export module mcpp.toolchain.fingerprint;

import std;
// `Toolchain`, and nothing else. It used to be reached through
// `mcpp.toolchain.detect`, which re-exports the type it defines in
// `mcpp.toolchain.model` — so the import named a CONSUMER of the type rather
// than its provider, and dragged in toolchain detection, xlings and the
// package manager behind it.
//
// That distinction is not cosmetic here. Every module on the build-program
// side needs this one for `hash_file`, so while this edge pointed at `detect`
// the whole subsystem was transitively above the package manager and could not
// be separated from it. Naming the provider is what makes the layering true.
import mcpp.toolchain.model;
import mcpp.version;

export namespace mcpp::toolchain {

// The version itself lives in the leaf module mcpp.version — see that file for
// why. Kept spelled `mcpp::toolchain::MCPP_VERSION` here because that is what
// every existing reader says, and because the fingerprint genuinely is one of
// its consumers (field 8 of the 10).
inline constexpr std::string_view MCPP_VERSION = mcpp::MCPP_VERSION;

struct FingerprintInputs {
    Toolchain                       toolchain;
    std::string                     cppStandard      = "c++23";
    std::string                     compileFlags;       // canonicalized
    std::string                     dependencyLockHash;// hex string of mcpp.lock
    std::string                     stdBmiHash;        // hex string of pre-built std.gcm
};

struct Fingerprint {
    std::string                     hex;                 // 16 hex chars
    std::array<std::string, 11>     parts;               // each field's stringified form
    // The configuration's lineage (see lineage_text), 16 hex chars: the name of
    // its build directory.
    std::string                     lineage;
    // The base as the configuration states it: its form and canonical spelling
    // (`default`, `path third_party/sysroot`, `package xim:glibc@2.39`). Part of
    // the lineage; what the base holds is in `baseDigest` and evolves.
    std::string                     base;
    // What the base holds, as far as a compiled file is made against it.
    std::string                     baseDigest;
};

// A CONFIGURATION'S LINEAGE (design 2026-10-31 §8.2, 2026-11-12 §17): the
// fingerprint's parts a developer switches between and keeps side by side --
// the compiler family, the target, the standard library's family, the language
// standard, the configuration's flags and the base as it is stated (a program
// built against the default base and against a stated sysroot are two
// configurations). The rest evolve with time: the compiler's version and
// identity, the standard library's version, mcpp's version, the std module and
// the runtime contract, which holds what the base contains -- a base rewritten
// in place is the same configuration, built again in its directory.
//
// THE LINEAGE NAMES THE BUILD DIRECTORY, the whole fingerprint does not. The
// commands of the units compiled there name it (an object's path, the link's
// specs), so a name that changed with each mcpp release changed every command
// of the workspace's members and ninja compiled all of them again, although a
// new fingerprint of the lineage already took the old directory over (measured:
// 2026.11.10.2 to 2026.11.12.1, every member and mtest). A directory named by
// its lineage keeps its paths: ninja compiles what a release really changed.
std::string lineage_text(const Fingerprint& fp);
// The compiler's part of the evolution, and the base's: objects and BMIs of
// another compiler build, or compiled against another content of the base,
// are never reused, so a directory whose records differ here is emptied. A
// base rewritten in place may keep its files' times, which no edge of the
// graph would see.
//
// Two records. `toolchain` is the one every mcpp writes and compares whole, so
// its last line stays the whole runtime contract: with another line, an earlier
// mcpp emptied a directory in which nothing had changed. That contract also
// changes with a package that only sets a variable for running programs
// (mcpp#1136); what a compiled file is made against is `toolchain.base`,
// written beside it, and decides where it is there.
std::string toolchain_text(const Fingerprint& fp);
std::string base_text(const Fingerprint& fp);

std::string hash_file(const std::filesystem::path& p);     // returns 16 hex
std::string hash_string(std::string_view s);               // returns 16 hex
Fingerprint compute_fingerprint(const FingerprintInputs& in);

} // namespace mcpp::toolchain

module :private;

namespace mcpp::toolchain {

namespace {

inline std::string to_hex16(std::uint64_t h) {
    // Hand-rolled to avoid `std::format("{:016x}", ...)` which throws on
    // GCC 15's `import std` (libstdc++ partial format support).
    static constexpr char hex[] = "0123456789abcdef";
    char buf[16];
    for (int i = 15; i >= 0; --i) { buf[i] = hex[h & 0xf]; h >>= 4; }
    return std::string(buf, 16);
}

inline std::uint64_t fnv1a_64(std::string_view data, std::uint64_t seed = 0xcbf29ce484222325ull) {
    std::uint64_t h = seed;
    for (unsigned char c : data) {
        h ^= c;
        h *= 0x100000001b3ull;
    }
    return h;
}

inline std::uint64_t fnv1a_64_file(const std::filesystem::path& p) {
    std::ifstream is(p, std::ios::binary);
    if (!is) return 0;
    std::array<char, 8192> buf;
    std::uint64_t h = 0xcbf29ce484222325ull;
    while (is) {
        is.read(buf.data(), buf.size());
        std::streamsize got = is.gcount();
        for (std::streamsize i = 0; i < got; ++i) {
            h ^= static_cast<unsigned char>(buf[i]);
            h *= 0x100000001b3ull;
        }
    }
    return h;
}

} // namespace

std::string hash_file(const std::filesystem::path& p) {
    return to_hex16(fnv1a_64_file(p));
}

std::string hash_string(std::string_view s) {
    return to_hex16(fnv1a_64(s));
}

Fingerprint compute_fingerprint(const FingerprintInputs& in) {
    Fingerprint fp;
    auto& tc = in.toolchain;

    fp.parts[0] = std::string(tc.compiler_name());
    fp.parts[1] = tc.version;
    fp.parts[2] = !tc.driverIdent.empty()
        ? hash_string(tc.driverIdent)
        : (tc.binaryPath.empty() ? "" : hash_file(tc.binaryPath));
    fp.parts[3] = tc.targetTriple;
    fp.parts[4] = std::format("{} {}", tc.stdlibId, tc.stdlibVersion);
    fp.parts[5] = in.cppStandard;
    fp.parts[6] = hash_string(in.compileFlags);
    fp.parts[7] = std::string(MCPP_VERSION);
    fp.parts[8] = in.dependencyLockHash;
    fp.parts[9] = in.stdBmiHash;
    fp.parts[10] = tc.runtimeContractHash.empty()
        ? tc.runtimeBinding : tc.runtimeContractHash;

    // Combine all parts deterministically.
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (auto& p : fp.parts) {
        h = fnv1a_64(p, h);
        h = fnv1a_64("\x1f", h);   // unit separator
    }
    fp.hex = to_hex16(h);
    // The form, and what it names where that is another word (`source` is both).
    const std::string form{base::form_name(tc.base.form)};
    fp.base = tc.base.text.empty() || tc.base.text == form ? form : std::format("{} {}", form, tc.base.text);
    fp.lineage = hash_string(lineage_text(fp));
    fp.baseDigest = tc.baseDigest.empty() ? fp.parts[10] : tc.baseDigest;
    return fp;
}

std::string lineage_text(const Fingerprint& fp) {
    const auto stdlibFamily = fp.parts[4].substr(0, fp.parts[4].find(' '));
    return std::format("compiler {}\ntarget {}\nstdlib {}\nstandard {}\nconfiguration {}\nbase {}\n",
                       fp.parts[0], fp.parts[3], stdlibFamily, fp.parts[5], fp.parts[6], fp.base);
}

std::string toolchain_text(const Fingerprint& fp) {
    return std::format("compiler {}\ndriver {}\nstdlib {}\nruntime {}\n", fp.parts[1], fp.parts[2], fp.parts[4],
                       fp.parts[10]);
}

std::string base_text(const Fingerprint& fp) {
    return std::format("base {}\n", fp.baseDigest);
}

} // namespace mcpp::toolchain
