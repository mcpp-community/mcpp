// mcpp.toolchain.platform — the host/target platform axes, as distinct types,
// and the facts of the host in the toolchain model's vocabulary.
//
// mcpp resolves "which platform?" along TWO axes that are equal only for a
// native build:
//
//   host   — the machine mcpp is running on. Correct for host TOOLS: the
//            toolchain payload, ninja, patchelf.
//   target — the platform the produced binaries will run on. Correct for
//            anything compiled INTO the user's build: a dependency's
//            sources, flags, deps, and the prebuilt asset chosen for it.
//
// Both are spelled in the xpkg descriptor vocabulary (linux | macosx |
// windows) and both were plain std::string_view, so mixing them cost
// nothing and read identically. #254: every xpkg per-OS section and every
// xpm version table was keyed on a compile-time HOST constant, while
// `[target.'cfg(...)']` was evaluated against the RESOLVED TARGET — the same
// decision derived two different ways. Cross-compiling therefore spliced the
// host's section into a dependency built for the target. Native builds hide
// it, because there the two axes coincide, which is why three-platform CI
// never caught it.
//
// Making them separate types means an API states which axis it wants, and a
// call site must name the axis it is supplying. There is deliberately no
// conversion between them and no constructor from a bare string: the
// interesting bugs here are all "the wrong axis was passed", and a string
// parameter cannot express the difference.

export module mcpp.toolchain.platform;

import std;
import mcpplibs.os.env;
import mcpplibs.os.platform;

export namespace mcpp::toolchain::platform {

// THE MACHINE mcpp RUNS ON, in the toolchain model's vocabulary. Each is a fact
// of the host, read where a HOST answer is the right one (a host tool, a
// payload for this machine); an artifact for a target asks the target's triple.
//
// The system is asked of `mcpplibs::os::host()`: a constant expression in a
// build for a system, known when an ok image is loaded (design 2026-12-18 M10),
// so these are functions, constant where the build is native. The architecture
// is the build's in both: an image runs on a machine of its own architecture.
constexpr std::string_view name() { return mcpplibs::os::name(mcpplibs::os::host()); }
inline constexpr std::string_view host_arch = mcpplibs::os::name(mcpplibs::os::ARCH);
// Whether this mcpp is an ok image (openkal SPEC clause 12) rather than a program of one system.
inline constexpr bool kOkImage = mcpplibs::os::is_openkal;
constexpr bool host_is(mcpplibs::os::platform p) { return mcpplibs::os::host() == p; }
// Whether the system started this mcpp itself, and mcpp is an image: no loader says that it runs upon another system.
// Such a system starts images and no program of another (SPEC-013 §4.3).
inline bool starts_images_alone() {
    if constexpr (kOkImage) return !mcpplibs::os::env::loader().has_value();
    else return false;
}
// WHOSE PROGRAMS THIS MACHINE STARTS. `host_is` answers the conventions of paths and names, which a system that starts
// images alone shares with Linux. What is a fact of the programs -- their C library and its loader, an ELF file's search
// path, the tools that rewrite one -- is asked here.
inline bool starts_programs_of(mcpplibs::os::platform p) { return host_is(p) && !starts_images_alone(); }
constexpr std::string_view xpkg_platform() {
    return host_is(mcpplibs::os::platform::windows) ? "windows"
         : host_is(mcpplibs::os::platform::macos)   ? "macosx" : "linux";
}
constexpr std::string_view static_lib_ext() { return host_is(mcpplibs::os::platform::windows) ? ".lib" : ".a"; }
constexpr std::string_view shared_lib_ext() {
    return host_is(mcpplibs::os::platform::windows) ? ".dll"
         : host_is(mcpplibs::os::platform::macos)   ? ".dylib" : ".so";
}
constexpr std::string_view lib_prefix() { return host_is(mcpplibs::os::platform::windows) ? "" : "lib"; }
// macOS and Windows cannot link fully static.
constexpr bool supports_full_static() { return host_is(mcpplibs::os::platform::linux); }
// ELF and Mach-O.
constexpr bool supports_rpath() { return !host_is(mcpplibs::os::platform::windows); }
// macOS: -lc++.
constexpr bool needs_explicit_libcxx() { return host_is(mcpplibs::os::platform::macos); }

// Is this Linux an Android (D21)? `ANDROID_ROOT` and `ANDROID_DATA` are set in
// every Android process environment (Termux included), and
// `/system/bin/linker64` is bionic's dynamic loader. Answers which shell exists
// and how a failure is explained; it does not choose a toolchain: Android takes
// the same default as GNU/Linux on its architecture.
bool is_android_host();

}  // namespace mcpp::toolchain::platform

export namespace mcpp::toolchain::platform {

// THE spelling rule, and the only one.
//
// One platform has two names: the triple vocabulary says `macos`, an xpkg
// descriptor and xlings' own project file say `macosx`. Every place that has
// to accept both — a target's `os` token, a `[xlings.workspace]` platform
// table, a descriptor's per-OS section — asks here, so the alias cannot be
// half-known. `nullopt` means the token names none of the three, which the
// caller decides how to treat: `descriptor_keys_for_os` gives the row's own
// keys, a manifest parser reports it.
std::optional<std::string_view> xpkg_platform_key_for(std::string_view os);

// The three keys a descriptor has a block for, in that vocabulary.
inline constexpr std::string_view xpkg_platforms[] = {"linux", "macosx", "windows"};

// A resolved xpkg platform axis: the descriptor blocks a build reads, in the
// order it reads them. Only obtainable through one of the axis types below, so
// possession of one implies somebody decided which axis it came from.
//
// A descriptor is read through the FIRST of `keys()` it has a block for. The
// primary key, `key()`, is the one messages name.
class PlatformKey {
public:
    std::string_view key() const { return keys_.front(); }
    std::span<const std::string> keys() const { return keys_; }

    bool operator==(const PlatformKey& other) const { return keys_ == other.keys_; }

protected:
    explicit PlatformKey(std::vector<std::string> keys) : keys_(std::move(keys)) {}

private:
    std::vector<std::string> keys_;
};

// The machine mcpp itself is running on.
class HostPlatform : public PlatformKey {
public:
    static HostPlatform current() {
        return HostPlatform({std::string(xpkg_platform())});
    }
    // The block of a PROGRAM this machine starts: a toolchain or another tool of an ecosystem index. It differs from
    // `current()`, by which a package of sources is read, where the system starts images alone.
    static HostPlatform programs() {
        return starts_images_alone() ? HostPlatform({"openkal"}) : current();
    }

private:
    explicit HostPlatform(std::vector<std::string> keys) : PlatformKey(std::move(keys)) {}
};

// The descriptor blocks a target's row reads (design 2026-10-29 §5.1), from
// the triple's `os` token. The build machine takes no part: before 2026.10.30.1
// a token naming no descriptor platform fell back to the HOST's block, so a
// WebAssembly build read `linux` on Linux and `windows` on Windows (#851) and
// an ok image read whichever system it was built on.
//
//   linux (incl. android, musl)  linux        macos  macosx     windows  windows
//   emscripten   emscripten, linux            ios    ios, macosx
//   openkal      openkal, linux (a platform may state its own: descriptor_keys)
//   none         none                         any other token: itself alone
std::vector<std::string> descriptor_keys_for_os(std::string_view os);

// The platform the artifacts being produced will run on.
class TargetPlatform : public PlatformKey {
public:
    // From a resolved triple's `os` token, through the row's descriptor keys.
    // The triple vocabulary says "macos" where xpkg descriptors say "macosx";
    // that translation lives here so no caller has to remember it.
    static TargetPlatform for_os(std::string_view tripleOs) {
        return TargetPlatform(descriptor_keys_for_os(tripleOs));
    }

    // The keys a platform package states (`[platform] descriptor_keys`),
    // which replace its rows' built-in ones.
    static TargetPlatform with_keys(std::vector<std::string> keys) {
        return TargetPlatform(std::move(keys));
    }

    // For tooling that walks platforms it is not running on and is not
    // building for — `mcpp xpkg parse --all-os` lints every per-OS section.
    // Named awkwardly on purpose: it should be obvious at the call site that
    // this is neither axis.
    static TargetPlatform for_lint_of(std::string_view xpkgKey) {
        return TargetPlatform({std::string(xpkgKey)});
    }

private:
    explicit TargetPlatform(std::vector<std::string> keys) : PlatformKey(std::move(keys)) {}
};

} // namespace mcpp::toolchain::platform

module :private;

import mcpp.invocation;

namespace mcpp::toolchain::platform {

std::optional<std::string_view> xpkg_platform_key_for(std::string_view os) {
    if (os == "macos" || os == "macosx") return "macosx";
    if (os == "windows")                 return "windows";
    if (os == "linux")                   return "linux";
    return std::nullopt;
}

std::vector<std::string> descriptor_keys_for_os(std::string_view os) {
    if (auto k = xpkg_platform_key_for(os)) return {std::string(*k)};
    if (os == "emscripten") return {"emscripten", "linux"};
    if (os == "ios")        return {"ios", "macosx"};
    if (os == "openkal")    return {"openkal", "linux"};
    return {std::string(os)};
}

} // namespace mcpp::toolchain::platform

// mcpp.toolchain.platform — the facts of the host that are read at run time.

namespace mcpp::toolchain::platform {

bool is_android_host() {
    if (host_is(mcpplibs::os::platform::linux)) {
        static const bool android = [] {
            if (mcpp::invocation::get("ANDROID_ROOT") && mcpp::invocation::get("ANDROID_DATA")) return true;
            std::error_code ec;
            return std::filesystem::exists("/system/bin/linker64", ec)
                || std::filesystem::exists("/system/bin/linker", ec);
        }();
        return android;
    } else {
        return false;
    }
}

}  // namespace mcpp::toolchain::platform
