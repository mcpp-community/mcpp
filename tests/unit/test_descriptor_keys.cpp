// A descriptor is read through the blocks the target's row names, in order
// (design 2026-10-29 §5.1; #851): the first key with a block wins, and the
// build machine takes no part. Both readers -- the version table under `xpm`
// and the per-platform table of the `mcpp` segment -- follow the same order.


import std;
import mcpplibs.mtest;
import mcpp.manifest;
import mcpp.toolchain.platform;

using namespace mcpplibs::mtest;

namespace {

using mcpp::toolchain::platform::TargetPlatform;

constexpr std::string_view kBoth = R"(
package = {
    name = "taskflow",
    xpm = {
        linux = { ["4.1.0"] = { url = "https://example.org/linux.tar.gz" } },
        emscripten = { ["4.0.0"] = { url = "https://example.org/web.tar.gz" } },
    },
}
mcpp = {
    sources = { "src/*.cpp" },
    cxxflags = { "-DCOMMON" },
    linux = { cxxflags = { "-pthread" } },
    emscripten = { cxxflags = { "-DWEB" } },
}
)";

constexpr std::string_view kLinuxOnly = R"(
package = {
    name = "taskflow",
    xpm = { linux = { ["4.1.0"] = { url = "https://example.org/linux.tar.gz" } } },
}
mcpp = {
    sources = { "src/*.cpp" },
    cxxflags = { "-DCOMMON" },
    linux = { cxxflags = { "-pthread" } },
}
)";

std::vector<std::string> versions(std::string_view lua, std::string_view os) {
    return mcpp::manifest::list_xpkg_versions(lua, TargetPlatform::for_os(os));
}

} // namespace

UTest a_web_build_reads_its_own_block_before_linux{"DescriptorKeys/AWebBuildReadsItsOwnBlockBeforeLinux", [] {
    expect(eq(versions(kBoth, "emscripten"), (std::vector<std::string>{"4.0.0"})));
    expect(eq(versions(kBoth, "linux"), (std::vector<std::string>{"4.1.0"})));
}};

UTest a_web_build_falls_to_linux_only_by_its_rows_order_not_the_host{"DescriptorKeys/AWebBuildFallsToLinuxOnlyByItsRowsOrderNotTheHost", [] {
    expect(eq(versions(kLinuxOnly, "emscripten"), (std::vector<std::string>{"4.1.0"})));
    expect(eq(versions(kLinuxOnly, "openkal"), (std::vector<std::string>{"4.1.0"})));
}};

UTest a_bare_metal_build_reads_no_hosted_block{"DescriptorKeys/ABareMetalBuildReadsNoHostedBlock", [] {
    expect(versions(kLinuxOnly, "none").empty());
    expect(versions(kLinuxOnly, "windows").empty());
}};

UTest the_segment_table_follows_the_same_order{"DescriptorKeys/TheSegmentTableFollowsTheSameOrder", [] {
    auto web = mcpp::manifest::synthesize_from_xpkg_lua(kBoth, "taskflow", "4.0.0",
                                                        TargetPlatform::for_os("emscripten"));
    if (auto&& failed = expect(fatal(bool(web))); !failed) failed << web.error().format();
    auto const& f = web->buildConfig.cxxflags;
    expect(ne(std::ranges::find(f, "-DWEB"), f.end()));
    expect(eq(std::ranges::find(f, "-pthread"), f.end()));

    auto ok = mcpp::manifest::synthesize_from_xpkg_lua(kLinuxOnly, "taskflow", "4.1.0",
                                                       TargetPlatform::for_os("openkal"));
    if (auto&& failed = expect(fatal(bool(ok))); !failed) failed << ok.error().format();
    expect(ne(std::ranges::find(ok->buildConfig.cxxflags, "-pthread"), ok->buildConfig.cxxflags.end()));
}};

// THE PACKAGES A PAYLOAD RUNS WITH (design 2026-11-21, offline and toolchain defaults §3.5): the
// `runtime` list of a split `deps` table, else the flat list; a commented-out entry, a `build`
// list and a version's own table are not read.
UTest a_payloads_runtime_deps_are_its_declared_companions{"DescriptorKeys/RuntimeDepsAreTheDeclaredCompanions", [] {
    constexpr std::string_view split = R"(
package = {
    name = "gcc",
    xpm = {
        linux = {
            deps = {
                build = { "xim:patchelf@0.18.0" },
                runtime = {
                "xim:glibc@>=2.39", "xim:binutils@2.42.1",
                -- "xim:binutils@2.40",
                "xim:linux-headers@5.11.1",
                },
            },
            ["16.1.0"] = { url = "https://example.com/gcc.tar.gz", sha256 = "ab" },
        },
        windows = { deps = { "xim:mingw-runtime@1" }, ["16.1.0"] = { url = "x" } },
    },
}
)";
    constexpr std::string_view flat = R"(
package = {
    name = "llvm",
    xpm = { linux = { deps = { "xim:glibc@>=2.39", "xim:linux-headers@5.11.1" }, ["23.1.3"] = {} } },
}
)";
    expect(eq(mcpp::manifest::xpkg_runtime_deps(split, TargetPlatform::for_os("linux")),
              (std::vector<std::string>{"xim:glibc@>=2.39", "xim:binutils@2.42.1", "xim:linux-headers@5.11.1"})));
    expect(eq(mcpp::manifest::xpkg_runtime_deps(split, TargetPlatform::for_os("windows")),
              (std::vector<std::string>{"xim:mingw-runtime@1"})));
    expect(eq(mcpp::manifest::xpkg_runtime_deps(flat, TargetPlatform::for_os("linux")),
              (std::vector<std::string>{"xim:glibc@>=2.39", "xim:linux-headers@5.11.1"})));
    expect(mcpp::manifest::xpkg_runtime_deps(flat, TargetPlatform::for_os("macosx")).empty());
}};

// `mcpp_metadata`, beside `mcpp`: what a manifest writes as `[package.metadata]`. It is no key of the
// segment, whose vocabulary is closed, so an earlier mcpp passes over it.
UTest metadata_is_read_beside_the_segment{"DescriptorKeys/MetadataIsReadBesideTheSegment", [] {
    constexpr std::string_view text = R"(
package = { name = "z", mcpp_prebuilt = "xim:z@1" }
mcpp = { sources = { "*.c" } }
-- mcpp_metadata = { interface = { headers = { "commented.h" } } }
mcpp_metadata = {
    interface = {
        headers = { "zlib.h", 'zconf.h' },
        words   = { gzprintf = 3, ["a b"] = 1 },   -- after the format
        closed  = {},
        deep    = { { on = true }, { on = false } },
    },
}
)";
    auto z = mcpp::manifest::synthesize_from_xpkg_lua(text, "z", "1", TargetPlatform::for_os("linux"));
    if (auto&& failed = expect(fatal(bool(z))); !failed) failed << z.error().format();
    expect(z->xpkgUnknownKeys.empty());
    expect(eq(z->packageMetadataJson,
              std::string(R"({"interface":{"headers":["zlib.h","zconf.h"],"words":{"gzprintf":3,"a b":1},)"
                          R"("closed":[],"deep":[{"on":true},{"on":false}]}})")));
}};

// `xlings` and `feature-xlings` of a segment are the tables of those names in a manifest (mcpp#1135):
// a package that only an index describes states the tools its build program runs.
UTest a_segment_states_the_tools_of_its_build{"DescriptorKeys/ASegmentStatesTheToolsOfItsBuild", [] {
    const auto parsed = [](std::string_view tables) {
        return mcpp::manifest::synthesize_from_xpkg_lua(
            std::format("package = {{ name = \"spirv-tools\" }}\nmcpp = {{ sources = {{ \"*.cpp\" }}, "
                        "features = {{ tables = {{}} }}, {} }}\n", tables),
            "spirv-tools", "1", TargetPlatform::for_os("linux"));
    };
    auto m = parsed(R"(xlings = { dependencies = { ["xim:python"] = "3.13", cmake = { version = "3.31", when = "build" } } },
        ["feature-xlings"] = { tables = { ["xim:ninja"] = { version = ">=1.12", provision = "on-request" } } })");
    if (auto&& failed = expect(fatal(bool(m))); !failed) failed << m.error().format();
    expect(m->xpkgUnknownKeys.empty());
    expect(m->schemaWarnings.empty());
    expect(eq(m->xlings.deps, (std::vector<std::string>{"cmake@3.31", "xim:python@3.13"})));
    expect(eq(m->xlings.workspace.at("python"), "xim:3.13"));
    expect(eq(m->xlings.when_of("cmake@3.31"), mcpp::manifest::ToolWhen::Build));
    expect(fatal(m->xlings.featureDeps.contains("tables")));
    expect(eq(m->xlings.featureDeps.at("tables"), (std::vector<std::string>{"xim:ninja@>=1.12"})));
    expect(m->xlings.onRequest.contains("xim:ninja@>=1.12"));

    // The earlier name of the table, and a platform's own version.
    m = parsed(R"(xlings = { workspace = { python = { linux = "3.13", macosx = "3.13", windows = "3.13" } } })");
    if (auto&& failed = expect(fatal(bool(m))); !failed) failed << m.error().format();
    expect(eq(m->xlings.deps, (std::vector<std::string>{"python@3.13"})));

    for (auto const& [tables, why] : {
             std::pair{R"(xlings = { overrides = { python = "/usr" } })", "does not take 'overrides'"},
             {R"(xlings = { dependencies = { python = "1" }, workspace = { cmake = "2" } })", "one table under two names"},
             {R"(xlings = "python")", "must be a table"},
             {R"(xlings = { dependencies = { python = { plan9 = "1" } } })", "unknown platform key 'plan9'"}}) {
        const auto refused = parsed(tables);
        expect(fatal(!refused)) << tables;
        expect(ne(refused.error().message.find(why), std::string::npos)) << refused.error().message;
    }
}};
