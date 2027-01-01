
import std;
import mcpplibs.mtest;
import mcpp.build.flags;
import mcpp.build.distribution;
import mcpp.modgraph.scanner;
import mcpp.build.ninja;
import mcpp.targetside;
import mcpp.toolchain.model;

using namespace mcpplibs::mtest;

namespace {

struct Tmp {
    std::filesystem::path path;
    Tmp() {
        path = std::filesystem::temp_directory_path()
             / std::format("mcpp_flags_test_{}", std::random_device{}());
        std::filesystem::create_directories(path);
    }
    ~Tmp() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

void touch(const std::filesystem::path& p) {
    std::ofstream(p) << "x";
}

// libatomic (a GCC runtime lib; LLVM ships no equivalent) provides the
// out-of-line __atomic_* libcalls that 16-byte/oversized std::atomic lowers
// to. Compiler drivers don't auto-link it, so mcpp must inject `-latomic`.
// But `--as-needed` does NOT skip a missing library — the linker still has to
// open it — so the flag may only be emitted when a libatomic actually exists
// on the toolchain's link dirs, else it would break toolchains that omit it.

constexpr bool kDynamic = false;  // staticLink arg
constexpr bool kStatic  = true;

UTest emitted_when_libatomic_shared_present{"BuildFlagsAtomic/EmittedWhenLibatomicSharedPresent", [] {
    Tmp dir;
    touch(dir.path / "libatomic.so");
    auto flag = mcpp::build::atomic_link_flag({dir.path}, kDynamic);
    expect(ne(flag.find("-latomic"), std::string::npos));
    expect(ne(flag.find("--as-needed"), std::string::npos));
}};

UTest emitted_when_libatomic_archive_present{"BuildFlagsAtomic/EmittedWhenLibatomicArchivePresent", [] {
    Tmp dir;
    touch(dir.path / "libatomic.a");
    auto flag = mcpp::build::atomic_link_flag({dir.path}, kDynamic);
    expect(ne(flag.find("-latomic"), std::string::npos));
}};

UTest empty_when_libatomic_absent{"BuildFlagsAtomic/EmptyWhenLibatomicAbsent", [] {
    Tmp dir;
    touch(dir.path / "libc++.so.1");  // some other lib, but no libatomic
    auto flag = mcpp::build::atomic_link_flag({dir.path}, kDynamic);
    expect(flag.empty()) << "got: " << flag;
}};

// `-latomic` resolves only `libatomic.so` / `libatomic.a` — a bare
// soname-versioned `libatomic.so.1` (no dev symlink, no archive) is NOT
// link-resolvable, so the flag must stay empty or the link breaks with
// "cannot find -latomic".
UTest empty_when_only_soname_versioned_present{"BuildFlagsAtomic/EmptyWhenOnlySonameVersionedPresent", [] {
    Tmp dir;
    touch(dir.path / "libatomic.so.1");
    touch(dir.path / "libatomic.so.1.2.0");
    auto flag = mcpp::build::atomic_link_flag({dir.path}, kDynamic);
    expect(flag.empty()) << "got: " << flag;
}};

UTest scans_all_dirs_not_just_first{"BuildFlagsAtomic/ScansAllDirsNotJustFirst", [] {
    Tmp a, b;
    touch(b.path / "libatomic.so");  // link-resolvable, in a later dir
    auto flag = mcpp::build::atomic_link_flag({a.path, b.path}, kDynamic);
    expect(ne(flag.find("-latomic"), std::string::npos));
}};

// Cross-platform / cross-linkage: a full-static link (`-static`, e.g. musl
// targets) resolves `-latomic` only from `libatomic.a`. A lone `libatomic.so`
// is not usable, so the flag must stay empty under static linkage to avoid
// "cannot find -latomic".
UTest static_link_empty_when_only_shared_present{"BuildFlagsAtomic/StaticLinkEmptyWhenOnlySharedPresent", [] {
    Tmp dir;
    touch(dir.path / "libatomic.so");
    auto flag = mcpp::build::atomic_link_flag({dir.path}, kStatic);
    expect(flag.empty()) << "got: " << flag;
}};

UTest static_link_emitted_when_archive_present{"BuildFlagsAtomic/StaticLinkEmittedWhenArchivePresent", [] {
    Tmp dir;
    touch(dir.path / "libatomic.a");
    auto flag = mcpp::build::atomic_link_flag({dir.path}, kStatic);
    expect(ne(flag.find("-latomic"), std::string::npos));
}};

// mcpp#226: normalize_include_flags generalizes the old -I-only
// absolutize_include_flags to the whole include/lib-search-path family, in
// BOTH the joined spelling (`-iquotehdr`) and the separated spelling
// (`-isystem` followed by a standalone next element). All four of these
// project-relative paths must resolve to the same "/proj/hdr" target.
//
// The expected spelling is NATIVE (#390): `-I/abs/hdr` written with forward
// slashes keeps them on MSVC, and the old expectation `(root / "hdr").string()`
// was itself the mixed `"/proj\hdr"` shape this family of bugs produced.
// make_preferred() makes the expectation platform-correct on both sides.
UTest normalize_include_flags_rewrites_full_include_family{"BuildFlags/NormalizeIncludeFlagsRewritesFullIncludeFamily", [] {
    std::filesystem::path root = "/proj";
    auto expected = [](const std::filesystem::path& p) {
        auto n = p;
        n.make_preferred();
        return n.string();
    };
    std::vector<std::string> flags = {
        "-Ihdr", "-iquotehdr", "-isystem", "hdr", "-idirafterhdr",
    };

    mcpp::modgraph::normalize_include_flags(root, flags);

    expect(fatal(eq(flags.size(), 5u)));
    expect(eq(flags[0], "-I" + expected(root / "hdr")));
    expect(eq(flags[1], "-iquote" + expected(root / "hdr")));
    expect(eq(flags[2], "-isystem"));                       // prefix itself untouched
    expect(eq(flags[3], expected(root / "hdr")));           // separated element rewritten
    expect(eq(flags[4], "-idirafter" + expected(root / "hdr")));
}};

// Absolute paths and root-relative spellings are left alone (matches the
// pre-#226 -I behavior), for both the joined and separated forms — only the
// separator spelling is normalized to native (#390; a no-op on POSIX).
UTest normalize_include_flags_leaves_absolute_paths_alone{"BuildFlags/NormalizeIncludeFlagsLeavesAbsolutePathsAlone", [] {
    std::filesystem::path root = "/proj";
    auto expected = [](const std::filesystem::path& p) {
        auto n = p;
        n.make_preferred();
        return n.string();
    };
    std::vector<std::string> flags = {
        "-I/abs/hdr", "-isystem", "/abs/hdr", "-DKEEP",
    };

    mcpp::modgraph::normalize_include_flags(root, flags);

    expect(eq(flags[0], "-I" + expected("/abs/hdr")));
    expect(eq(flags[1], "-isystem"));
    expect(eq(flags[2], expected("/abs/hdr")));
    expect(eq(flags[3], "-DKEEP"));
}};

}  // namespace

// #634, item 11 of the triage record: a search-path entry that begins with a
// token the loader expands is relative to a loaded object, not to the package
// that wrote it. Both ldflag normalisers ask this one predicate.
UTest every_loader_token_is_left_as_written{"BuildFlagsLoaderTokens/EveryLoaderTokenIsLeftAsWritten", [] {
    for (std::string_view entry : {"$ORIGIN", "${ORIGIN}", "$ORIGIN/../lib", "$LIB",
                                   "@executable_path", "@executable_path/../Frameworks",
                                   "@loader_path", "@loader_path/", "@rpath",
                                   "@rpath/sub"}) {
        expect(mcpp::build::is_loader_relative_search_path(entry)) << entry;
    }
}};

UTest ordinary_paths_are_not_tokens{"BuildFlagsLoaderTokens/OrdinaryPathsAreNotTokens", [] {
    for (std::string_view entry : {"", "lib", "./lib", "/opt/lib", "rpath",
                                   "@executable_pathology", "@rpathx", "x/@rpath"}) {
        expect(!mcpp::build::is_loader_relative_search_path(entry)) << entry;
    }
}};

// #647 E3: which link line a (host, target) pair takes. The branch used to be
// chosen by `if constexpr` on the host, so an Android row built on a macOS host
// received the Apple SDK line with no `--target` and linked through
// `ld64.lld`. The choice is a function of the host AND the target's object
// format, stated here for every host on every CI machine.
namespace {
using mcpp::build::LinkHost;
using mcpp::build::LinkShape;
using mcpp::build::link_shape;
using Fmt = mcpp::build::dist::Format;
} // namespace

UTest linux_host_takes_the_generic_line_for_every_target{"LinkShape/LinuxHostTakesTheGenericLineForEveryTarget", [] {
    for (auto f : {Fmt::Elf, Fmt::MachO, Fmt::Pe, Fmt::Wasm})
        expect(eq(link_shape(LinkHost::Linux, f, false), LinkShape::Generic));
}};

UTest mac_os_host_keeps_the_apple_line_for_mach_o_only{"LinkShape/MacOSHostKeepsTheAppleLineForMachOOnly", [] {
    // macOS for macOS, and the iOS rows: the Apple SDK line, as before.
    expect(eq(link_shape(LinkHost::MacOS, Fmt::MachO, false), LinkShape::AppleSdk));
    // x86_64-linux-android and wasm32-emscripten on a Mac: the line that
    // carries `--target`.
    expect(eq(link_shape(LinkHost::MacOS, Fmt::Wasm, false), LinkShape::Generic));
    expect(eq(link_shape(LinkHost::MacOS, Fmt::Elf,  false), LinkShape::Generic));
    expect(eq(link_shape(LinkHost::MacOS, Fmt::Pe,   false), LinkShape::Generic));
}};

UTest windows_host_keeps_its_line_for_pe_only{"LinkShape/WindowsHostKeepsItsLineForPeOnly", [] {
    expect(eq(link_shape(LinkHost::Windows, Fmt::Pe,  true),  LinkShape::MsvcLinkExe));
    expect(eq(link_shape(LinkHost::Windows, Fmt::Pe,  false), LinkShape::PeLld));
    // A retargetable clang or an SDK aimed at an ELF row, and the canadian GCC cross to
    // x86_64-linux-musl: the PE line asks for an lld that GCC's payload does not hold.
    expect(eq(link_shape(LinkHost::Windows, Fmt::Elf,  false), LinkShape::Generic));
    expect(eq(link_shape(LinkHost::Windows, Fmt::Wasm, false), LinkShape::Generic));
}};

// ── c_abi_absent_facility_advice — the manifest reads back at the link ──────
//
// `undefined reference to 'fork'` is true and useless: it says a symbol is
// missing without saying whether that is a defect, a missing dependency, or a
// deliberate limit of the environment. The manifest already distinguishes
// those (design 2026-09-20 §5.7.5); these pin that it is read back.

UTest a_link_absence_named_in_the_manifest_is_explained{"CAbiAbsentAdvice/ALinkAbsenceNamedInTheManifestIsExplained", [] {
    std::vector<mcpp::targetside::CAbiAbsentEntry> absent{
        {"fork", mcpp::targetside::CAbiAbsentForm::Link,
         "openkal has no process image duplication"},
    };
    auto a = mcpp::build::c_abi_absent_facility_advice(
        "ld.lld: error: undefined symbol: fork\n", "musl", absent);
    expect(fatal(!a.empty()));
    expect(ne(a.find("fork"), std::string::npos));
    expect(ne(a.find("no process image duplication"), std::string::npos));
    // THE WHOLE CLAUSE, NOT `find("musl")`. The name was interpolated from
    // two conditionals -- an opening paren and the name -- and the closing
    // one was never emitted, so every reader saw `(musl declares that it
    // does not supply ...`. `find("musl")` is true of that sentence too,
    // which is why it took a real link to notice. Assert the rendering.
    expect(ne(a.find("the C library in this graph (musl) declares"), std::string::npos)) << a;
}};

UTest an_unnamed_c_library_leaves_no_empty_parentheses{"CAbiAbsentAdvice/AnUnnamedCLibraryLeavesNoEmptyParentheses", [] {
    // The other side of the same substitution: with no name there must be no
    // parenthetical at all, rather than `graph () declares`.
    std::vector<mcpp::targetside::CAbiAbsentEntry> absent{
        {"fork", mcpp::targetside::CAbiAbsentForm::Link, ""},
    };
    auto a = mcpp::build::c_abi_absent_facility_advice(
        "ld.lld: error: undefined symbol: fork\n", "", absent);
    expect(fatal(!a.empty()));
    expect(ne(a.find("the C library in this graph declares"), std::string::npos)) << a;
    expect(eq(a.find("()"), std::string::npos)) << a;
}};

UTest the_gnu_spelling_is_matched_too{"CAbiAbsentAdvice/TheGnuSpellingIsMatchedToo", [] {
    std::vector<mcpp::targetside::CAbiAbsentEntry> absent{
        {"fork", mcpp::targetside::CAbiAbsentForm::Link, ""},
    };
    auto a = mcpp::build::c_abi_absent_facility_advice(
        "main.o: undefined reference to `fork'\n", "musl", absent);
    expect(!a.empty());
}};

UTest an_absence_that_reaches_the_program_at_run_time_is_not_matched{"CAbiAbsentAdvice/AnAbsenceThatReachesTheProgramAtRunTimeIsNotMatched", [] {
    // `enosys` and `accepted-no-effect` reach a program by construction while
    // it runs; matching them against a link diagnostic would report a
    // coincidence of spelling as an explanation.
    std::vector<mcpp::targetside::CAbiAbsentEntry> absent{
        {"mprotect", mcpp::targetside::CAbiAbsentForm::Enosys, "no protection op"},
        {"tcsetattr", mcpp::targetside::CAbiAbsentForm::AcceptedNoEffect, ""},
    };
    expect(mcpp::build::c_abi_absent_facility_advice(
        "ld.lld: error: undefined symbol: mprotect\n", "musl", absent).empty());
    expect(mcpp::build::c_abi_absent_facility_advice(
        "undefined reference to `tcsetattr'\n", "musl", absent).empty());
}};

UTest a_link_failure_naming_something_else_gets_no_note{"CAbiAbsentAdvice/ALinkFailureNamingSomethingElseGetsNoNote", [] {
    std::vector<mcpp::targetside::CAbiAbsentEntry> absent{
        {"fork", mcpp::targetside::CAbiAbsentForm::Link, ""},
    };
    expect(mcpp::build::c_abi_absent_facility_advice(
        "ld.lld: error: undefined symbol: my_own_function\n", "musl", absent)
                    .empty());
}};

UTest a_library_that_enumerated_nothing_produces_no_note{"CAbiAbsentAdvice/ALibraryThatEnumeratedNothingProducesNoNote", [] {
    expect(mcpp::build::c_abi_absent_facility_advice(
        "ld.lld: error: undefined symbol: fork\n", "musl", {}).empty());
}};

UTest a_longer_symbol_with_the_same_prefix_is_not_explained{"CAbiAbsentAdvice/ALongerSymbolWithTheSamePrefixIsNotExplained", [] {
    // `undefined symbol: open` is a prefix of `undefined symbol: opendir`.
    // A substring search would answer a link failure with a row that has
    // nothing to do with it, and an explanation that is confidently wrong is
    // worse than the linker's own message.
    std::vector<mcpp::targetside::CAbiAbsentEntry> absent{
        {"open", mcpp::targetside::CAbiAbsentForm::Link, "not supplied"},
    };
    expect(mcpp::build::c_abi_absent_facility_advice(
        "ld.lld: error: undefined symbol: opendir\n", "musl", absent).empty());
    expect(!(mcpp::build::c_abi_absent_facility_advice(
        "ld.lld: error: undefined symbol: open\n", "musl", absent).empty()));
}};

UTest the_list_survives_a_write_and_read_beside_build_ninja{"CAbiAbsentAdvice/TheListSurvivesAWriteAndReadBesideBuildNinja", [] {
    // The two paths that report a failed build --- the one with a plan and the
    // fast path, which has none by construction --- must give the same advice,
    // or it appears depending on whether build.ninja happened to be up to
    // date. The list travels between them in a file.
    Tmp dir;
    std::vector<mcpp::targetside::CAbiAbsentEntry> absent{
        {"fork", mcpp::targetside::CAbiAbsentForm::Link, "no image duplication"},
        {"mprotect", mcpp::targetside::CAbiAbsentForm::Enosys, ""},
    };
    mcpp::build::write_c_abi_absent_sidecar(dir.path, "musl", absent);
    auto [name, back] = mcpp::build::read_c_abi_absent_sidecar(dir.path);
    expect(eq(name, "musl"));
    expect(fatal(eq(back.size(), 2u)));
    expect(eq(back[0].name, "fork"));
    expect(eq(back[0].form, mcpp::targetside::CAbiAbsentForm::Link));
    expect(eq(back[0].note, "no image duplication"));
    expect(eq(back[1].form, mcpp::targetside::CAbiAbsentForm::Enosys));
    expect(back[1].note.empty());
    // And the advice built from the read-back list is the advice the plan
    // path would have given.
    expect(!(mcpp::build::c_abi_absent_facility_advice(
        "ld.lld: error: undefined symbol: fork\n", name, back).empty()));
}};

UTest a_directory_no_build_wrote_to_yields_nothing{"CAbiAbsentAdvice/ADirectoryNoBuildWroteToYieldsNothing", [] {
    Tmp dir;
    auto [name, back] = mcpp::build::read_c_abi_absent_sidecar(dir.path);
    expect(name.empty());
    expect(back.empty());
}};

UTest a_graph_that_declares_no_absence_leaves_no_sidecar{"CAbiAbsentAdvice/AGraphThatDeclaresNoAbsenceLeavesNoSidecar", [] {
    // A build whose C library states nothing must not leave a file behind for
    // the next build to read: the fast path would then explain a failure with
    // a list the current graph never declared.
    Tmp dir;
    mcpp::build::write_c_abi_absent_sidecar(dir.path, "musl",
        {{"fork", mcpp::targetside::CAbiAbsentForm::Link, ""}});
    mcpp::build::write_c_abi_absent_sidecar(dir.path, "", {});
    auto [name, back] = mcpp::build::read_c_abi_absent_sidecar(dir.path);
    expect(back.empty());
}};

UTest every_place_a_word_carries_a_path_is_a_link_input{"LinkWordInputs/EveryPlaceAWordCarriesAPath", [] {
    // mcpp#931: the whole word, the part after `=`, each `,` segment and the
    // part after `=` within it, and a response file with what it lists.
    Tmp dir;
    const auto a = dir.path / "a.a", m = dir.path / "v.map", js = dir.path / "lib.js",
               rsp = dir.path / "libs.rsp";
    touch(a); touch(m); touch(js);
    // The GNU drivers read a backslash as taking the next character, so a
    // response file for them names paths with `/` (#261).
    {
        std::ofstream out(rsp, std::ios::binary);
        out << a.generic_string() << "\n";
        expect(fatal(bool(out.flush()))) << "the response file was not written: " << rsp;
    }
    const std::set<std::filesystem::path> none;
    using mcpp::build::link_word_inputs;
    // The paths a word gave, for a failure to name (one failed once on a CI
    // runner and not again with the same seed).
    auto named = [](const std::vector<std::filesystem::path>& paths) {
        std::string out;
        for (const auto& p : paths) out += "\n  " + p.string();
        return out.empty() ? std::string("\n  (none)") : out;
    };
    expect(link_word_inputs(a.string(), false, none) == std::vector{a});
    expect(link_word_inputs("--js-library=" + js.string(), false, none) == std::vector{js});
    expect(link_word_inputs("-Wl,--version-script=" + m.string(), false, none) == std::vector{m});
    expect(link_word_inputs("-Wl,-force_load," + a.string(), false, none) == std::vector{a});
    const auto viaResponseFile = link_word_inputs("@" + rsp.string(), false, none);
    expect(viaResponseFile == std::vector{rsp, a}) << "@" << rsp.string() << " gave:" << named(viaResponseFile);
    // link.exe reads its response file by the rules of CommandLineToArgvW: a
    // native path, quoted where it has a space, is one word as written.
    const auto spaced = dir.path / "a b.lib", msvcRsp = dir.path / "link.rsp";
    touch(spaced);
    {
        std::ofstream out(msvcRsp, std::ios::binary);
        out << a.string() << "\r\n\"" << spaced.string() << "\"\r\n";
        expect(fatal(bool(out.flush()))) << "the response file was not written: " << msvcRsp;
    }
    const auto viaMsvc = link_word_inputs("@" + msvcRsp.string(), true, none);
    expect(viaMsvc == std::vector{msvcRsp, a, spaced}) << "@" << msvcRsp.string() << " gave:" << named(viaMsvc);
}};

UTest a_directory_or_a_relative_path_is_no_link_input{"LinkWordInputs/ADirectoryOrARelativePathIsNone", [] {
    Tmp dir;
    const std::set<std::filesystem::path> none;
    using mcpp::build::link_word_inputs;
    expect(link_word_inputs("-L" + dir.path.string(), false, none).empty());
    expect(link_word_inputs("-Wl,-rpath," + dir.path.string(), false, none).empty());
    expect(link_word_inputs("--sysroot=" + dir.path.string(), false, none).empty());
    expect(link_word_inputs("-Wl,--version-script=v.map", false, none).empty());
    expect(link_word_inputs(dir.path.string() + "/absent.a", false, none).empty());
}};

UTest a_file_an_action_declares_is_an_input_before_it_exists{"LinkWordInputs/AnActionsOutputBeforeItExists", [] {
    Tmp dir;
    const auto gen = dir.path / "gen" / "exports.map";
    const std::set<std::filesystem::path> declared { gen };
    expect(mcpp::build::link_word_inputs("-Wl,--version-script=" + gen.string(), false, declared)
           == std::vector{gen});
}};

UTest an_msvc_option_value_is_a_link_input{"LinkWordInputs/AnMsvcOptionValue", [] {
    // `/DEF:<file>` under the MSVC dialect; the same word is no option elsewhere.
    Tmp dir;
    const auto def = dir.path / "x.def";
    touch(def);
    const std::set<std::filesystem::path> none;
    expect(mcpp::build::link_word_inputs("/DEF:" + def.string(), true, none) == std::vector{def});
}};

UTest a_range_of_a_package_states_what_decides{"LibraryRanges/AVersionByThePartsThatDecide", [] {
    // Microsoft's library is known by its toolset, `14.<N>': one built with 14.44 names functions 14.40's lacks,
    // and `msvc-stl >=14' said nothing. The others are known by their major version.
    using mcpp::build::range_version;
    expect(range_version("19.44.35211", 2) == "19.44");
    expect(range_version("16.1.0", 1) == "16");
    expect(range_version("16", 2) == "16");
    mcpp::toolchain::Toolchain tc;
    const auto states = [&](std::string id, std::string compiler, std::string library) {
        tc.stdlibId = std::move(id);
        tc.version = std::move(compiler);
        tc.stdlibVersion = std::move(library);
        return mcpp::build::stdlib_range_version(tc);
    };
    expect(states("libstdc++", "16.1.0", "") == "16");
    expect(states("libc++", "22.1.8", "23.1.3") == "23");
    expect(states("msvc-stl", "23.1.3", "14.44.35207") == "14.44");
}};

// SPEC-013 §9.2: in a link the linker is started for itself, a driver's word that only steers it is left out, one that
// asks for what the link would then not have is refused, and what `-Wl,` and `-Xlinker` carry is the linker's.
UTest a_drivers_words_are_left_out_or_refused{"DirectLink/ADriversWordsAreLeftOutOrRefused", [] {
    using mcpp::build::driver_only_word;
    using mcpp::build::without_libraries;
    for (const std::string w : {"-fuse-ld=lld", "-flto=thin", "-fPIC", "-fpie", "-fno-plt", "-fstack-protector-strong",
                                "-fvisibility=hidden", "-ffunction-sections", "-fdata-sections", "-fexceptions",
                                "-march=x86-64-v2", "-mcpu=x", "-mtune=x", "-mabi=x", "-mfpu=x", "-mfloat-abi=hard",
                                "-msse4.2", "-mavx2", "-std=c++23", "-stdlib=libc++", "-pipe", "-nostdinc", "-Wall",
                                "-Werror", "-Wno-unused"}) {
        expect(driver_only_word({w}).empty()) << w;
        expect(without_libraries({w}, {}).empty()) << w;
    }
    for (const std::string w : {"-fopenmp", "-fopenacc", "-fsanitize=address", "-fprofile-generate",
                                "-fcoverage-mapping", "-static-pie", "-nostdlib++", "-nodefaultlibs", "-nostartfiles",
                                "-static-libgcc", "-shared-libgcc", "-rtlib=compiler-rt", "-unwindlib=libunwind",
                                "-framework", "-mwindows", "-mconsole", "-municode", "-mthreads", "-m32", "-m64",
                                "-mx32", "-target", "--target=x", "-Wa,--noexecstack", "-Wp,-DX"})
        expect(driver_only_word({w}) == w) << w;
    const std::vector<std::string> given{"-pthread", "-rdynamic", "-Wl,-z,now", "-Xlinker", "-fPIC", "-m", "elf_x86_64"};
    expect(without_libraries(given, {}) ==
           std::vector<std::string>{"-lpthread", "--export-dynamic", "-z", "now", "-fPIC", "-m", "elf_x86_64"});
    expect(driver_only_word({"-Wl,-fopenmp", "-Xlinker", "-m32"}).empty());
}};
