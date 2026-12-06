import std;
import mcpplibs.mtest;
import mcpp.toolchain.model;
import mcpp.toolchain.linkmodel;

using namespace mcpplibs::mtest;

// SUBSYSTEM-LEVEL: the linker named by its address (SPEC-020 §9, SPEC-006 §2.10). One fact,
// handed to the driver in the form the target's route reads; measured with `-###` on LLVM
// 23.1.3: `--ld-path` reaches the ELF, Mach-O and MinGW links, the wasm link reads only an
// absolute `-fuse-ld`, and the MSVC link reads only `-fuse-ld`, by a name it looks up in `-B`.

namespace tc = mcpp::toolchain;

namespace {

tc::Toolchain clang_for(std::string triple, std::filesystem::path linker) {
    tc::Toolchain t;
    t.compiler = tc::CompilerId::Clang;
    t.targetTriple = std::move(triple);
    t.linker = std::move(linker);
    return t;
}

std::vector<std::string> words(const tc::Toolchain& t) { return tc::linker_words(t, tc::no_escape); }

using W = std::vector<std::string>;

}  // namespace

UTest the_lld_of_each_flavour{"LinkerWords/TheLldOfEachFlavour", [] {
    expect(eq(tc::lld_name(clang_for("x86_64-linux-gnu", {})), std::string_view{"ld.lld"}));
    expect(eq(tc::lld_name(clang_for("x86_64-w64-mingw32", {})), std::string_view{"ld.lld"}));
    expect(eq(tc::lld_name(clang_for("aarch64-apple-darwin", {})), std::string_view{"ld64.lld"}));
    expect(eq(tc::lld_name(clang_for("wasm32-emscripten", {})), std::string_view{"wasm-ld"}));
    expect(eq(tc::lld_name(clang_for("wasm32-wasip1", {})), std::string_view{"wasm-ld"}));
    expect(eq(tc::lld_name(clang_for("x86_64-pc-windows-msvc", {})), std::string_view{"lld-link"}));
}};

UTest a_path_route_takes_ld_path{"LinkerWords/APathRouteTakesLdPath", [] {
    // An lld is said to be one, so the driver passes what only lld takes; another program is
    // named and nothing more.
    expect(eq(words(clang_for("x86_64-linux-gnu", "/t/bin/ld.lld")), W{"-fuse-ld=lld", "--ld-path=/t/bin/ld.lld"}));
    expect(eq(words(clang_for("aarch64-apple-darwin", "/t/bin/ld64.lld")), W{"-fuse-ld=lld", "--ld-path=/t/bin/ld64.lld"}));
    expect(eq(words(clang_for("x86_64-w64-mingw32", "/t/bin/ld.lld.exe")), W{"-fuse-ld=lld", "--ld-path=/t/bin/ld.lld.exe"}));
    expect(eq(words(clang_for("x86_64-linux-gnu", "/w/trace-ld")), W{"--ld-path=/w/trace-ld"}));
}};

UTest the_wasm_route_takes_an_absolute_fuse_ld{"LinkerWords/TheWasmRouteTakesAnAbsoluteFuseLd", [] {
    expect(eq(words(clang_for("wasm32-emscripten", "/t/bin/wasm-ld")), W{"-fuse-ld=/t/bin/wasm-ld"}));
    expect(eq(words(clang_for("wasm32-wasip1", "/t/bin/wasm-ld")), W{"-fuse-ld=/t/bin/wasm-ld"}));
}};

UTest the_msvc_route_takes_a_name_in_a_b_directory{"LinkerWords/TheMsvcRouteTakesANameInABDirectory", [] {
    // A name that holds a directory is prefixed with the triple on this route, so the program is
    // named by its file name, found in the `-B` directory before anywhere else.
    expect(eq(words(clang_for("x86_64-pc-windows-msvc", "C:/t/bin/lld-link.exe")), W{"-BC:/t/bin", "-fuse-ld=lld-link"}));
    expect(eq(words(clang_for("x86_64-pc-windows-msvc", "C:/w/Trace-Link.EXE")), W{"-BC:/w", "-fuse-ld=Trace-Link"}));
    expect(eq(words(clang_for("x86_64-pc-windows-msvc", "/w/trace-link")), W{"-B/w", "-fuse-ld=trace-link"}));
    expect(eq(tc::linker_name("C:/w/link.exe"), std::string{"link"}));
}};

UTest no_linker_no_words{"LinkerWords/NoLinkerNoWords", [] {
    // A managed payload's lld lies beside its driver; the driver's own choice is not restated.
    expect(words(clang_for("x86_64-linux-gnu", {})).empty());
    expect(words(clang_for("x86_64-pc-windows-msvc", {})).empty());
}};
