// mcpp.toolchain.apple_sdk — Apple's SDKs, their layout and versions, and the
// deployment floor: what a toolchain for an Apple target is built against.
//
// Provides:
//   has_xcode_clt()       — detect Xcode Command Line Tools
//   sdk_path(sdk)         — discover an Apple SDK via xcrun ("macosx" default)
//   sdk_layout(sdk)       — the directory names that SDK uses inside Xcode
//   sdk_name_of_root(p)   — which SDK a path IS, for the SDKROOT override
//   supports_full_static  — macOS cannot fully static-link (libSystem)

export module mcpp.toolchain.apple_sdk;

import std;

export namespace mcpp::toolchain::apple {

// Whether macOS supports full static linking (it does not — libSystem
// must be dynamically linked).
constexpr bool supports_full_static = false;

// Check whether Xcode Command Line Tools are installed.
// Returns true if `xcode-select -p` succeeds.
bool has_xcode_clt();

// THREE SDKS, ONE MACHINE. Apple ships the macOS, iPhoneOS and
// iPhoneSimulator SDKs from one developer directory, and mcpp locates
// rather than installs all three: they are not redistributable, which
// is why the iOS rows carry a located `sysroot` instead of a package.
// `sdk` is the name `xcrun --sdk` takes.
inline constexpr std::string_view sdk_macos     = "macosx";
inline constexpr std::string_view sdk_iphoneos  = "iphoneos";
inline constexpr std::string_view sdk_iphonesim = "iphonesimulator";

// Where an SDK lives inside a developer directory: the `.platform`
// directory that holds it, and its own `.sdk` directory name. Pure, and
// nullopt for a name no Apple SDK answers to.
struct SdkLayout {
    std::string_view platformDir;   // e.g. "iPhoneOS.platform"
    std::string_view sdkDir;        // e.g. "iPhoneOS.sdk"
    bool             inCommandLineTools;  // the CLT-only install ships it
};
std::optional<SdkLayout> sdk_layout(std::string_view sdk);

// Which SDK a path IS, derived from its own directory name:
// `MacOSX15.4.sdk` -> "macosx", `iPhoneSimulator18.4.sdk` ->
// "iphonesimulator". Empty when the path does not name an SDK.
//
// THIS EXISTS BECAUSE `SDKROOT` NAMES ONE SDK AND THERE ARE THREE
// QUESTIONS. Honouring it for every request would answer an iOS query
// with a macOS SDK whenever a shell had it set -- a wrong sysroot, which
// fails later as missing headers rather than as a bad override.
std::string sdk_name_of_root(const std::filesystem::path& p);

// Whether an `SDKROOT` override answers a request for `sdk`.
//
// A path that names an SDK answers for that SDK and no other. A path that
// names NO SDK -- a hand-rolled sysroot, which is a spelling clang accepts --
// answers the DEFAULT question only: it is an answer to "the SDK", not to
// "the iPhoneOS SDK". That asymmetry is what keeps today's callers unchanged
// while making a specific request require positive identification.
bool sdkroot_answers(const std::filesystem::path& candidate,
                     std::string_view sdk);

// The version an SDK directory says it is, from its own `SDKSettings.json`
// (`"Version": "18.5"`). Empty when the file is absent or says nothing. Pure
// file reading, so it answers on every host.
std::string sdk_settings_version(const std::filesystem::path& sdkRoot);

// Whether an SDK carries a slice for `target` (`x86_64-ios-simulator`,
// `arm64-macos`), read from the `targets:` list of its `libSystem.tbd`. The
// slice is what decides whether a row can be built against this SDK; a
// vendor's hardware roadmap does not (D16). `unknown` when the stub cannot be
// read. Three named answers rather than an optional bool; measured with GCC
// 16.1, the optional form here left the compiled interface of a module that
// imports this one beside mcpp.modgraph.graph unreadable to its importers.
enum class Slice { unknown, carried, absent };
Slice sdk_has_target(const std::filesystem::path& sdkRoot, std::string_view target);

// Discover an Apple SDK path via `xcrun --show-sdk-path`.
// Returns the SDK path if found, or nullopt. The default argument is
// today's behaviour for today's callers.
std::optional<std::filesystem::path> sdk_path(std::string_view sdk = sdk_macos);

// The version the located SDK was made for, as `xcrun --sdk <name>
// --show-sdk-version` reports it ("18.5"). Empty off macOS and when xcrun
// cannot answer. Read for an iOS row whose manifest states no deployment
// floor, since clang's own default for an unversioned iOS triple is older
// than any SDK on the machine (it refused thread-local storage; measured).
std::optional<std::string> sdk_version(std::string_view sdk);

// Built-in default deployment floor (rustc-style: every target has a
// baseline). 14.0 = the floor of the official LLVM static libc++
// archives; with the default-static stdlib this makes `mcpp run`
// binaries portable to any macOS ≥ 14 out of the box (no declaration
// needed — a fresh user's std::println hello on macOS 14 used to die
// at dyld against the system libc++). Lower floors need a custom
// libc++ build (tracked; data-only swap via xlings-res).
inline constexpr std::string_view default_deployment_target = "14.0";

// Resolve the effective macOS deployment target: the
// MACOSX_DEPLOYMENT_TARGET env var (explicit per-invocation override,
// the convention cargo/rustc/cc honor) wins over `manifestValue` (the
// [build] macos_deployment_target project default), which wins over
// the built-in default floor.
//
// WHETHER IT APPLIES IS A TARGET QUESTION, NOT A HOST QUESTION, so
// `targetIsMacos` is a parameter rather than a `#if defined(__APPLE__)`
// read inside this function. Every reader that folds this value into a
// compiler flag, a triple or the build fingerprint builds for a
// particular target (native or `--target`-crossed), and that target's
// OS -- not the machine running mcpp -- decides whether a macOS floor
// makes sense. The resolution itself (env > manifest > 14.0) never
// consults the host either, which is what makes `mcpp build --target
// aarch64-macos` on Linux honour `macos_deployment_target` at all: the
// old `#if defined(__APPLE__)` guard answered empty on every non-Apple
// host regardless of what the target was.
//
// Each caller answers the "is the target macOS" question itself --
// typically `parsedTriple.os == "macos"` -- and passes the bool.
//
// Result is never empty when `targetIsMacos` is true; always empty
// when it is false. THE single source of truth — flags.cppm, the BMI
// fingerprint rule and the std-module prebuild must all consume this
// same resolution, or cached std.pcm modules drift from the TUs
// (config-mismatch / unstaged-module failures observed on macos CI).
std::string deployment_target(bool targetIsMacos, std::string_view manifestValue);
// The same of the target a triple names; empty for one that has none or carries it in its triple.
std::string deployment_target_of(std::string_view targetTriple, std::string_view manifestValue);

} // namespace mcpp::toolchain::apple

module :private;

import mcpplibs.os.platform;
import mcpp.invocation;
import mcpplibs.os.process;
import mcpp.toolchain.triple;

// mcpp.toolchain.apple_sdk — the implementation: the queries of Apple's own
// tools.

namespace mcpp::toolchain::apple {

namespace {

// What an Apple tool prints, trimmed; empty when it cannot be run or fails.
// Its error output is not read: a probe parses what it captured.
std::string run_capture_trimmed(std::vector<std::string> argv) {
    mcpplibs::os::process::spawn_options o;
    o.program = argv.front();
    o.args.assign(argv.begin() + 1, argv.end());
    o.in = mcpplibs::os::process::stdio::null;
    auto r = mcpplibs::os::process::run(o);
    if (!r || !r->status.success()) return {};
    std::string out = std::move(r->out);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' '))
        out.pop_back();
    return out;
}
} // namespace

bool has_xcode_clt() {
    if (mcpplibs::os::host() == mcpplibs::os::platform::macos) {
        return !run_capture_trimmed({"xcode-select", "-p"}).empty();
    } else {
        return false;
    }
}

std::optional<SdkLayout> sdk_layout(std::string_view sdk) {
    // ONE TABLE, THREE READERS. Every step of `sdk_path` below that names a
    // directory reads it from here, so a fourth SDK is a row and not four
    // edits. `inCommandLineTools` is false for the iOS SDKs because a
    // CLT-only install genuinely does not ship them -- which is a reason the
    // iOS rows can be refused, not a path to probe.
    static constexpr SdkLayout kLayouts[] = {
        { "MacOSX.platform",          "MacOSX.sdk",          true  },
        { "iPhoneOS.platform",        "iPhoneOS.sdk",        false },
        { "iPhoneSimulator.platform", "iPhoneSimulator.sdk", false },
    };
    if (sdk == sdk_macos)     return kLayouts[0];
    if (sdk == sdk_iphoneos)  return kLayouts[1];
    if (sdk == sdk_iphonesim) return kLayouts[2];
    return std::nullopt;
}

std::string sdk_name_of_root(const std::filesystem::path& p) {
    // The installed name carries a version -- `MacOSX15.4.sdk` -- and the
    // requested name does not. Lowercase, drop the suffix, drop the digits.
    //
    // THE SUFFIX IS REQUIRED, because this is positive identification and
    // `.sdk` is the marker Apple's own naming gives it. A directory merely
    // called `MacOSX` names no SDK; `sdkroot_answers` then routes it to the
    // default question, which is what it was before this took a parameter.
    std::string name = p.filename().string();
    for (auto& c : name) c = static_cast<char>(std::tolower(c));
    if (!name.ends_with(".sdk")) return {};
    name.resize(name.size() - 4);
    while (!name.empty() && (std::isdigit(static_cast<unsigned char>(name.back()))
                             || name.back() == '.'))
        name.pop_back();
    for (auto known : {sdk_macos, sdk_iphoneos, sdk_iphonesim})
        if (name == known) return std::string(known);
    return {};
}

bool sdkroot_answers(const std::filesystem::path& candidate,
                     std::string_view sdk) {
    if (!sdk_layout(sdk)) return false;
    auto named = sdk_name_of_root(candidate);
    if (!named.empty()) return named == sdk;
    return sdk == sdk_macos;
}

std::optional<std::string> sdk_version(std::string_view sdk) {
    if (mcpplibs::os::host() == mcpplibs::os::platform::macos) {
        auto v = run_capture_trimmed({"xcrun", "--sdk", std::string(sdk), "--show-sdk-version"});
        if (v.empty()) return std::nullopt;
        return v;
    } else {
        (void)sdk;
        return std::nullopt;
    }
}

std::optional<std::filesystem::path> sdk_path(std::string_view sdk) {
    auto layout = sdk_layout(sdk);
    if (!layout) return std::nullopt;
    // 1. Explicit override wins (matches clang's own SDKROOT handling) -- but
    //    only for a request it answers. See `sdkroot_answers`.
    //
    //    ON EVERY HOST. `SDKROOT` is Apple's own convention for naming an SDK,
    //    and an SDK a developer produced from their own Xcode on Linux is
    //    named the same way (design 2026-10-23 §4.4, D18). The steps below
    //    ask Apple's tools, which exist only on an Apple host.
    if (auto env = mcpp::invocation::get("SDKROOT")) {
        std::filesystem::path p(*env);
        if (std::filesystem::exists(p) && sdkroot_answers(p, sdk)) return p;
    }
    if (mcpplibs::os::host() == mcpplibs::os::platform::macos) {
        // 2. xcrun — the canonical query. The named form is the only one that can
        //    answer for a specific SDK; the generic form returns the ACTIVE
        //    default, so it is tried only for the default request, where it is
        //    today's first probe and stays first.
        std::vector<std::vector<std::string>> cmds;
        if (sdk == sdk_macos) cmds.push_back({"xcrun", "--show-sdk-path"});
        cmds.push_back({"xcrun", "--sdk", std::string(sdk), "--show-sdk-path"});
        for (auto const& cmd : cmds) {
            auto result = run_capture_trimmed(cmd);
            if (!result.empty() && std::filesystem::exists(result))
                return std::filesystem::path(result);
        }
        // 3. Derive from the active developer dir (`xcode-select -p`) — covers
        //    machines where xcrun is misconfigured but the SDK is present.
        auto devdir = run_capture_trimmed({"xcode-select", "-p"});
        if (!devdir.empty()) {
            std::filesystem::path base(devdir);
            for (auto cand : {
                    base / "Platforms" / layout->platformDir / "Developer" / "SDKs"
                         / layout->sdkDir,
                    base / "SDKs" / layout->sdkDir }) {
                if (std::filesystem::exists(cand)) return cand;
            }
        }
        // 4. Well-known fixed locations (Command-Line-Tools-only / standard Xcode).
        std::vector<std::filesystem::path> fixed;
        if (layout->inCommandLineTools)
            fixed.emplace_back(std::filesystem::path(
                "/Library/Developer/CommandLineTools/SDKs") / layout->sdkDir);
        fixed.emplace_back(std::filesystem::path(
            "/Applications/Xcode.app/Contents/Developer/Platforms")
            / layout->platformDir / "Developer" / "SDKs" / layout->sdkDir);
        for (auto const& cand : fixed)
            if (std::filesystem::exists(cand)) return cand;
    }
    return std::nullopt;
}

std::string sdk_settings_version(const std::filesystem::path& sdkRoot) {
    std::ifstream is(sdkRoot / "SDKSettings.json", std::ios::binary);
    if (!is) return {};
    std::string text((std::istreambuf_iterator<char>(is)), std::istreambuf_iterator<char>());
    auto key = text.find("\"Version\"");
    if (key == std::string::npos) return {};
    auto q1 = text.find('"', text.find(':', key));
    if (q1 == std::string::npos) return {};
    auto q2 = text.find('"', q1 + 1);
    if (q2 == std::string::npos) return {};
    return text.substr(q1 + 1, q2 - q1 - 1);
}

Slice sdk_has_target(const std::filesystem::path& sdkRoot, std::string_view target) {
    std::ifstream is(sdkRoot / "usr" / "lib" / "libSystem.tbd", std::ios::binary);
    if (!is) return Slice::unknown;
    std::string line;
    while (std::getline(is, line)) {
        if (!line.starts_with("targets:")) continue;
        // `targets: [ x86_64-ios-simulator, arm64-ios-simulator ]`, possibly
        // wrapped onto following lines until the closing bracket.
        std::string list = line;
        while (list.find(']') == std::string::npos && std::getline(is, line)) list += line;
        std::size_t pos = 0;
        while ((pos = list.find(target, pos)) != std::string::npos) {
            const auto end = pos + target.size();
            const bool startOk = pos == 0 || !(std::isalnum(static_cast<unsigned char>(list[pos - 1]))
                                               || list[pos - 1] == '-' || list[pos - 1] == '_');
            const bool endOk = end >= list.size() || !(std::isalnum(static_cast<unsigned char>(list[end]))
                                                       || list[end] == '-' || list[end] == '_');
            if (startOk && endOk) return Slice::carried;
            pos = end;
        }
        return Slice::absent;
    }
    return Slice::unknown;
}

std::string deployment_target(bool targetIsMacos, std::string_view manifestValue) {
    if (!targetIsMacos) return {};
    if (auto dt = mcpp::invocation::get("MACOSX_DEPLOYMENT_TARGET"))
        return *dt;
    if (!manifestValue.empty())
        return std::string(manifestValue);
    return std::string(default_deployment_target);
}

std::string deployment_target_of(std::string_view targetTriple, std::string_view manifestValue) {
    const auto target = mcpp::toolchain::triple::parse(targetTriple);
    return deployment_target(target && target->os == "macos", manifestValue);
}

} // namespace mcpp::toolchain::apple
