
import std;
import mcpplibs.mtest;
import mcpplibs.os.platform;
import mcpp.provider;
import mcpp.provider.xlings;
import mcpp.invocation;
import mcpp.effects;
import mcpp.home.files;
import mcpp.manifest;   // make_xlings_entry

using namespace mcpplibs::mtest;

namespace {

std::filesystem::path make_tempdir(std::string_view name) {
    auto base = std::filesystem::temp_directory_path()
              / std::format("{}-{}", name, std::chrono::steady_clock::now().time_since_epoch().count());
    std::filesystem::create_directories(base);
    return base;
}

}  // namespace

// ─── find_usable_nasm / find_sandbox_nasm (issue #232) ────────────────
//
// #232: nasm used to go through a bespoke `ensure_nasm` that could trigger
// a side-effecting install of its own. The fix splits this into a pure,
// side-effect-free PATH+sandbox probe (`find_usable_nasm` /
// `find_sandbox_nasm`, tested here) and a SEPARATE synchronous
// provisioning step in mcpp.build.prepare that goes through the same
// `Fetcher::resolve_xpkg_path` gate the compiler toolchain uses (that step
// needs `mcpp.config`/`mcpp.fetcher`, which this LEAF module — mcpp.xlings
// — cannot import, so it isn't unit-testable from here without network;
// see tests/e2e/105_asm_sources_nasm.sh for the end-to-end coverage).

#if !defined(_WIN32)

namespace {

// A fake `nasm` shell script reporting a fixed `-v` version string, laid
// out at <dir>/nasm so it can be resolved either via PATH `which()` or via
// the sandbox layout (<sandboxRoot>/<version>/nasm or .../<version>/bin/nasm).
std::filesystem::path make_fake_nasm(const std::filesystem::path& dir,
                                     std::string_view versionLine) {
    std::filesystem::create_directories(dir);
    auto nasm = dir / "nasm";
    std::ofstream os(nasm);
    // `#!/bin/sh` (a single exec) rather than `#!/usr/bin/env bash` (an
    // extra `env` -> `bash` hop) — one less fork/exec generation for the
    // nested `mcpp test` -> test-binary -> capture_exec chain to cross.
    os << "#!/bin/sh\n"
       << "if [ \"$1\" = \"-v\" ]; then\n"
       << "  echo \"" << versionLine << "\"\n"
       << "  exit 0\n"
       << "fi\n"
       << "exit 1\n";
    os.close();
    std::filesystem::permissions(
        nasm,
        std::filesystem::perms::owner_exec
        | std::filesystem::perms::owner_read
        | std::filesystem::perms::owner_write);
    return nasm;
}

// The current PATH, minus any directory that already has a real `nasm` on
// it. `find_usable_nasm`'s version check shells out (`env`/`bash` must
// still be resolvable), so tests must NOT collapse PATH down to a single
// directory — only remove the entries that would shadow the fake binary
// under test.
std::string path_without_real_nasm() {
    auto path = mcpp::invocation::get("PATH").value_or("");
    std::vector<std::string> kept;
    std::size_t start = 0;
    while (start <= path.size()) {
        auto end = path.find(':', start);
        auto dir = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!dir.empty() && !std::filesystem::exists(std::filesystem::path(dir) / "nasm")) {
            kept.push_back(dir);
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    std::string out;
    for (auto& d : kept) {
        if (!out.empty()) out += ':';
        out += d;
    }
    return out;
}

}  // namespace

UTest finds_on_path_when_version_is_adequate{"FindUsableNasm/FindsOnPathWhenVersionIsAdequate", [] {
    auto pathDir = make_tempdir("mcpp-nasm-path");
    auto expected = make_fake_nasm(pathDir, "NASM version 2.16.03 compiled on Jan  1 2026");

    // Prepend (not replace) PATH: the fake binary must shadow any real
    // system nasm ahead of it, but `env`/`bash` must stay resolvable for
    // the fake script's own shebang + the version-check subprocess.
    auto base = path_without_real_nasm();
    mcpp::invocation::ScopedEnv path("PATH", pathDir.string() + ":" + base);

    auto home = make_tempdir("mcpp-nasm-home");  // no sandbox nasm present
    mcpp::provider::xlings::Env env{.home = home};

    auto found = mcpp::provider::xlings::find_usable_nasm(env);
    expect(fatal(found.has_value()));
    expect(eq(*found, expected));

    std::filesystem::remove_all(pathDir);
    std::filesystem::remove_all(home);
}};

UTest rejects_path_nasm_below_min_version_and_finds_no_sandbox_fallback{"FindUsableNasm/RejectsPathNasmBelowMinVersionAndFindsNoSandboxFallback", [] {
    auto pathDir = make_tempdir("mcpp-nasm-path-old");
    make_fake_nasm(pathDir, "NASM version 2.10.00 compiled on Jan  1 2020");

    auto base = path_without_real_nasm();
    mcpp::invocation::ScopedEnv path("PATH", pathDir.string() + ":" + base);

    auto home = make_tempdir("mcpp-nasm-home-empty");  // no sandbox nasm
    mcpp::provider::xlings::Env env{.home = home};

    expect(!(mcpp::provider::xlings::find_usable_nasm(env).has_value()));

    std::filesystem::remove_all(pathDir);
    std::filesystem::remove_all(home);
}};

UTest falls_back_to_sandbox_when_path_has_no_nasm{"FindUsableNasm/FallsBackToSandboxWhenPathHasNoNasm", [] {
    // PATH has the usual system directories (so the sandbox script's own
    // shebang still resolves) but none of them contain a real `nasm`.
    mcpp::invocation::ScopedEnv path("PATH", path_without_real_nasm());

    auto home = make_tempdir("mcpp-nasm-home-sandbox");
    auto sandboxDir = home / "data" / "xpkgs" / "xim-x-nasm" / "3.02";
    auto expected = make_fake_nasm(sandboxDir, "NASM version 3.02 compiled on Jan  1 2026");

    mcpp::provider::xlings::Env env{.home = home};

    auto found = mcpp::provider::xlings::find_usable_nasm(env);
    expect(fatal(found.has_value()));
    expect(eq(*found, expected));

    std::filesystem::remove_all(home);
}};

UTest finds_under_versioned_bin_subdir{"FindSandboxNasm/FindsUnderVersionedBinSubdir", [] {
    auto home = make_tempdir("mcpp-nasm-home-bin-subdir");
    auto sandboxDir = home / "data" / "xpkgs" / "xim-x-nasm" / "3.02" / "bin";
    auto expected = make_fake_nasm(sandboxDir, "NASM version 3.02 compiled on Jan  1 2026");

    mcpp::provider::xlings::Env env{.home = home};

    auto found = mcpp::provider::xlings::find_sandbox_nasm(env);
    expect(fatal(found.has_value()));
    expect(eq(*found, expected));

    std::filesystem::remove_all(home);
}};

UTest rejects_installed_nasm_below_min_version{"FindSandboxNasm/RejectsInstalledNasmBelowMinVersion", [] {
    auto home = make_tempdir("mcpp-nasm-home-old-sandboxed");
    auto sandboxDir = home / "data" / "xpkgs" / "xim-x-nasm" / "2.10";
    make_fake_nasm(sandboxDir, "NASM version 2.10.00 compiled on Jan  1 2020");

    mcpp::provider::xlings::Env env{.home = home};

    expect(!(mcpp::provider::xlings::find_sandbox_nasm(env).has_value()));

    std::filesystem::remove_all(home);
}};

UTest no_sandbox_directory_yields_nullopt{"FindSandboxNasm/NoSandboxDirectoryYieldsNullopt", [] {
    auto home = make_tempdir("mcpp-nasm-home-absent");
    mcpp::provider::xlings::Env env{.home = home};

    expect(!(mcpp::provider::xlings::find_sandbox_nasm(env).has_value()));

    std::filesystem::remove_all(home);
}};

#endif  // !defined(_WIN32)

UTest requires_default_mcpplibs_index{"XlingsIndexFreshness/RequiresDefaultMcpplibsIndex", [] {
    auto home = make_tempdir("mcpp-xlings-index-freshness");
    std::filesystem::create_directories(home / "data" / "xim-pkgindex" / "pkgs");

    mcpp::provider::xlings::Env env{.home = home};

    expect(!mcpp::provider::xlings::is_index_fresh(env, 3600));

    std::filesystem::remove_all(home);
}};

UTest accepts_fresh_default_mcpplibs_index{"XlingsIndexFreshness/AcceptsFreshDefaultMcpplibsIndex", [] {
    auto home = make_tempdir("mcpp-xlings-index-freshness");
    std::filesystem::create_directories(home / "data" / "mcpplibs" / "pkgs");
    std::ofstream(home / "data" / "mcpplibs" / ".mcpp-index-updated") << "ok\n";

    mcpp::provider::xlings::Env env{.home = home};

    expect(mcpp::provider::xlings::is_index_fresh(env, 3600));

    std::filesystem::remove_all(home);
}};

UTest requires_refresh_marker_for_default_mcpplibs_index{"XlingsIndexFreshness/RequiresRefreshMarkerForDefaultMcpplibsIndex", [] {
    auto home = make_tempdir("mcpp-xlings-index-freshness");
    std::filesystem::create_directories(home / "data" / "mcpplibs" / "pkgs");

    mcpp::provider::xlings::Env env{.home = home};

    expect(!mcpp::provider::xlings::is_index_fresh(env, 3600));

    std::filesystem::remove_all(home);
}};

UTest rejects_stale_refresh_marker{"XlingsIndexFreshness/RejectsStaleRefreshMarker", [] {
    auto home = make_tempdir("mcpp-xlings-index-freshness");
    std::filesystem::create_directories(home / "data" / "mcpplibs" / "pkgs");
    auto marker = home / "data" / "mcpplibs" / ".mcpp-index-updated";
    std::ofstream(marker) << "ok\n";
    std::filesystem::last_write_time(
        marker, std::filesystem::file_time_type::clock::now() - std::chrono::seconds(7200));

    mcpp::provider::xlings::Env env{.home = home};

    expect(!mcpp::provider::xlings::is_index_fresh(env, 3600));

    std::filesystem::remove_all(home);
}};

UTest requires_official_xim_index_even_when_default_index_is_fresh{"XlingsIndexFreshness/RequiresOfficialXimIndexEvenWhenDefaultIndexIsFresh", [] {
    auto home = make_tempdir("mcpp-xlings-index-freshness");
    std::filesystem::create_directories(home / "data" / "mcpplibs" / "pkgs");
    std::ofstream(home / "data" / "mcpplibs" / ".mcpp-index-updated") << "ok\n";

    mcpp::provider::xlings::Env env{.home = home};

    expect(!mcpp::provider::xlings::is_official_index_fresh(env, 3600));

    std::filesystem::remove_all(home);
}};

UTest accepts_fresh_official_xim_index{"XlingsIndexFreshness/AcceptsFreshOfficialXimIndex", [] {
    auto home = make_tempdir("mcpp-xlings-index-freshness");
    std::filesystem::create_directories(home / "data" / "xim-pkgindex" / "pkgs");
    std::ofstream(home / "data" / "xim-pkgindex" / ".mcpp-index-updated") << "ok\n";

    mcpp::provider::xlings::Env env{.home = home};

    expect(mcpp::provider::xlings::is_official_index_fresh(env, 3600));

    std::filesystem::remove_all(home);
}};

UTest requires_official_package_file_even_when_official_index_is_fresh{"XlingsIndexFreshness/RequiresOfficialPackageFileEvenWhenOfficialIndexIsFresh", [] {
    auto home = make_tempdir("mcpp-xlings-index-freshness");
    std::filesystem::create_directories(home / "data" / "xim-pkgindex" / "pkgs");
    std::ofstream(home / "data" / "xim-pkgindex" / ".mcpp-index-updated") << "ok\n";

    mcpp::provider::xlings::Env env{.home = home};

    expect(!mcpp::provider::xlings::is_official_package_index_fresh(env, "musl-gcc", 3600));

    std::filesystem::remove_all(home);
}};

UTest accepts_fresh_official_package_file{"XlingsIndexFreshness/AcceptsFreshOfficialPackageFile", [] {
    auto home = make_tempdir("mcpp-xlings-index-freshness");
    std::filesystem::create_directories(home / "data" / "xim-pkgindex" / "pkgs" / "m");
    std::ofstream(home / "data" / "xim-pkgindex" / ".mcpp-index-updated") << "ok\n";
    std::ofstream(home / "data" / "xim-pkgindex" / "pkgs" / "m" / "musl-gcc.lua") << "package = {}\n";

    mcpp::provider::xlings::Env env{.home = home};

    expect(mcpp::provider::xlings::is_official_package_index_fresh(env, "musl-gcc", 3600));

    std::filesystem::remove_all(home);
}};

UTest rejects_official_package_cache_with_foreign_path{"XlingsIndexFreshness/RejectsOfficialPackageCacheWithForeignPath", [] {
    auto home = make_tempdir("mcpp-xlings-index-freshness");
    auto pkg = home / "data" / "xim-pkgindex" / "pkgs" / "m" / "musl-gcc.lua";
    std::filesystem::create_directories(pkg.parent_path());
    std::ofstream(home / "data" / "xim-pkgindex" / ".mcpp-index-updated") << "ok\n";
    std::ofstream(pkg) << "package = {}\n";
    std::ofstream(home / "data" / "xim-pkgindex" / ".xlings-index-cache.json")
        << R"({"entries":{"musl-gcc":{"path":"/tmp/foreign/xim-pkgindex/pkgs/m/musl-gcc.lua"}}})";

    mcpp::provider::xlings::Env env{.home = home};

    expect(!mcpp::provider::xlings::is_official_package_index_fresh(env, "musl-gcc", 3600));

    std::filesystem::remove_all(home);
}};

UTest accepts_official_package_cache_with_current_path{"XlingsIndexFreshness/AcceptsOfficialPackageCacheWithCurrentPath", [] {
    auto home = make_tempdir("mcpp-xlings-index-freshness");
    auto pkg = home / "data" / "xim-pkgindex" / "pkgs" / "m" / "musl-gcc.lua";
    std::filesystem::create_directories(pkg.parent_path());
    std::ofstream(home / "data" / "xim-pkgindex" / ".mcpp-index-updated") << "ok\n";
    std::ofstream(pkg) << "package = {}\n";
    std::ofstream(home / "data" / "xim-pkgindex" / ".xlings-index-cache.json")
        << std::format(R"({{"entries":{{"musl-gcc":{{"path":"{}"}}}}}})", pkg.string());

    mcpp::provider::xlings::Env env{.home = home};

    expect(mcpp::provider::xlings::is_official_package_index_fresh(env, "musl-gcc", 3600));

    std::filesystem::remove_all(home);
}};

// ─── Sibling/home payload discovery (issue #120) ─────────────────────
//
// A delegating index package (e.g. xim:linux-headers forwarding to
// scode:linux-headers) leaves a metadata-only husk dir under its own
// prefix (.xim-installed + .xpkg.lua, no payload). Discovery must not
// stop at the husk: the real payload lives under another prefix.

namespace {

void touch(const std::filesystem::path& p, std::string_view content = "x") {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p) << content;
}

}  // namespace

UTest metadata_only_husk_is_not_content{"XlingsSiblingPackage/MetadataOnlyHuskIsNotContent", [] {
    auto tmp = make_tempdir("mcpp-husk");
    auto xpkgs = tmp / "xpkgs";
    auto gccBin = xpkgs / "xim-x-gcc" / "16.1.0" / "bin" / "g++";
    touch(gccBin);

    // Only a husk exists: .xim-installed + .xpkg.lua, no payload.
    auto husk = xpkgs / "xim-x-linux-headers" / "5.11.1";
    touch(husk / ".xim-installed");
    touch(husk / ".xpkg.lua", "package = {}");

    // Isolate from the host's ~/.xlings fallback.
    std::optional<std::filesystem::path> found;
    {
        mcpp::invocation::ScopedEnv home("HOME", tmp.string());
        found = mcpp::provider::xlings::paths::find_sibling_package(gccBin, "linux-headers");
    }

    expect(!found.has_value());

    std::filesystem::remove_all(tmp);
}};

// mcpp#1120: the store above a compiler, found by a walk that ends at the root, which is its own
// parent. A compiler outside every store is answered by nothing: in an ok image the walk ended where a
// name equalled its `root_path`, which never held beneath `D:/`, and the plan spun.
UTest the_store_above_a_compiler_ends_at_the_root{"XlingsStore/TheStoreAboveACompilerEndsAtTheRoot", [] {
    namespace xp = mcpp::provider::xlings::paths;
    const std::filesystem::path in = "/h/.xlings/data/xpkgs/xim-x-gcc/16.2.0/bin/g++";
    expect(eq(xp::xpkgs_from_compiler(in).value_or("-").generic_string(), std::string("/h/.xlings/data/xpkgs")));
    expect(!xp::xpkgs_from_compiler("/opt/gcc/bin/g++").has_value());
    expect(!xp::xpkgs_from_compiler("gcc/bin/g++").has_value());
    expect(!xp::xpkgs_from_compiler("D:/a/_temp/msys64/ucrt64/bin/g++.exe").has_value());
}};

UTest skips_husk_and_finds_payload_under_other_prefix{"XlingsSiblingPackage/SkipsHuskAndFindsPayloadUnderOtherPrefix", [] {
    auto tmp = make_tempdir("mcpp-husk");
    auto xpkgs = tmp / "xpkgs";
    auto gccBin = xpkgs / "xim-x-gcc" / "16.1.0" / "bin" / "g++";
    touch(gccBin);

    auto husk = xpkgs / "xim-x-linux-headers" / "5.11.1";
    touch(husk / ".xim-installed");
    touch(husk / ".xpkg.lua", "package = {}");

    auto real = xpkgs / "scode-x-linux-headers" / "5.11.1";
    touch(real / "include" / "linux" / "limits.h");

    auto found = mcpp::provider::xlings::paths::find_sibling_package(gccBin, "linux-headers");
    expect(fatal(found.has_value()));
    expect(eq(*found, real));

    std::filesystem::remove_all(tmp);
}};

UTest required_rel_path_rejects_contentful_but_wrong_candidate{"XlingsSiblingPackage/RequiredRelPathRejectsContentfulButWrongCandidate", [] {
    auto tmp = make_tempdir("mcpp-husk");
    auto xpkgs = tmp / "xpkgs";
    auto gccBin = xpkgs / "xim-x-gcc" / "16.1.0" / "bin" / "g++";
    touch(gccBin);

    // Contentful but missing the payload that matters.
    auto stray = xpkgs / "xim-x-linux-headers" / "5.11.1";
    touch(stray / "README.md");

    auto real = xpkgs / "scode-x-linux-headers" / "5.11.1";
    touch(real / "include" / "linux" / "limits.h");

    auto found = mcpp::provider::xlings::paths::find_sibling_package(
        gccBin, "linux-headers", "include/linux/limits.h");
    expect(fatal(found.has_value()));
    expect(eq(*found, real));

    std::filesystem::remove_all(tmp);
}};

// THE COMPANION IS THE VERSION THE PAYLOAD DECLARES (design 2026-11-21, offline and toolchain
// defaults §3.5): with several in the store, the one the compiler's descriptor lists in its
// runtime deps, whatever order the directory walk returns them in; without a declaration, the
// newest; a declared version the store does not hold answers none.
UTest a_companion_is_the_declared_version{"XlingsSiblingPackage/ACompanionIsTheDeclaredVersion", [] {
    auto tmp = make_tempdir("mcpp-companion");
    auto xpkgs = tmp / "data" / "xpkgs";
    auto gccBin = xpkgs / "xim-x-gcc" / "16.1.0" / "bin" / "g++";
    touch(gccBin);
    for (auto v : {"2.40", "2.42", "2.42.1", "2.47"}) touch(xpkgs / "xim-x-binutils" / v / "bin" / "as");
    auto descriptor = [&](std::string_view dep) {
        touch(tmp / "data" / "xim-pkgindex" / "pkgs" / "g" / "gcc.lua", std::format(R"(
package = {{
    name = "gcc",
    xpm = {{
        linux = {{ deps = {{ runtime = {{ "xim:glibc@>=2.39", "{}" }} }}, ["16.1.0"] = {{}} }},
        macosx = {{ deps = {{ "{}" }}, ["16.1.0"] = {{}} }},
        windows = {{ deps = {{ "{}" }}, ["16.1.0"] = {{}} }},
    }},
}}
)", dep, dep, dep));
    };
    namespace xp = mcpp::provider::xlings::paths;
    descriptor("xim:binutils@2.42");
    expect(eq(xp::find_sibling_binary(gccBin, "binutils", "bin/as").value_or(""),
              xpkgs / "xim-x-binutils" / "2.42" / "bin" / "as"));
    expect(eq(xp::declared_dependency(gccBin, "binutils").value_or(""), std::string("2.42")));
    descriptor("xim:binutils@>=2.41, <2.45");
    expect(eq(xp::find_sibling_binary(gccBin, "binutils", "bin/as").value_or(""),
              xpkgs / "xim-x-binutils" / "2.42.1" / "bin" / "as")) << "a requirement takes its newest match";
    descriptor("xim:zlib@1.3.1");
    expect(eq(xp::find_sibling_binary(gccBin, "binutils", "bin/as").value_or(""),
              xpkgs / "xim-x-binutils" / "2.47" / "bin" / "as")) << "undeclared, the newest";
    expect(!xp::declared_dependency(gccBin, "binutils").has_value());
    descriptor("xim:binutils@2.39");
    expect(!xp::find_sibling_binary(gccBin, "binutils", "bin/as").has_value())
        << "a declared version the store does not hold was replaced by another";
    // The descriptor the payload was installed with decides, not the index's: the index moved
    // gcc's binutils to a version this store does not hold (2.48 here, 2.47 on 2026-11-21), and
    // the payload still runs with the 2.42.1 it was installed beside.
    descriptor("xim:binutils@2.48");
    touch(xpkgs / "xim-x-gcc" / "16.1.0" / ".xpkg.lua", R"(
package = {
    name = "gcc",
    xpm = {
        linux = { deps = { runtime = { "xim:glibc@>=2.39", "xim:binutils@2.42.1" } }, ["16.1.0"] = {} },
        macosx = { deps = { "xim:binutils@2.42.1" }, ["16.1.0"] = {} },
        windows = { deps = { "xim:binutils@2.42.1" }, ["16.1.0"] = {} },
    },
}
)");
    expect(eq(xp::find_sibling_binary(gccBin, "binutils", "bin/as").value_or(""),
              xpkgs / "xim-x-binutils" / "2.42.1" / "bin" / "as")) << "the index's newer declaration replaced the installed one";
    expect(eq(xp::declared_dependency(gccBin, "binutils").value_or(""), std::string("2.42.1")));
    // A home that links the payload from an upstream holds the companions the index names, beside
    // the upstream's descriptor: the index's declaration is the one this store followed.
    std::filesystem::remove_all(xpkgs / "xim-x-binutils" / "2.42.1");
    touch(xpkgs / "xim-x-binutils" / "2.48" / "bin" / "as");
    expect(eq(xp::find_sibling_binary(gccBin, "binutils", "bin/as").value_or(""),
              xpkgs / "xim-x-binutils" / "2.48" / "bin" / "as")) << "the index's declaration the store holds was not taken";
    expect(eq(xp::declared_dependency(gccBin, "binutils").value_or(""), std::string("2.42.1")))
        << "the payload's own declaration is its installed descriptor's";
    std::filesystem::remove_all(xpkgs / "xim-x-binutils" / "2.48");
    expect(!xp::find_sibling_binary(gccBin, "binutils", "bin/as").has_value())
        << "declarations the store holds none of were replaced by another version";
    // The recipe as xlings 2026.12.5.1 keeps it, an index of that one recipe (its derived-state
    // §4.1), is read as `.xpkg.lua` is: a gcc it installed declares its companions.
    std::filesystem::remove(xpkgs / "xim-x-gcc" / "16.1.0" / ".xpkg.lua");
    touch(xpkgs / "xim-x-gcc" / "16.1.0" / ".xpkg" / "pkgs" / "g" / "gcc.lua", R"(
package = {
    name = "gcc",
    xpm = {
        linux = { deps = { runtime = { "xim:binutils@2.40" } }, ["16.1.0"] = {} },
        macosx = { deps = { "xim:binutils@2.40" }, ["16.1.0"] = {} },
        windows = { deps = { "xim:binutils@2.40" }, ["16.1.0"] = {} },
    },
}
)");
    expect(eq(xp::declared_dependency(gccBin, "binutils").value_or(""), std::string("2.40")))
        << "the recipe kept under .xpkg/ was not read";
    expect(eq(xp::find_sibling_binary(gccBin, "binutils", "bin/as").value_or(""),
              xpkgs / "xim-x-binutils" / "2.40" / "bin" / "as"));
    std::filesystem::remove_all(tmp);
}};

UTest finds_payload_under_non_xim_prefix{"XlingsHomeTool/FindsPayloadUnderNonXimPrefix", [] {
    auto tmp = make_tempdir("mcpp-husk-home");
    auto xpkgs = tmp / "registry" / "data" / "xpkgs";

    auto husk = xpkgs / "xim-x-linux-headers" / "5.11.1";
    touch(husk / ".xim-installed");
    touch(husk / ".xpkg.lua", "package = {}");

    auto real = xpkgs / "scode-x-linux-headers" / "5.11.1";
    touch(real / "include" / "linux" / "limits.h");

    std::optional<std::filesystem::path> found;
    {
        mcpp::invocation::ScopedEnv home("MCPP_HOME", tmp.string());
        found = mcpp::provider::xlings::paths::find_home_tool(
            "linux-headers", "include/linux/limits.h");
    }

    expect(fatal(found.has_value()));
    // The original home is normalized; macOS spells /var's target /private/var.
    expect(bool(std::filesystem::equivalent(*found, real)));

    std::filesystem::remove_all(tmp);
}};

// ─── A project's generated declaration (#269; design 2026-12-18 §5.7) ────

namespace {

std::string read_declaration(const std::filesystem::path& projectDir) {
    std::stringstream ss;
    ss << std::ifstream(projectDir / "xlings.toml").rdbuf();
    return ss.str();
}

// A project scope: the declaration under `<dir>/.mcpp`, the registry beside it.
mcpp::provider::xlings::Env project_env(const std::filesystem::path& dir) {
    mcpp::provider::xlings::Env env;
    env.home = dir / "registry";
    env.projectDir = dir / ".mcpp";
    return env;
}

}  // namespace

UTest plain_repo_emission_is_byte_stable{"XlingsSeed/PlainRepoEmissionIsByteStable", [] {
    // A repository without artifact or source states its name and URL alone.
    auto dir = make_tempdir("mcpp-seed-plain");
    const auto env = project_env(dir);
    std::vector<mcpp::provider::xlings::SeedRepo> repos{
        { "mcpplibs", "https://x.git", "", "" } };
    mcpp::provider::xlings::seed_xlings_json(env, repos);
    auto text = read_declaration(env.projectDir);
    expect(ne(text.find("\n[[index]]\nname = \"mcpplibs\"\nurl = \"https://x.git\"\n"), std::string::npos)) << text;
    expect(eq(text.find("artifact"), std::string::npos));
    expect(eq(text.find("source"), std::string::npos));
    std::filesystem::remove_all(dir);
}};

UTest artifact_and_source_emitted_when_set{"XlingsSeed/ArtifactAndSourceEmittedWhenSet", [] {
    auto dir = make_tempdir("mcpp-seed-art");
    const auto env = project_env(dir);
    mcpp::provider::xlings::SeedRepo repo{ "mcpplibs", "https://x.git",
                                           "https://github.com/xlings-res/mcpp-index", "auto" };
    repo.artifactCn = "https://gitcode.com/xlings-res/mcpp-index";
    std::vector<mcpp::provider::xlings::SeedRepo> repos{ repo };
    mcpp::provider::xlings::seed_xlings_json(env, repos);
    auto text = read_declaration(env.projectDir);
    expect(ne(text.find("source = \"auto\"\n"), std::string::npos)) << text;
    expect(ne(text.find("artifact = { GLOBAL = \"https://github.com/xlings-res/mcpp-index\", "
                        "CN = \"https://gitcode.com/xlings-res/mcpp-index\" }\n"), std::string::npos)) << text;
    std::filesystem::remove_all(dir);
}};

UTest a_declaration_states_the_environment{"XlingsSeed/ADeclarationStatesTheEnvironment", [] {
    // `[xlings]` of mcpp.toml as the declaration's tables: the named environment, and each package
    // once, bare for the default index and quoted with its index otherwise.
    auto dir = make_tempdir("mcpp-seed-env");
    const auto env = project_env(dir);
    mcpp::provider::xlings::ProjectEnv penv;
    penv.subos = "app";
    penv.workspace = {{"gcc", "16.1.0"}, {"myteam:tools", "1.2"}};
    // As a manifest's entry reaches here: the name bare, the index on the version.
    for (const auto [key, value] : {std::pair{"xim:llvm", "23.1.3"}, std::pair{"compat:cfg", "1.0.0"}, std::pair{"compat:any", ""}}) {
        const auto entry = mcpp::manifest::make_xlings_entry(key, value);
        expect(fatal(entry.has_value())) << key;
        penv.workspace.emplace_back(entry->target, entry->pin());
    }
    penv.deps = {"xim:mesa@25.0.1", "gcc@16.1.0", "xim:ninja", "xim:llvm@23.1.3", "compat:cfg@1.0.0", "compat:any"};
    mcpp::provider::xlings::seed_xlings_json(env, {}, {}, penv);
    auto text = read_declaration(env.projectDir);
    expect(ne(text.find("[subos]\nname = \"app\"\n"), std::string::npos)) << text;
    expect(ne(text.find("[dependencies]\ngcc = \"16.1.0\"\n\"myteam:tools\" = \"1.2\"\nllvm = \"23.1.3\"\n\"compat:cfg\" = \"1.0.0\"\n"
                        "mesa = \"25.0.1\"\nninja = \"latest\"\n\"compat:any\" = \"latest\"\n"),
              std::string::npos)) << text;
    // A declaration that says the same is not written again.
    const auto before = std::filesystem::last_write_time(env.projectDir / "xlings.toml");
    mcpp::provider::xlings::seed_xlings_json(env, {}, {}, penv);
    expect(eq(std::filesystem::last_write_time(env.projectDir / "xlings.toml"), before));
    std::filesystem::remove_all(dir);
}};

// ─── Indices mcpp owns: their places (design 2026-10-16 §5) ──────────────

UTest seed_names_its_data_and_store{"XlingsOwnedIndex/SeedNamesItsDataAndStore", [] {
    // Read back from mcpp's own declaration, never from the provider's configuration.
    auto dir = make_tempdir("mcpp-seed-owned");
    const auto env = project_env(dir);
    mcpp::provider::xlings::SeedRepo repo{ "mcpplibs", "https://x.git", "", "" };
    repo.dir = dir / "indices" / "mcpplibs";
    repo.store = dir / "xpkgs";
    std::vector<mcpp::provider::xlings::SeedRepo> repos{ repo };
    mcpp::provider::xlings::seed_xlings_json(env, repos);
    const auto declared = mcpp::provider::xlings::paths::declared_indices(env);
    expect(fatal(eq(declared.size(), 1u)));
    expect(bool(declared[0].owned));
    expect(eq(declared[0].dir, (dir / "indices" / "mcpplibs").lexically_normal()));
    expect(eq(declared[0].store, (dir / "xpkgs").lexically_normal()));
    // Its store first, the home's after it (payloads from before, §5.3).
    const auto stores = mcpp::provider::xlings::paths::stores(env);
    expect(fatal(eq(stores.size(), 2u)));
    expect(eq(stores[0], (dir / "xpkgs").lexically_normal()));
    expect(eq(stores[1], env.home / "data" / "xpkgs"));
    std::filesystem::remove_all(dir);
}};

UTest a_home_serves_its_default_and_its_configured_indexes{"XlingsOwnedIndex/AHomeServesItsDefaultAndItsConfiguredIndexes", [] {
    auto dir = make_tempdir("mcpp-indices-of");
    expect(mcpp::provider::xlings::paths::indices_of(dir).empty());   // not a provider home
    std::ofstream(dir / ".xlings.json") << "{}";
    expect(eq(mcpp::provider::xlings::paths::indices_of(dir), std::vector<std::string>{"xim"}));
    // A registry an earlier mcpp stated: its configuration, read once by the compatibility reader.
    std::ofstream(dir / ".xlings.json") << R"({"index_repos":[{"name":"mcpp-index","url":"u"},{"name":"xim","url":"v"}]})";
    expect(eq(mcpp::provider::xlings::paths::indices_of(dir), (std::vector<std::string>{"xim", "mcpp-index"})));
    // mcpp's record of its statement, once written, is what is read.
    std::ofstream(dir / mcpp::provider::xlings::kRegistryRecord) << R"({"indexes":[{"name":"mcpplibs","url":"u"}]})";
    expect(eq(mcpp::provider::xlings::paths::indices_of(dir), (std::vector<std::string>{"xim", "mcpplibs"})));
    std::filesystem::remove_all(dir);
}};

UTest a_payload_is_found_in_its_index_store_then_in_the_homes{"XlingsOwnedIndex/APayloadIsFoundInItsIndexStoreThenInTheHomes", [] {
    auto dir = make_tempdir("mcpp-owned-payload");
    mcpp::provider::xlings::Env env;
    env.home = dir / "registry";
    std::filesystem::create_directories(env.home);
    std::ofstream(env.home / mcpp::provider::xlings::kRegistryRecord)
        << std::format(R"({{"indexes":[{{"name":"mcpplibs","url":"https://x.git","dir":"{}","store":"{}"}}]}})",
                       (dir / "indices" / "mcpplibs").generic_string(), (dir / "xpkgs").generic_string());
    // One installed before the index had a store of its own, one after.
    std::filesystem::create_directories(env.home / "data" / "xpkgs" / "compat-x-zlib" / "1.3.1" / "lib");
    std::filesystem::create_directories(dir / "xpkgs" / "mcpplibs-x-cmdline" / "0.0.1" / "src");
    using mcpp::provider::xlings::paths::xpkg_payload;
    auto zlib = xpkg_payload(env, { "compat", "zlib", "1.3.1" });
    expect(fatal(zlib.has_value()));
    expect(eq(*zlib, env.home / "data" / "xpkgs" / "compat-x-zlib" / "1.3.1"));
    auto cmdline = xpkg_payload(env, { "mcpplibs", "cmdline", "" });
    expect(fatal(cmdline.has_value()));
    expect(eq(*cmdline, (dir / "xpkgs").lexically_normal() / "mcpplibs-x-cmdline" / "0.0.1"));
    std::filesystem::remove_all(dir);
}};

// ─── Index identity + clock-skew hardening (#315) ────────────────────────

UTest future_marker_is_stale_not_eternally_fresh{"XlingsIndexFreshness/FutureMarkerIsStaleNotEternallyFresh", [] {
    auto home = make_tempdir("mcpp-xlings-index-future");
    auto dir  = home / "data" / "mcpplibs";
    std::filesystem::create_directories(dir / "pkgs");
    auto marker = dir / ".mcpp-index-updated";
    std::ofstream(marker) << "ok\n";
    // Clock skew in a container, a tar that preserved mtimes, a restored CI
    // cache: a marker in the future used to yield a negative age, which read as
    // "fresh" and stayed that way until the wall clock caught up.
    std::error_code ec;
    std::filesystem::last_write_time(
        marker, std::filesystem::file_time_type::clock::now() + std::chrono::hours{72}, ec);

    mcpp::provider::xlings::Env env{.home = home};
    auto st = mcpp::provider::xlings::default_index_status(env, 3600);

    expect(!st.fresh);
    expect(eq(st.ageSeconds(), -1));   // unusable timestamp reports as unknown

    std::filesystem::remove_all(home);
}};

UTest reads_trimmed_value_and_degrades_to_nullopt{"XlingsIndexRevision/ReadsTrimmedValueAndDegradesToNullopt", [] {
    auto home = make_tempdir("mcpp-xlings-index-rev");
    auto dir  = home / "data" / "mcpplibs";
    std::filesystem::create_directories(dir / "pkgs");

    // Absent: a local `path` index has no such file — must not be an error.
    expect(!(mcpp::provider::xlings::index_revision(dir).has_value()));

    // Present. The observed files carry no trailing newline, but a writer that
    // added one (or a \r from Windows) must not change the value, or every run
    // would look like the index had changed.
    std::ofstream(dir / ".xlings-index-version") << "  8d67478\r\n";
    auto rev = mcpp::provider::xlings::index_revision(dir);
    expect(fatal(rev.has_value()));
    expect(eq(*rev, "8d67478"));

    // Blank is not an identity.
    std::ofstream(dir / ".xlings-index-version", std::ios::trunc) << "\n";
    expect(!(mcpp::provider::xlings::index_revision(dir).has_value()));

    // The value is OPAQUE: sub-indexes carry a date version, not a sha.
    std::ofstream(dir / ".xlings-index-version", std::ios::trunc) << "2026.7.30.1";
    expect(eq(mcpp::provider::xlings::index_revision(dir).value(), "2026.7.30.1"));

    std::filesystem::remove_all(home);
}};

UTest status_carries_the_revision{"XlingsIndexRevision/StatusCarriesTheRevision", [] {
    auto home = make_tempdir("mcpp-xlings-index-rev-status");
    auto dir  = home / "data" / "mcpplibs";
    std::filesystem::create_directories(dir / "pkgs");
    std::ofstream(dir / ".mcpp-index-updated") << "ok\n";
    std::ofstream(dir / ".xlings-index-version") << "abc1234";

    mcpp::provider::xlings::Env env{.home = home};
    auto st = mcpp::provider::xlings::default_index_status(env, 3600);

    expect(fatal(st.rev.has_value()));
    expect(eq(*st.rev, "abc1234"));

    std::filesystem::remove_all(home);
}};

// ─── stderr_error_tail (#614) ─────────────────────────────────────────
//
// xlings' own error lines follow mcpp's diagnostic when an install fails. The
// selection keeps the lines that name a rejection and bounds them, so a verbose
// child cannot bury the diagnostic they are attached to.

UTest keeps_only_error_level_lines{"XlingsStderrTail/KeepsOnlyErrorLevelLines", [] {
    auto tail = mcpp::provider::xlings::stderr_error_tail(
        "[xim] resolving acme.widget\r\n"
        "downloading 42%\n"
        "Error: checksum mismatch\n"
        "hint: E_NETWORK, retry later\n"
        "done\n");
    expect(eq(tail, (std::vector<std::string>{
        "[xim] resolving acme.widget",
        "Error: checksum mismatch",
        "hint: E_NETWORK, retry later"})));
}};

UTest keeps_the_last_lines_up_to_the_limit{"XlingsStderrTail/KeepsTheLastLinesUpToTheLimit", [] {
    std::string text;
    for (int i = 0; i < 30; ++i) text += std::format("error {}\n", i);
    auto tail = mcpp::provider::xlings::stderr_error_tail(text);
    expect(fatal(eq(tail.size(), 20u)));
    expect(eq(tail.front(), "error 10"));
    expect(eq(tail.back(), "error 29"));
    expect(eq(mcpp::provider::xlings::stderr_error_tail(text, 2), (std::vector<std::string>{"error 28", "error 29"})));
    expect(mcpp::provider::xlings::stderr_error_tail("").empty());
    expect(eq(mcpp::provider::xlings::stderr_error_tail("error without a newline"), (std::vector<std::string>{"error without a newline"})));
}};

// A version the index does not have is said by the provider as a `diagnostic` record
// (xvm.constraint_unsatisfied), on either transport; the call's error is then E_NOT_FOUND, which
// the refresh policy answers. A note of that code, or a record of another, is no miss.
UTest a_constraint_record_is_a_miss{"XlingsCall/AConstraintRecordIsAMiss", [] {
    using mcpp::provider::DataEvent;
    const auto record = [](std::string_view level, std::string_view code) {
        return DataEvent{"diagnostic", std::format(R"({{"level":"{}","code":"{}","summary":"no version of mcpplibs:laterpkg satisfies \"1.0.1\""}})", level, code)};
    };
    const std::vector<DataEvent> missed{{"install_plan", "{}"}, record("error", "xvm.constraint_unsatisfied")};
    const auto summary = mcpp::provider::xlings::not_found_record(missed);
    expect(fatal(summary.has_value()));
    expect(eq(*summary, std::string(R"(no version of mcpplibs:laterpkg satisfies "1.0.1")")));
    expect(!mcpp::provider::xlings::not_found_record({record("note", "xvm.constraint_unsatisfied")}).has_value());
    expect(!mcpp::provider::xlings::not_found_record({record("error", "xim.download_refused")}).has_value());
    expect(!mcpp::provider::xlings::not_found_record({{"diagnostic", "not json"}}).has_value());
}};

// ─── invocation_env and the started xlings (#614) ─────────────────────
//
// One decision for the environment of an xlings invocation, rendered per
// platform. Global mode is an absent XLINGS_PROJECT_DIR on both platforms, and
// the process environment is the same after the invocation as before it.

namespace {

mcpp::provider::xlings::Env xlings_env(std::string_view projectDir) {
    mcpp::provider::xlings::Env env;
    env.home = std::filesystem::temp_directory_path() / "mcpp-xlings-home";
    env.binary = env.home / "bin" / "xlings";
    env.projectDir = std::filesystem::path(projectDir);
    return env;
}

// The decided entry for `key`; a default entry named "" when the decision omits
// the key.
mcpp::provider::xlings::InvocationVar decided(const mcpp::provider::xlings::Env& env, std::string_view key) {
    for (auto const& var : mcpp::provider::xlings::invocation_env(env))
        if (var.name == key) return var;
    return {};
}

}  // namespace

UTest global_mode_is_an_absent_project_directory{"XlingsInvocationEnv/GlobalModeIsAnAbsentProjectDirectory", [] {
    auto global = xlings_env("");
    auto scope = decided(global, "XLINGS_PROJECT_DIR");
    expect(fatal(eq(scope.name, "XLINGS_PROJECT_DIR")));
    expect(!scope.present);
    auto home = decided(global, "XLINGS_HOME");
    expect(fatal(eq(home.name, "XLINGS_HOME")));
    expect(bool(home.present));
    expect(eq(home.value, global.home.string()));

    auto project = xlings_env("proj-dir");
    auto projectScope = decided(project, "XLINGS_PROJECT_DIR");
    expect(bool(projectScope.present));
    expect(eq(projectScope.value, project.projectDir.string()));
}};

// What a started xlings receives, recorded by a stub in place of the binary:
// its working directory, then its environment.
struct Seen {
    std::string cwd;
    std::map<std::string, std::string> env;
};
Seen started_with(const mcpp::provider::xlings::Env& e) {
    std::filesystem::create_directories(e.binary.parent_path());
    const auto record = e.home / "seen";
    std::filesystem::remove(record);
    { std::ofstream(e.binary) << "#!/bin/sh\n{ pwd; env; } > \"" << record.string() << "\"\n"; }
    std::filesystem::permissions(e.binary, std::filesystem::perms::owner_all);
    (void)mcpp::provider::xlings::install_direct(e, "nothing", /*quiet=*/true);
    Seen seen;
    std::ifstream in(record);
    std::getline(in, seen.cwd);
    for (std::string line; std::getline(in, line);)
        if (auto eq = line.find('='); eq != std::string::npos)
            seen.env[line.substr(0, eq)] = line.substr(eq + 1);
    return seen;
}

// #614, #726: the decision reaches the started xlings, in its home, and this
// invocation's environment is the same afterwards. The sandbox's `bin` in
// front of PATH used to stay in the process on Windows, so every action of a
// build that had installed a payload found `xim:llvm`'s `cl`, `link` and `lib`
// shims in front of MSVC's tools, while a build that installed nothing did not.
UTest the_decision_reaches_the_started_xlings_only{"XlingsInvocationEnv/TheDecisionReachesTheStartedXlingsOnly", [] {
    if constexpr (mcpplibs::os::is_windows) skip("a POSIX stub records what xlings received");
    namespace env = mcpp::invocation;
    env::ScopedEnv home("XLINGS_HOME", std::string("shell-home"));
    env::ScopedEnv subos("XLINGS_ACTIVE_SUBOS", std::string("shell-subos"));
    env::ScopedEnv project("XLINGS_PROJECT_DIR", std::string("prior-project"));
    const auto pathBefore = env::get("PATH");

    auto global = xlings_env("");
    auto g = started_with(global);
    expect(eq(std::filesystem::path(g.cwd), std::filesystem::weakly_canonical(global.home)));
    expect(eq(g.env["XLINGS_HOME"], global.home.string()));
    expect(!g.env.contains("XLINGS_PROJECT_DIR"));
    expect(!g.env.contains("XLINGS_ACTIVE_SUBOS"));
    const auto bin = (global.home / "subos" / "default" / "bin").string();
    if (auto&& failed = expect(eq(g.env["PATH"].substr(0, bin.size()), bin)); !failed) failed << g.env["PATH"];

    auto inProject = xlings_env("proj-dir");
    auto p = started_with(inProject);
    expect(eq(p.env["XLINGS_PROJECT_DIR"], inProject.projectDir.string()));
    expect(!p.env.contains("XLINGS_ACTIVE_SUBOS"));

    expect(eq(env::get("PATH"), pathBefore));
    expect(eq(env::get("XLINGS_HOME"), std::optional<std::string>("shell-home")));
    expect(eq(env::get("XLINGS_ACTIVE_SUBOS"), std::optional<std::string>("shell-subos")));
    expect(eq(env::get("XLINGS_PROJECT_DIR"), std::optional<std::string>("prior-project")));
}};

// #726: on Windows too the registry's xlings starts in its home, never in the
// directory mcpp was started from, so a project's `.xlings.json` cannot put it
// in that project's mode.
UTest the_windows_prefix_starts_in_the_home{"XlingsInvocationEnv/TheWindowsPrefixStartsInTheHome", [] {
    mcpp::provider::xlings::Env e;
    e.home = "C:\\Users\\a b\\.mcpp\\registry";
    e.binary = "C:\\Users\\a b\\.mcpp\\registry\\bin\\xlings.exe";
    expect(eq(mcpp::provider::xlings::windows_command_prefix(e), "cd /d \"C:\\Users\\a b\\.mcpp\\registry\" && "
              "\"C:\\Users\\a b\\.mcpp\\registry\\bin\\xlings.exe\""));
}};

UTest the_posix_prefix_renders_the_decision{"XlingsInvocationEnv/ThePosixPrefixRendersTheDecision", [] {
    if constexpr (mcpplibs::os::is_windows) skip("the POSIX spelling");
    auto global = mcpp::provider::xlings::build_command_prefix(xlings_env(""));
    expect(ne(global.find("env -u XLINGS_PROJECT_DIR -u XLINGS_PROJECT_SUBOS -u XLINGS_ACTIVE_SUBOS PATH="), std::string::npos)) << global;
    expect(eq(global.find("XLINGS_PROJECT_DIR="), std::string::npos)) << global;

    auto project = mcpp::provider::xlings::build_command_prefix(xlings_env("/work/proj"));
    expect(eq(project.find("-u XLINGS_PROJECT_DIR"), std::string::npos)) << project;
    expect(ne(project.find("env -u XLINGS_PROJECT_SUBOS -u XLINGS_ACTIVE_SUBOS PATH="), std::string::npos)) << project;
    expect(ne(project.find("XLINGS_PROJECT_DIR="), std::string::npos)) << project;
    expect(ne(project.find("/work/proj"), std::string::npos)) << project;
}};

// A shell that ran `xlings subos use <name>` exports XLINGS_ACTIVE_SUBOS, which
// names a SubOS of the shell's xlings home and not of mcpp's registry; no
// invocation carries it, in either mode.
UTest the_shells_active_subos_is_never_inherited{"XlingsInvocationEnv/TheShellsActiveSubosIsNeverInherited", [] {
    auto global = decided(xlings_env(""), "XLINGS_ACTIVE_SUBOS");
    expect(fatal(eq(global.name, "XLINGS_ACTIVE_SUBOS")));
    expect(!global.present);
    auto project = decided(xlings_env("proj-dir"), "XLINGS_ACTIVE_SUBOS");
    expect(fatal(eq(project.name, "XLINGS_ACTIVE_SUBOS")));
    expect(!project.present);

}};

// An install for a project saves the home's environment too, so its writers
// and the home's take one turn: the state directory is the home's whichever
// scope the call is for.
UTest a_projects_install_takes_the_homes_turn{"XlingsState/AProjectsInstallTakesTheHomesTurn", [] {
    auto home = make_tempdir("mcpp-state-home");
    auto project = make_tempdir("mcpp-state-project");
    std::filesystem::create_directories(home / "subos");
    const mcpp::provider::xlings::Env global{.home = home};
    const mcpp::provider::xlings::Env scoped{.home = home, .projectDir = project / ".mcpp"};
    expect(eq(mcpp::provider::xlings::state_dir(scoped), mcpp::provider::xlings::state_dir(global)));
    // The address, as the home was given (SPEC-020 §2): a temporary directory a runner names by
    // its short (8.3) spelling keeps it.
    expect(eq(mcpp::provider::xlings::state_dir(global), (home / "subos").lexically_normal()));
    std::filesystem::remove_all(home);
    std::filesystem::remove_all(project);
}};

// ─── A refresh beside another process (mcpp#927, design 2026-11-12 §18 P3) ───
//
// The test holds the index lock as another process would. A second holder in this process is
// refused as one in another would be (flock and LockFileEx lock an open file, not a process), so
// the refresh below never reaches a sync: it skips, or it waits for this lock.
namespace {

// A home whose provider's index (xim) and one declared index (`mcpplibs`) are laid out as a reader
// finds them: `<index>/pkgs`.
std::filesystem::path home_with_indices() {
    auto home = make_tempdir("mcpp-xlings-index-lock");
    std::ofstream(home / ".xlings.json")
        << R"({"index_repos": [{"name": "mcpplibs", "url": "https://example.invalid/index.git"}]})";
    std::filesystem::create_directories(home / "data" / "xim-pkgindex" / "pkgs");
    std::filesystem::create_directories(home / "data" / "mcpplibs" / "pkgs");
    return home;
}

// Whether a refresh started while this process holds the home's index lock waited for it: it had
// not returned after a second and a half. `fill` then completes the home, as the other process's
// fetch would, and the lock is released; the refresh succeeds either way.
bool refresh_waited_beside_another(const std::filesystem::path& home, const std::function<void()>& fill) {
    std::future<std::expected<void, std::string>> refresh;  // declared first, so that it ends after the lock is released
    auto held = mcpp::home::FileLock::try_acquire(home / "data");
    expect(fatal(held.has_value())) << "the index lock could not be taken";
    expect(fatal(!mcpp::home::FileLock::try_acquire(home / "data").has_value()))
        << "a second holder in this process was not refused: the refresh would run a sync";
    const mcpp::provider::xlings::Env env{.home = home};
    refresh = std::async(std::launch::async, [env] { return mcpp::provider::xlings::update_index(env, true); });
    const bool waited = refresh.wait_for(std::chrono::milliseconds{1500}) == std::future_status::timeout;
    fill();
    held.reset();
    expect(fatal(refresh.wait_for(std::chrono::seconds{30}) == std::future_status::ready))
        << "the refresh did not return once the lock was released";
    expect(refresh.get().has_value());
    return waited;
}

}  // namespace

UTest skips_beside_another_when_every_index_is_present{"XlingsIndexLock/SkipsBesideAnotherWhenEveryIndexIsPresent", [] {
    if (mcpp::effects::offline_mode()) skip("offline: a refresh returns before the lock");
    auto home = home_with_indices();
    expect(!refresh_waited_beside_another(home, [] {})) << "a refresh waited although every index was in place";
    std::filesystem::remove_all(home);
}};

// The window #927 reported: a declared index's directory made by the other process's fetch and not
// yet filled is absent to a reader, so it is absent to the refresh that would skip.
UTest waits_beside_another_for_an_index_not_yet_filled{"XlingsIndexLock/WaitsBesideAnotherForAnIndexNotYetFilled", [] {
    if (mcpp::effects::offline_mode()) skip("offline: a refresh returns before the lock");
    auto home = home_with_indices();
    std::filesystem::remove_all(home / "data" / "mcpplibs" / "pkgs");
    expect(refresh_waited_beside_another(home, [&] { std::filesystem::create_directories(home / "data" / "mcpplibs" / "pkgs"); }))
        << "a refresh skipped beside another while a declared index had no packages";
    std::filesystem::remove_all(home);
}};

// The provider's own index is read as a declared one is: a first fetch of it is waited for too.
UTest waits_beside_another_for_the_providers_own_index{"XlingsIndexLock/WaitsBesideAnotherForTheProvidersOwnIndex", [] {
    if (mcpp::effects::offline_mode()) skip("offline: a refresh returns before the lock");
    auto home = home_with_indices();
    std::filesystem::remove_all(home / "data" / "xim-pkgindex");
    expect(refresh_waited_beside_another(home, [&] { std::filesystem::create_directories(home / "data" / "xim-pkgindex" / "pkgs"); }))
        << "a refresh skipped beside another while the provider's own index was absent";
    std::filesystem::remove_all(home);
}};
