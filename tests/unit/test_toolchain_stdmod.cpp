
import std;
import mcpplibs.mtest;
import mcpp.toolchain.clang;
import mcpp.toolchain.gcc;
import mcpp.toolchain.model;
import mcpp.toolchain.probe;
import mcpp.toolchain.stdmod;
import mcpplibs.os.platform;

using namespace mcpplibs::mtest;

using namespace mcpp::toolchain;

namespace {

Toolchain gcc_toolchain() {
    Toolchain tc;
    tc.compiler = CompilerId::GCC;
    tc.version = "16.1.0";
    tc.binaryPath = "g++";
    tc.targetTriple = "x86_64-linux-gnu";
    tc.stdlibId = "libstdc++";
    tc.stdlibVersion = "16.1.0";
    tc.stdModuleSource = "bits/std.cc";
    return tc;
}

Toolchain clang_toolchain() {
    Toolchain tc;
    tc.compiler = CompilerId::Clang;
    tc.version = "20.1.7";
    tc.binaryPath = "clang++";
    tc.targetTriple = "x86_64-linux-gnu";
    tc.stdlibId = "libc++";
    tc.stdlibVersion = "20.1.7";
    tc.stdModuleSource = "std.cppm";
    tc.stdCompatSource = "std.compat.cppm";
    return tc;
}

}  // namespace

UTest gcc_std_module_command_uses_requested_standard{"ToolchainStdmod/GccStdModuleCommandUsesRequestedStandard", [] {
    auto cmd = gcc::std_module_build_command(
        gcc_toolchain(), "cache", "", "-std=c++26");

    expect(ne(cmd.find("-std=c++26"), std::string::npos)) << cmd;
    expect(eq(cmd.find("-std=c++23"), std::string::npos)) << cmd;
}};

UTest clang_std_module_commands_use_requested_standard{"ToolchainStdmod/ClangStdModuleCommandsUseRequestedStandard", [] {
    auto cmds = clang::std_module_build_commands(
        clang_toolchain(), "cache", "cache/pcm.cache/std.pcm", "", "-std=c++26");

    expect(fatal(eq(cmds.size(), 2u)));
    for (auto const& cmd : cmds) {
        expect(ne(cmd.find("-std=c++26"), std::string::npos)) << cmd;
        expect(eq(cmd.find("-std=c++23"), std::string::npos)) << cmd;
    }
}};

UTest clang_std_compat_commands_use_requested_standard{"ToolchainStdmod/ClangStdCompatCommandsUseRequestedStandard", [] {
    auto cmds = clang::std_compat_build_commands(
        clang_toolchain(),
        "cache",
        "cache/pcm.cache/std.compat.pcm",
        "cache/pcm.cache/std.pcm",
        "",
        "-std=c++26");

    expect(fatal(eq(cmds.size(), 2u)));
    for (auto const& cmd : cmds) {
        expect(ne(cmd.find("-std=c++26"), std::string::npos)) << cmd;
        expect(eq(cmd.find("-std=c++23"), std::string::npos)) << cmd;
    }
}};

UTest msvc_compat_source_is_parsed_as_a_module_but_its_bmi_is_not{"ToolchainStdmod/MsvcCompatSourceIsParsedAsAModuleButItsBmiIsNot", [] {
    auto tc = clang_toolchain();
    tc.stdModuleSource = "std.ixx";
    tc.stdCompatSource = "std.compat.ixx";
    auto cmds = clang::std_compat_build_commands(
        tc, "cache", "cache/pcm.cache/std.compat.pcm",
        "cache/pcm.cache/std.pcm", "", "-std=c++23", "-fms-runtime-lib=dll");
    expect(fatal(eq(cmds.size(), 2u)));
    expect(ne(cmds[0].find("-x c++-module"), std::string::npos));
    expect(eq(cmds[1].find("-x c++-module"), std::string::npos));
    for (auto const& cmd : cmds) {
        expect(ne(cmd.find("-fmodule-file=std="), std::string::npos));
        expect(ne(cmd.find("-fms-runtime-lib=dll"), std::string::npos));
    }
    tc.stdCompatSource = "std.compat.cppm";
    cmds = clang::std_compat_build_commands(
        tc, "cache", "cache/pcm.cache/std.compat.pcm",
        "cache/pcm.cache/std.pcm", "", "-std=c++23");
    expect(eq(cmds[0].find("-x c++-module"), std::string::npos));
}};

// THE PRECOMPILE HAS TO KNOW WHICH MACHINE, AND ONLY ONE OF TWO SOURCES EVER
// CARRIES IT.
//
// `stdModuleTargetFlags` reached only the CODEGEN command, on the reading that
// the first step needs headers and the second needs the machine. The first step
// needs both: a `--precompile` that does not say which target resolves the
// standard library's own `#include <__config>` against the BUILDING machine,
// and the error names a header rather than the missing flag.
//
// It was invisible while exactly two kinds of toolchain existed. A payload
// whose compiler IS its target needs no flag, and a PACKAGE-provided module
// carries the target inside `stdModuleFlags`. A payload whose compiler serves
// SEVERAL targets is a third kind and has neither -- one NDK clang++ compiles
// for both Android ABIs and is told which by `--target` alone.
UTest the_precompile_carries_the_machine_when_only_target_flags_have_it{"ToolchainStdmod/ThePrecompileCarriesTheMachineWhenOnlyTargetFlagsHaveIt", [] {
    auto tc = clang_toolchain();
    tc.targetTriple = "aarch64-linux-android";
    // What prepare_build sets for such a row: the machine, and nothing about
    // include paths, because the SDK's own driver finds those.
    tc.stdModuleTargetFlags =
        " --target=aarch64-unknown-linux-android21 -D__BIONIC_CTYPE_INLINE=";
    expect(fatal(tc.stdModuleFlags.empty()));

    auto cmds = clang::std_module_build_commands(
        tc, "cache", "cache/pcm.cache/std.pcm", "", "-std=c++23");
    expect(fatal(eq(cmds.size(), 2u)));

    // BOTH commands, not just the second. The precompile is the one that was
    // missing it and the one whose failure names a header.
    for (auto const& cmd : cmds) {
        expect(ne(cmd.find("--target=aarch64-unknown-linux-android21"), std::string::npos)) << cmd;
    }
    // And the bionic workaround reaches the step that parses the headers.
    expect(ne(cmds[0].find("-D__BIONIC_CTYPE_INLINE="), std::string::npos))
        << cmds[0];
}};

// AND IT IS NOT ADDED TWICE. `stdModuleFlags` is a SUPERSET of
// `stdModuleTargetFlags` when it is set at all -- its producer builds the
// machine part first and appends the include part -- so a precompile that
// concatenated both would put `--target=` on the command line twice. Taking
// the superset in preference is what keeps that from happening.
UTest a_package_provided_module_still_states_the_machine_exactly_once{"ToolchainStdmod/APackageProvidedModuleStillStatesTheMachineExactlyOnce", [] {
    auto tc = clang_toolchain();
    tc.targetTriple = "aarch64-macos";
    tc.stdModuleTargetFlags = " --target=arm64-apple-macos14.0";
    tc.stdModuleFlags =
        " --target=arm64-apple-macos14.0 -nostdinc++ -isystem /pkg/include";

    auto cmds = clang::std_module_build_commands(
        tc, "cache", "cache/pcm.cache/std.pcm", "", "-std=c++23");
    expect(fatal(eq(cmds.size(), 2u)));

    const auto count = [](std::string_view hay, std::string_view needle) {
        std::size_t n = 0, at = 0;
        while ((at = hay.find(needle, at)) != std::string_view::npos) {
            ++n; at += needle.size();
        }
        return n;
    };
    if (auto&& failed = expect(eq(count(cmds[0], "--target="), 1u)); !failed) failed << cmds[0];
    // The package's include path reaches the step that needs it, and only it.
    expect(ne(cmds[0].find("-isystem /pkg/include"), std::string::npos))
        << cmds[0];
    if (auto&& failed = expect(eq(cmds[1].find("-isystem /pkg/include"), std::string::npos)); !failed) failed << cmds[1];
}};

namespace {

struct ManifestTmp {
    std::filesystem::path path;
    ManifestTmp() {
        path = std::filesystem::temp_directory_path()
             / std::format("mcpp_stdmod_manifest_{}", std::random_device{}());
        std::filesystem::create_directories(path);
    }
    ~ManifestTmp() { std::error_code ec; std::filesystem::remove_all(path, ec); }
};

void write_file(const std::filesystem::path& p, std::string_view body) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << body;
}

// libstdc++'s manifest as Arm's GCC for aarch64-w64-mingw32 installs it
// (2026.12.19): beside the libraries, its sources relative to it.
constexpr std::string_view kLibstdcxxManifest = R"({
  "version": 1,
  "revision": 1,
  "modules": [
    { "logical-name": "std", "source-path": "include/c++/bits/std.cc", "is-std-library": true },
    { "logical-name": "std.compat", "source-path": "include/c++/bits/std.compat.cc", "is-std-library": true }
  ]
})";

}  // namespace

UTest a_module_manifest_names_its_sources_from_its_directory{"ToolchainStdmod/AModuleManifestNamesItsSourcesFromItsDirectory", [] {
    ManifestTmp t;
    const auto lib = t.path / "lib" / "gcc" / "aarch64-w64-mingw32" / "17.0.0";
    write_file(lib / "libstdc++.modules.json", kLibstdcxxManifest);
    write_file(lib / "include" / "c++" / "bits" / "std.cc", "export module std;\n");
    write_file(lib / "include" / "c++" / "bits" / "std.compat.cc", "export module std.compat;\n");

    const auto manifest = lib / "libstdc++.modules.json";
    auto std_ = mcpp::toolchain::manifest_module_source(manifest, "std");
    expect(fatal(std_.has_value()));
    expect(eq(std_->generic_string(), (lib / "include" / "c++" / "bits" / "std.cc").lexically_normal().generic_string()));
    auto compat = mcpp::toolchain::manifest_module_source(manifest, "std.compat");
    expect(fatal(compat.has_value()));
    expect(eq(compat->filename().string(), std::string{"std.compat.cc"}));
    // A name the manifest does not hold, a source not there, a manifest not there: no answer.
    expect(!mcpp::toolchain::manifest_module_source(manifest, "std.extra").has_value());
    std::filesystem::remove(lib / "include" / "c++" / "bits" / "std.cc");
    expect(!mcpp::toolchain::manifest_module_source(manifest, "std").has_value());
    expect(!mcpp::toolchain::manifest_module_source(t.path / "none.json", "std").has_value());
}};

UTest gcc_asks_its_librarys_manifest_where_no_layout_holds{"ToolchainStdmod/GccAsksItsLibrarysManifestWhereNoLayoutHolds", [] {
    if constexpr (mcpplibs::os::is_windows) skip("the stand-in driver is a shell script");
    ManifestTmp t;
    // Arm's layout: no include/c++ under the prefix, no <triple>/include/c++;
    // the headers and std.cc under lib/gcc/<triple>/<version>/include/c++/.
    const auto lib = t.path / "lib" / "gcc" / "aarch64-w64-mingw32" / "17.0.0";
    write_file(lib / "libstdc++.modules.json", kLibstdcxxManifest);
    write_file(lib / "include" / "c++" / "bits" / "std.cc", "export module std;\n");
    const auto driver = t.path / "bin" / "aarch64-w64-mingw32-g++";
    // The driver places the manifest as GCC does, through its own bin/..; any
    // other name it echoes back, as GCC does for a file it cannot place.
    write_file(driver, std::format(
        "#!/bin/sh\ncase \"$1\" in\n"
        "  -print-file-name=libstdc++.modules.json) echo '{}' ;;\n"
        "  -print-file-name=*) echo \"${{1#-print-file-name=}}\" ;;\n"
        "esac\n",
        (t.path / "bin" / ".." / "lib" / "gcc" / "aarch64-w64-mingw32" / "17.0.0" / "libstdc++.modules.json").string()));
    std::filesystem::permissions(driver, std::filesystem::perms::owner_all, std::filesystem::perm_options::add);

    auto p = mcpp::toolchain::gcc::find_std_module_source(driver, "17.0.0");
    expect(fatal(p.has_value()));
    expect(eq(p->generic_string(), (lib / "include" / "c++" / "bits" / "std.cc").lexically_normal().generic_string()));
}};

// mcpp#1115 W3: a precompile's diagnostics are on the compiler's standard error, and the note that
// names a known cause is decided from them: both streams are read, on every path that precompiles
// the std module (a build program's as the project's).
UTest a_known_cause_is_named_after_the_diagnostics{"ToolchainStdmod/AKnownCauseIsNamedAfterTheDiagnostics", [] {
    expect(mcpp::toolchain::precompile_failure_note("error: something else", "clang++ std.cppm").empty());
    const auto ascii = mcpp::toolchain::precompile_failure_note(
        "error: malformed string in INCLUDE-TRANSLATE", "g++ -I/tmp/\xe5\xae\xb6/include std.cc");
    expect(ascii.find("outside ASCII") != std::string::npos) << ascii;
}};

// mcpp#1027 (UP-18): Visual Studio's std.ixx for ARM64 is precompiled with the UCRT's <malloc.h> in the global module
// fragment, by a header ahead of the UCRT's; every other std module is given what it was.
UTest visual_studios_std_module_for_arm64_has_malloc_h_first{"ToolchainStdmod/VisualStudiosStdModuleForArm64HasMallocHFirst", [] {
    const std::filesystem::path cache = "/cache/std/key";
    auto tc = clang_toolchain();
    for (auto const& [triple, source, has] : std::initializer_list<std::tuple<std::string_view, std::string_view, bool>>{
             {"aarch64-pc-windows-msvc", "/vs/modules/std.ixx", true}, {"x86_64-pc-windows-msvc", "/vs/modules/std.ixx", false},
             {"aarch64-linux-gnu", "/llvm/share/libc++/v1/std.cppm", false}, {"aarch64-pc-windows-msvc", "/pkg/std.cppm", false}}) {
        tc.targetTriple = triple;
        tc.stdModuleSource = source;
        const auto files = clang::std_module_files(tc, cache);
        const auto commands = clang::std_module_build_commands(tc, cache, cache / "pcm.cache" / "std.pcm", "", "-std=c++23");
        expect(eq(files.size(), has ? 1u : 0u)) << triple << " " << source;
        expect(eq(commands[0].contains("ahead") && commands[0].contains(" -isystem "), has)) << commands[0];
        expect(!commands[1].contains("ahead")) << commands[1];
        if (has) expect(files[0].first == cache / "ahead" / "assert.h" && files[0].second.starts_with("#include <malloc.h>\n"));
    }
}};

// Clang is one binary for every target, so the library its build has is the target's and not the machine's: on Windows
// a build for openkal was held to have the STL, and took no prebuilt package over libc++ (2026-12-26).
UTest the_library_of_clang_is_its_targets{"ToolchainStdmod/TheLibraryOfClangIsItsTargets", [] {
    auto tc = clang_toolchain();
    for (auto const& [triple, library] : std::initializer_list<std::pair<std::string_view, std::string_view>>{
             {"x86_64-windows-msvc", "msvc-stl"}, {"x86_64-pc-windows-msvc", "msvc-stl"}, {"x86_64-openkal", "libc++"},
             {"x86_64-linux-gnu", "libc++"}, {"aarch64-macos", "libc++"}}) {
        tc.targetTriple = triple;
        expect(eq(clang::stdlib_of(tc), library)) << triple;
    }
}};
