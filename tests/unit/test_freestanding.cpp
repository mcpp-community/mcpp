
import std;
import mcpplibs.mtest;
import mcpplibs.os.process;
import mcpp.freestanding.target;
import mcpp.freestanding.linkline;
import mcpp.freestanding.runner;
import mcpp.toolchain.platform;
import mcpp.toolchain.triple;
import mcpp.toolchain.target_rows;
import mcpp.toolchain.target_schema;
import mcpp.provider.select;
import mcpp.provider.xlings;
import mcpp.provider.xlings.inprocess;
import mcpp.build.build_program;

using namespace mcpplibs::mtest;

using namespace mcpp::freestanding;

namespace { const auto as_is = [](std::string_view w) { return std::string(w); }; }

// ── the target table ────────────────────────────────────────────────────────

UTest resolves_the_known_bare_metal_triples{"FreestandingTarget/ResolvesTheKnownBareMetalTriples", [] {
    auto rv64 = resolve("riscv64-none-elf");
    expect(fatal(rv64.has_value()));
    expect(eq(rv64->march, "rv64gc"));
    expect(eq(rv64->mabi, "lp64d"));
    expect(eq(rv64->libdir, "rv64gc/lp64d"));

    auto rv32 = resolve("riscv32-none-elf");
    expect(fatal(rv32.has_value()));
    expect(eq(rv32->march, "rv32imac"));
    expect(eq(rv32->mabi, "ilp32"));
    expect(eq(rv32->libdir, "rv32imac/ilp32"));
}};

UTest hosted_triples_resolve_to_nothing{"FreestandingTarget/HostedTriplesResolveToNothing", [] {
    // The same call answers "is this a target I know how to build
    // freestanding", so a hosted triple must not produce a Spec — a caller
    // that got one would put -ffreestanding on an ordinary Linux build.
    for (const char* s : { "x86_64-linux-gnu", "x86_64-linux-musl",
                           "aarch64-macos", "x86_64-windows-gnu" }) {
        expect(!(resolve(s).has_value())) << s;
    }
}};

UTest unknown_bare_metal_triple_is_not_invented{"FreestandingTarget/UnknownBareMetalTripleIsNotInvented", [] {
    // Parses as freestanding, but mcpp has no ISA profile for it. Returning a
    // Spec here would mean guessing an -march, and a wrong -march produces an
    // object file that links and then executes garbage.
    auto t = mcpp::toolchain::triple::parse("arm-none-eabi");
    expect(fatal(t.has_value()));
    expect(t->is_freestanding());
    expect(!(resolve(*t).has_value()));
}};

UTest compile_flags_carry_the_isa_and_freestanding{"FreestandingTarget/CompileFlagsCarryTheIsaAndFreestanding", [] {
    auto s = resolve("riscv64-none-elf");
    expect(fatal(s.has_value()));
    auto fl = compile_flags(*s);
    auto has = [&](std::string_view f) {
        return std::ranges::find(fl, f) != fl.end();
    };
    expect(bool(has("-march=rv64gc")));
    expect(bool(has("-mabi=lp64d")));
    expect(bool(has("-mcmodel=medany")));
    // -ffreestanding is a COMPILE flag, not a link one: it changes what the
    // compiler may assume about the library, and that has to hold for every
    // TU including a dependency's.
    expect(bool(has("-ffreestanding")));
    // The toolchain's libc++ headers are the HOST's: `#include <stdio.h>`
    // resolves to libc++'s wrapper, which opens a `__config_site` generated
    // for the host and absent here. A target-side C++ library reaches a
    // consumer as a MODULE, never as an include path.
    expect(bool(has("-nostdinc++")));
}};

// A ROW A PLATFORM DEFINES, WITH AN OPERATING SYSTEM UNDER IT: any column that says something to the compiler is its
// description (2026.12.31.2). `flags` and `code-model` without `march` were dropped and nothing said so.
UTest a_defined_rows_flags_need_no_march{"FreestandingTarget/ADefinedRowsFlagsNeedNoMarch", [] {
    namespace tg = mcpp::toolchain::target;
    tg::DefinitionSet set;
    set.source = "test:a-defined-rows-flags";
    for (auto [os, flag] : { std::pair{"toyflags", "-D__WINT_TYPE__=unsigned int"}, {"toyplain", ""} }) {
        tg::Row r{};
        r.triple       = set.keep(std::format("x86_64-{}", os));
        r.arch         = set.keep("x86_64");
        r.os           = set.keep(os);
        r.objectFormat = set.keep("elf");
        r.execution    = set.keep(os);
        r.defined      = true;
        if (*flag) r.flags = set.keep(std::vector<std::string>{flag});
        set.rows.push_back(r);
    }
    tg::define(std::move(set));
    expect(eq(hosted_row_words("x86_64-toyflags"), std::vector<std::string>{"-D__WINT_TYPE__=unsigned int"}));
    expect(hosted_row_words("x86_64-toyplain").empty());
    expect(hosted_row_words("x86_64-linux-gnu").empty());
    expect(hosted_row_words("riscv64-none-elf").empty()) << "a bare-metal row's words come with the engine's convention";
}};

// One flag is one word of the command, whatever it holds.
UTest a_flag_with_a_blank_is_one_word{"FreestandingTarget/AFlagWithABlankIsOneWord", [] {
    auto s = resolve("riscv64-none-elf");
    expect(fatal(s.has_value()));
    static constexpr std::string_view two[] = { "-D__WINT_TYPE__=unsigned int" };
    s->extra = two;
    const auto quoted = [](std::string_view w) { return w.contains(' ') ? std::format("'{}'", w) : std::string(w); };
    expect(compile_prefix(*s, quoted).contains(" '-D__WINT_TYPE__=unsigned int' "));
    expect(link_flags(*s, {}, [](const std::filesystem::path& p) { return p.string(); }, quoted).contains(" '-D__WINT_TYPE__=unsigned int' "));
}};

// ── the link line ───────────────────────────────────────────────────────────

UTest carries_target_selection_and_refuses_the_hosted_world{"FreestandingLink/CarriesTargetSelectionAndRefusesTheHostedWorld", [] {
    auto s = resolve("riscv64-none-elf");
    expect(fatal(s.has_value()));
    LinkInputs in;
    in.lld = "/payload/bin/ld.lld";
    auto line = link_flags(*s, in, [](const std::filesystem::path& p) {
        return p.string();
    }, as_is);

    // --target is the load-bearing one: clang is ONE binary for every target,
    // so without it the link silently produces host objects.
    expect(ne(line.find("--target=riscv64-none-elf"), std::string::npos));
    expect(ne(line.find("-nostdlib"), std::string::npos));
    expect(ne(line.find("-nostartfiles"), std::string::npos));
    expect(ne(line.find("-static"), std::string::npos));
}};

UTest addresses_the_linker_by_path_not_by_name{"FreestandingLink/AddressesTheLinkerByPathNotByName", [] {
    auto s = resolve("riscv64-none-elf");
    expect(fatal(s.has_value()));
    LinkInputs in;
    in.lld = "/payload/bin/ld.lld";
    auto line = link_flags(*s, in, [](const std::filesystem::path& p) {
        return p.string();
    }, as_is);
    // `-fuse-ld=lld` resolves through PATH and finds GNU ld on any machine
    // with binutils earlier on it, which then dies with "unrecognised
    // emulation mode: elf64lriscv". Reproduced 2026-08-19.
    expect(ne(line.find("-fuse-ld=/payload/bin/ld.lld"), std::string::npos));
    expect(eq(line.find("-fuse-ld=lld "), std::string::npos));
}};

UTest linker_script_only_when_one_is_supplied{"FreestandingLink/LinkerScriptOnlyWhenOneIsSupplied", [] {
    auto s = resolve("riscv64-none-elf");
    expect(fatal(s.has_value()));
    auto esc = [](const std::filesystem::path& p) { return p.string(); };

    LinkInputs none;
    expect(eq(link_flags(*s, none, esc, as_is).find(" -T "), std::string::npos));

    LinkInputs with;
    with.linkerScript = "/board/link.ld";
    expect(ne(link_flags(*s, with, esc, as_is).find(" -T /board/link.ld"), std::string::npos));
}};

UTest lld_is_identified_by_its_own_version_output{"FreestandingLink/LldIsIdentifiedByItsOwnVersionOutput", [] {
    // By output, not by filename — the filename is exactly what was wrong in
    // the failure this guards.
    expect(version_output_is_lld("LLD 22.1.8 (compatible with GNU linkers)"));
    expect(!(version_output_is_lld("GNU ld (GNU Binutils for Ubuntu) 2.42")));
}};

// ── the runner ──────────────────────────────────────────────────────────────

UTest appends_the_artifact_when_no_placeholder{"FreestandingRunner/AppendsTheArtifactWhenNoPlaceholder", [] {
    std::vector<std::string> tmpl{ "qemu-system-riscv64", "-machine", "virt",
                                   "-kernel" };
    auto argv = expand(tmpl, "/build/firmware");
    expect(fatal(eq(argv.size(), 5u)));
    expect(eq(argv.front(), "qemu-system-riscv64"));
    expect(eq(argv.back(), "/build/firmware"));
}};

UTest substitutes_the_placeholder_in_place{"FreestandingRunner/SubstitutesThePlaceholderInPlace", [] {
    // The emulator that wants the image in the middle rather than at the end.
    std::vector<std::string> tmpl{ "runner", "--image={}", "--verbose" };
    auto argv = expand(tmpl, "/build/firmware");
    expect(fatal(eq(argv.size(), 3u)));
    expect(eq(argv[1], "--image=/build/firmware"));
    expect(eq(argv[2], "--verbose"));   // nothing appended when substituted
}};

UTest the_missing_runner_message_names_the_key_and_the_triple{"FreestandingRunner/TheMissingRunnerMessageNamesTheKeyAndTheTriple", [] {
    // The user has just been told the build succeeded and the run did not; the
    // gap between those two is the whole content of the message, so it has to
    // carry something pasteable.
    auto msg = no_runner_message("riscv64-none-elf");
    expect(ne(msg.find("[target.riscv64-none-elf]"), std::string::npos));
    expect(ne(msg.find("runner = ["), std::string::npos));
    expect(ne(msg.find("board-support package"), std::string::npos));
}};

// ── `[xlings] deps` → payload directory ─────────────────────────────────────
//
// The channel a board-support package uses to find the libc payload it
// declared. An INTERFACE rather than a naming convention: a build.mcpp that
// reconstructed `<home>/data/xpkgs/<ns>-x-<name>/<version>` would be coupled
// to store internals mcpp is free to change.

UTest parses_every_spelling_a_manifest_may_write{"XpkgRef/ParsesEverySpellingAManifestMayWrite", [] {
    using mcpp::provider::xlings::paths::parse_xpkg_ref;

    auto full = parse_xpkg_ref("xim:picolibc-riscv@1.8.12");
    expect(eq(full.ns, "xim"));
    expect(eq(full.name, "picolibc-riscv"));
    expect(eq(full.version, "1.8.12"));

    // No namespace: the manifest's default, spelled once in the parser rather
    // than at each call site.
    auto bare = parse_xpkg_ref("ninja");
    expect(eq(bare.ns, "xim"));
    expect(eq(bare.name, "ninja"));
    expect(bare.version.empty());

    // A non-xim namespace is ordinary, not exotic: `local:` is what a package
    // under development resolves to.
    auto local = parse_xpkg_ref("local:qemu-riscv@9.2.4-1");
    expect(eq(local.ns, "local"));
    expect(eq(local.name, "qemu-riscv"));
    expect(eq(local.version, "9.2.4-1"));
}};

UTest a_pinned_ref_resolves_to_that_version_or_to_nothing{"XpkgPayload/APinnedRefResolvesToThatVersionOrToNothing", [] {
    namespace xp = mcpp::provider::xlings::paths;
    auto base = std::filesystem::temp_directory_path()
              / std::format("mcpp-xpkg-test-{}", mcpplibs::os::process::self()->id);
    std::filesystem::remove_all(base);
    std::filesystem::create_directories(base / "xim-x-demo" / "1.0.0");
    std::filesystem::create_directories(base / "xim-x-demo" / "2.0.0");

    // The whole point: asking for 1.0.0 and silently getting 2.0.0 is an
    // answer only discovered later, in the artifact.
    auto pinned = xp::xpkg_payload_at(base, xp::parse_xpkg_ref("xim:demo@1.0.0"));
    expect(fatal(pinned.has_value()));
    expect(eq(pinned->filename(), "1.0.0"));

    expect(!(xp::xpkg_payload_at(base, xp::parse_xpkg_ref("xim:demo@9.9.9"))
                     .has_value()));

    std::filesystem::remove_all(base);
}};

UTest a_release_of_another_platform_says_it_after_the_version{"XpkgPayload/AReleaseOfAnotherPlatformSaysItAfterTheVersion", [] {
    // SPEC-013 §4.3: a package of sources is asked for by the table mcpp reads, which is this machine's own where its
    // system starts programs; of another platform the same word names the request and the payload's directory.
    namespace platform = mcpp::toolchain::platform;
    const std::string own(platform::xpkg_platform());
    expect(eq(mcpp::provider::layout().source_release("1.2.3"), std::string("1.2.3")));
    expect(eq(mcpp::provider::xlings::inprocess::release_of("1.2.3", own), std::string("1.2.3")));
    expect(eq(mcpp::provider::xlings::inprocess::release_of("1.2.3", "openkal"), std::string("1.2.3+openkal")));
}};

// ONE VERSION IN TWO RELEASES (xlings 2027.1). The grammar reads `1.0.0` and another platform's `1.0.0+openkal` as one
// version, so the order of the directory chose between them; the machine's own release is taken.
UTest the_machines_own_release_is_taken_before_anothers{"XpkgPayload/TheMachinesOwnReleaseIsTakenBeforeAnothers", [] {
    namespace xp = mcpp::provider::xlings::paths;
    using Versions = std::vector<std::string>;
    const auto pick = [](const Versions& installed, std::string_view request) {
        return xp::pick_release("xim-x-demo", installed, request).value_or("");
    };
    const Versions ownFirst{"1.0.0", "1.0.0+openkal"}, ownLast{"1.0.0+openkal", "1.0.0"};
    for (std::string_view request : {"1.0.0", "1.0", "", ">=1.0"}) {
        expect(eq(pick(ownFirst, request), std::string("1.0.0"))) << request;
        expect(eq(pick(ownLast, request), std::string("1.0.0"))) << request;
    }
    // Asked for by name, or the only one there: another platform's.
    expect(eq(pick(ownFirst, "1.0.0+openkal"), std::string("1.0.0+openkal")));
    expect(eq(pick(Versions{"1.0.0+openkal"}, "1.0.0"), std::string("1.0.0+openkal")));
    // A `+` suffix that is no platform is the version's own (a JDK's `25.0.4+7`).
    expect(eq(pick(Versions{"25.0.3+openkal", "25.0.4+7"}, "25"), std::string("25.0.4+7")));

    auto base = std::filesystem::temp_directory_path()
              / std::format("mcpp-xpkg-test-releases-{}", mcpplibs::os::process::self()->id);
    std::filesystem::remove_all(base);
    for (auto v : { "1.0.0+openkal", "1.0.0" })
        std::filesystem::create_directories(base / "xim-x-demo" / v);
    auto found = xp::xpkg_payload_at(base, xp::parse_xpkg_ref("xim:demo@1.0"));
    expect(fatal(found.has_value()));
    expect(eq(found->filename(), "1.0.0"));
    std::filesystem::remove_all(base);
}};

UTest an_unpinned_ref_takes_the_highest_version_numerically{"XpkgPayload/AnUnpinnedRefTakesTheHighestVersionNumerically", [] {
    namespace xp = mcpp::provider::xlings::paths;
    auto base = std::filesystem::temp_directory_path()
              / std::format("mcpp-xpkg-test2-{}", mcpplibs::os::process::self()->id);
    std::filesystem::remove_all(base);
    for (auto v : { "0.4.2", "0.4.9", "0.4.11" })
        std::filesystem::create_directories(base / "xim-x-demo" / v);

    // A plain string sort answers 0.4.9; picking the wrong payload is silent.
    auto latest = xp::xpkg_payload_at(base, xp::parse_xpkg_ref("demo"));
    expect(fatal(latest.has_value()));
    expect(eq(latest->filename(), "0.4.11"));

    std::filesystem::remove_all(base);
}};

// A CONSTRAINT IN THE VERSION POSITION IS A CONSTRAINT, NOT A DIRECTORY NAME.
//
// The address grammar has accepted `>=8.5.0` all along and xlings resolves one
// when it installs, but this lookup compared the whole position against a
// directory name -- so a range installed a payload and then reported that
// nothing was installed. That is what made a rule package unable to state a
// floor: it declared `>=8.5.0`, got it, and `xpkg_dir` answered "".
UTest a_constrained_ref_takes_the_highest_installed_version_satisfying_it{"XpkgPayload/AConstrainedRefTakesTheHighestInstalledVersionSatisfyingIt", [] {
    namespace xp = mcpp::provider::xlings::paths;
    auto base = std::filesystem::temp_directory_path()
              / std::format("mcpp-xpkg-test3-{}", mcpplibs::os::process::self()->id);
    std::filesystem::remove_all(base);
    for (auto v : { "8.0.0", "8.5.0", "8.7.1" })
        std::filesystem::create_directories(base / "xim-x-demo" / v);

    auto floor = xp::xpkg_payload_at(base, xp::parse_xpkg_ref("xim:demo@>=8.5.0"));
    expect(fatal(floor.has_value()));
    expect(eq(floor->filename(), "8.7.1"));

    // Bounded on both sides, so the highest is NOT the answer -- a test that
    // only used a lower bound would pass on an implementation that ignored the
    // requirement and took the newest. Spelled the way xlings reads a
    // conjunction (space-separated), because xlings is what resolved it.
    auto ranged = xp::xpkg_payload_at(base, xp::parse_xpkg_ref("xim:demo@>=8.0.0 <8.7.0"));
    expect(fatal(ranged.has_value()));
    expect(eq(ranged->filename(), "8.5.0"));

    // Unsatisfiable is absent, not "the closest one".
    expect(!(xp::xpkg_payload_at(base, xp::parse_xpkg_ref("xim:demo@>=9.0.0"))
                     .has_value()));

    // AND AN EXACT PIN STILL MEANS EXACTLY THAT. The constrained path must not
    // capture a pinned-and-absent request: 8.6.0 is missing and 8.7.1 is right
    // there, and answering with it is the failure the pin exists to prevent.
    expect(!(xp::xpkg_payload_at(base, xp::parse_xpkg_ref("xim:demo@8.6.0"))
                     .has_value()));

    std::filesystem::remove_all(base);
}};

// An installed version whose directory name is not a SemVer is addressable by
// its exact spelling. `8.0.RC1` is a real CANN version.
UTest an_unparseable_version_is_still_addressable_exactly{"XpkgPayload/AnUnparseableVersionIsStillAddressableExactly", [] {
    namespace xp = mcpp::provider::xlings::paths;
    auto base = std::filesystem::temp_directory_path()
              / std::format("mcpp-xpkg-test4-{}", mcpplibs::os::process::self()->id);
    std::filesystem::remove_all(base);
    std::filesystem::create_directories(base / "xim-x-demo" / "8.0.RC1");

    auto exact = xp::xpkg_payload_at(base, xp::parse_xpkg_ref("xim:demo@8.0.RC1"));
    expect(fatal(exact.has_value()));
    expect(eq(exact->filename(), "8.0.RC1"));

    // xlings' grammar reads it as 8, 0, RC, 1, so a range can test it, and the
    // lookup answers what xlings selected. A key with no numeric segment at
    // all is a name, and a name never answers a range.
    auto ranged = xp::xpkg_payload_at(base, xp::parse_xpkg_ref("xim:demo@>=1.0"));
    expect(fatal(ranged.has_value()));
    expect(eq(ranged->filename(), "8.0.RC1"));
    std::filesystem::create_directories(base / "xim-x-named" / "nightly");
    expect(!(xp::xpkg_payload_at(base, xp::parse_xpkg_ref("xim:named@>=1.0"))
                     .has_value()));

    std::filesystem::remove_all(base);
}};

// A BARE VERSION MEANS WHAT XLINGS MEANT BY IT (#712). The address
// `libglvnd@1.7` installed `1.7.0.1`: one or two segments are a prefix range,
// three or more are written-prefix equality, and a fourth segment is an
// ordinary version. The lookup answered "" for every one of these before.
UTest a_bare_version_selects_what_xlings_selected{"XpkgPayload/ABareVersionSelectsWhatXlingsSelected", [] {
    namespace xp = mcpp::provider::xlings::paths;
    auto base = std::filesystem::temp_directory_path()
              / std::format("mcpp-xpkg-test5-{}", mcpplibs::os::process::self()->id);
    std::filesystem::remove_all(base);
    for (auto v : { "1.7.0.1", "1.2.0", "1.2.5", "1.3.0", "12.9.1.4", "12.9.10" })
        std::filesystem::create_directories(base / "xim-x-demo" / v);

    auto pick = [&](std::string_view ver) -> std::string {
        auto p = xp::xpkg_payload_at(base,
            xp::parse_xpkg_ref(std::format("xim:demo@{}", ver)));
        return p ? p->filename().string() : std::string{};
    };
    expect(eq(pick("1.7"), "1.7.0.1"));   // prefix range [1.7, 1.8)
    expect(eq(pick("1.7.0"), "1.7.0.1"));   // written prefix 1.7.0
    expect(eq(pick("1.2"), "1.2.5"));     // the highest 1.2.x, never 1.3
    expect(eq(pick("1.2.0"), "1.2.0"));     // three segments: 1.2.0 exactly
    expect(eq(pick("12.9.1"), "12.9.1.4"));  // not 12.9.10
    expect(eq(pick("1"), "1.7.0.1"));   // [1, 2)
    expect(eq(pick("1.2.4"), ""));          // absent is absent
    expect(eq(pick("1.8.12"), ""));          // never slides to a later minor

    std::filesystem::remove_all(base);
}};

// The revision xlings recorded for a payload (openxlings/xlings#620): the
// field when present, 0 for a record that predates it, and nothing at all when
// there is no record -- which is the case mcpp judges by its marker alone.
UTest installed_revision_reads_the_xlings_record{"XpkgPayload/InstalledRevisionReadsTheXlingsRecord", [] {
    namespace xp = mcpp::provider::xlings::paths;
    auto dir = std::filesystem::temp_directory_path()
             / std::format("mcpp-xpkg-rev-{}", mcpplibs::os::process::self()->id);
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    expect(!(xp::installed_revision(dir).has_value()));
    std::ofstream(dir / ".xpkg-install.json") << R"({"os":"linux","version":"2.44.3"})";
    expect(eq(xp::installed_revision(dir), 0));
    std::ofstream(dir / ".xpkg-install.json") << R"({"version":"2.44.3","revision":1})";
    expect(eq(xp::installed_revision(dir), 1));
    std::filesystem::remove_all(dir);
}};

UTest both_spellings_are_derived_from_one_sanitizer{"XpkgEnvVar/BothSpellingsAreDerivedFromOneSanitizer", [] {
    using mcpp::build::xpkg_env_var;
    // The two sides of the channel must agree; drifting apart would make the
    // interface answer "" for a package that is right there.
    expect(eq(xpkg_env_var("xim", "picolibc-riscv"), "MCPP_XPKG_XIM_PICOLIBC_RISCV_DIR"));
    expect(eq(xpkg_env_var("", "picolibc-riscv"), "MCPP_XPKG_PICOLIBC_RISCV_DIR"));
}};

// ── the target owns its C library ───────────────────────────────────────────

UTest bare_metal_rows_name_their_sysroot{"FreestandingTarget/BareMetalRowsNameTheirSysroot", [] {
    // The axis that stops every bare-metal PACKAGE from naming a libc.
    // Before it, a board-support package and a standard-library subset each
    // had to carry `[xlings] deps = ["xim:picolibc-riscv@..."]`, which bound
    // both to one libc, one ISA and one version of each — none of which is a
    // property of either package.
    for (const char* s : { "riscv64-none-elf", "riscv32-none-elf" }) {
        auto* k = mcpp::toolchain::triple::find_known_target(
            *mcpp::toolchain::triple::parse(s));
        expect(fatal(ne(k, nullptr))) << s;
        expect(!(k->sysroot.empty())) << s;
        // Same spelling the install channel takes, so the two cannot drift.
        expect(k->sysroot.starts_with("xim:")) << s;
    }
}};

UTest hosted_rows_name_none{"FreestandingTarget/HostedRowsNameNone", [] {
    // A hosted target's libc comes with the compiler payload or through the
    // runtime binding. Naming one here would resolve a second copy.
    for (const char* s : { "x86_64-linux-gnu", "x86_64-linux-musl",
                           "aarch64-macos", "x86_64-windows-gnu" }) {
        auto* k = mcpp::toolchain::triple::find_known_target(
            *mcpp::toolchain::triple::parse(s));
        expect(fatal(ne(k, nullptr))) << s;
        expect(k->sysroot.empty()) << s;
    }
}};

// ── whole-graph properties ──────────────────────────────────────────────────

UTest exceptions_and_rtti_are_off_for_the_whole_graph{"FreestandingFlags/ExceptionsAndRttiAreOffForTheWholeGraph", [] {
    auto spec = resolve("riscv64-none-elf");
    expect(fatal(spec.has_value()));
    auto f = compile_flags(*spec);
    // These live with the TARGET, not in a project's cxxflags, because a
    // BMI records them: a dependency compiled with exceptions cannot be
    // imported by a TU without them, and clang reports that as a .pcm
    // "configuration mismatch" rather than as a flag disagreement.
    expect(std::ranges::find(f, "-fno-exceptions") != f.end());
    expect(std::ranges::find(f, "-fno-rtti") != f.end());
    // The company they keep — same argument, already shipped.
    expect(std::ranges::find(f, "-ffreestanding") != f.end());
    expect(std::ranges::find(f, "-nostdinc++") != f.end());
}};

UTest hosted_targets_get_none_of_this{"FreestandingFlags/HostedTargetsGetNoneOfThis", [] {
    // The flags are a property of a freestanding triple, and the cache key
    // reads them through the same resolve(). A hosted target must produce no
    // Spec, or every hosted key would move for no reason.
    expect(!(resolve("x86_64-linux-gnu").has_value()));
}};

// ── engine floor: a package that needs a newer mcpp ─────────────────────────

UTest recognises_all_three_frontend_spellings{"BuildProgramCompatHint/RecognisesAllThreeFrontendSpellings", [] {
    using mcpp::build::mentions_missing_mcpp_api;
    // Measured, not assumed: `if constexpr (requires { mcpp::runner("x"); })`
    // is a HARD ERROR when the name is absent, so a package cannot probe for a
    // newer API in-language. The compiler's error IS the compat channel, and
    // these are the three ways it arrives.
    expect(bool(mentions_missing_mcpp_api(
        "build.mcpp:57:11: error: 'runner' is not a member of 'mcpp'")));          // gcc
    expect(bool(mentions_missing_mcpp_api(
        "build.mcpp:57:11: error: no member named 'runner' in namespace 'mcpp'")));// clang
    expect(bool(mentions_missing_mcpp_api(
        "build.mcpp(57): error C2039: 'runner': is not a member of 'mcpp'")));     // cl.exe
}};

UTest stays_off_failures_that_are_not_about_our_api{"BuildProgramCompatHint/StaysOffFailuresThatAreNotAboutOurApi", [] {
    using mcpp::build::mentions_missing_mcpp_api;
    // The hint says "your mcpp may be too old". Attaching that to an ordinary
    // compile error would send the reader to the wrong place, so the match is
    // anchored on OUR namespace — a package's own missing symbol names its own.
    expect(!mentions_missing_mcpp_api(
        "build.mcpp:12:5: error: 'runner' is not a member of 'board'"));
    expect(!mentions_missing_mcpp_api(
        "build.mcpp:3:1: error: expected ';' after top level declarator"));
    expect(!mentions_missing_mcpp_api(
        "build.mcpp:9:9: error: use of undeclared identifier 'mcpp_runner'"));
}};

// ── artifact set ───────────────────────────────────────────────────────────

UTest size_output_is_parsed_not_passed_through{"FreestandingArtifacts/SizeOutputIsParsedNotPassedThrough", [] {
    // Parsed so the printed shape is mcpp's, not the tool's: llvm-size and GNU
    // size differ in their headers, and a build whose output changed
    // appearance with the toolchain would be reporting the tool, not the size.
    auto s = parse_size_output(
        "   text\t   data\t    bss\t    dec\t    hex\tfilename\n"
        "   8836\t     80\t   5668\t  14584\t   38f8\tfirmware\n");
    expect(fatal(s.has_value()));
    expect(eq(s->text, 8836));
    expect(eq(s->data, 80));
    expect(eq(s->bss, 5668));
    // The number that decides whether the image fits.
    expect(eq(size_total(*s), 14584));
}};

UTest malformed_size_output_is_not_guessed_at{"FreestandingArtifacts/MalformedSizeOutputIsNotGuessedAt", [] {
    // An informational line has no standing to invent numbers.
    expect(!(parse_size_output("").has_value()));
    expect(!(parse_size_output("size: cannot open 'x'\n").has_value()));
}};

UTest map_flag_names_the_artifact{"FreestandingArtifacts/MapFlagNamesTheArtifact", [] {
    auto f = map_flag("/build/bin/firmware",
                      [](const std::filesystem::path& p) { return p.string(); });
    expect(eq(f, " -Wl,-Map=/build/bin/firmware.map"));
}};

UTest objcopy_only_resolves_for_a_bare_metal_target{"FreestandingArtifacts/ObjcopyOnlyResolvesForABareMetalTarget", [] {
    // A hosted binary is loaded by a loader that wants the ELF, so there is
    // nothing to convert — and resolving a tool for it would put an edge in
    // every hosted graph.
    expect(resolve_objcopy("/payload/bin/clang++", "x86_64-linux-gnu").empty());
    // (The bare-metal case needs a real payload on disk, so it is asserted by
    // tests/e2e/130 instead: the artifact set has to actually appear.)
}};

// ── aarch64-none-elf: the second bare-metal architecture ────────────────────
//
// THESE ASSERT THE TWO VALUES THAT WOULD HAVE BEEN WRONG IF THE ROW HAD BEEN
// FILLED IN BY ANALOGY WITH THE RISC-V ROWS ABOVE IT.
//
// `-mabi` is the first. RISC-V spells its ABI as a data model (`lp64d`,
// `ilp32`), and aarch64's LP64 data model makes `lp64` the obvious entry — which
// clang rejects outright: `error: unknown target ABI 'lp64'`. aarch64's `-mabi`
// names a procedure call standard, and `aapcs` is the only value it takes here.
// Measured before the row was written rather than after it failed.
//
// The code model is the second. `medany` exists on the RISC-V rows because the
// default assumes the low 2GiB and bare-metal RISC-V runs at 0x80000000;
// aarch64's `small` already addresses +/-4GiB PC-relative, which covers any
// single image wherever a linker script places it.
UTest aarch64_uses_the_procedure_call_standard_not_a_data_model{"FreestandingTarget/Aarch64UsesTheProcedureCallStandardNotADataModel", [] {
    auto t = mcpp::toolchain::triple::parse("aarch64-none-elf");
    expect(fatal(t.has_value()));
    auto s = mcpp::freestanding::resolve(t->str());
    expect(fatal(s.has_value()));
    expect(eq(s->mabi, "aapcs"));
    expect(ne(s->mabi, "lp64"));
    expect(eq(s->march, "armv8-a"));
    expect(eq(s->mcmodel, "small"));
}};

// The row resolves no C library, which is what makes it the zero-libc tier: the
// first consumer of this target is a layer of machine mechanism that references
// no C library symbol, and there is no aarch64 picolibc in the index to resolve
// even if it wanted one.
UTest aarch64_resolves_no_c_library{"FreestandingTarget/Aarch64ResolvesNoCLibrary", [] {
    auto t = mcpp::toolchain::triple::parse("aarch64-none-elf");
    expect(fatal(t.has_value()));
    expect(mcpp::toolchain::triple::effective_sysroot(*t, nullptr).empty());

    // The other side: a project may still ASK for one, and the override is
    // what carries the request. An empty column means "nothing by default", not
    // "nothing is possible".
    const std::string want = "xim:some-aarch64-libc@1.0";
    expect(eq(mcpp::toolchain::triple::effective_sysroot(*t, &want), want));
}};

// THIS TEST USED TO ASSERT THE OPPOSITE, AND IT WAS RIGHT UNTIL 2026-08-21.
//
// The libdir column names the sub-directory of a MULTILIB C library, and the
// aarch64 and x86_64 rows had none in the index to point into — so an empty
// column asserted something true, and a consumer reading it would have been
// reading a value nothing could check.
//
// `xim:picolibc-aarch64` and `xim:picolibc-x86` now exist, and their payloads
// use picolibc's own `<march>/<mabi>` convention. Measured with the column
// still empty: a project declaring
// `[target.aarch64-none-elf] sysroot = "xim:picolibc-aarch64@1.8.12"` got
// `'stdio.h' file not found` while the package sat installed and correct.
//
// The values below are a CROSS-REPOSITORY fact: they must match the
// directory layout those two packages ship. `xim-pkgindex`'s
// `.agents/tools/build-baremetal-sysroot.sh` produces them from the same
// march/mabi pair this table carries, so the two cannot drift silently — but
// they are named here so a reader knows where the other half lives.
UTest multilib_directories_match_the_index_payloads{"FreestandingTarget/MultilibDirectoriesMatchTheIndexPayloads", [] {
    auto a = mcpp::freestanding::resolve("aarch64-none-elf");
    expect(fatal(a.has_value()));
    expect(eq(a->libdir, "armv8-a/aapcs"));
    // The directory is the march/mabi pair, so it cannot disagree with the
    // flags the same row produces.
    expect(eq(a->libdir, std::string(a->march) + "/" + std::string(a->mabi)));

    auto x = mcpp::freestanding::resolve("x86_64-none-elf");
    expect(fatal(x.has_value()));
    expect(eq(x->libdir, "x86-64/sysv"));
    expect(eq(x->libdir, std::string(x->march) + "/" + std::string(x->mabi)));

    // Filling this column does NOT give those targets a C library by
    // default. It is consulted only once a sysroot has been RESOLVED, and the
    // target table still binds none for these two rows — the zero-libc tier
    // stays the default and the package stays opt-in.
    auto t = mcpp::toolchain::triple::parse("aarch64-none-elf");
    expect(fatal(t.has_value()));
    expect(mcpp::toolchain::triple::effective_sysroot(*t, nullptr).empty());
}};

// ── The two tables keyed on the same triple must agree ───────────────────────
//
// A BARE-METAL TARGET IS DESCRIBED TWICE, IN TWO FILES, AND NOTHING WAS
// CHECKING THAT THE TWO DESCRIPTIONS COVER THE SAME ROWS.
//
// `kKnownTargets` (toolchain/triple.cppm) says a row exists, which tier it is
// in and what supplies its C library. `kTable` (freestanding/target.cppm) says
// what its ISA profile is and how its link is driven. A row present in the
// first and absent from the second parses, resolves a toolchain, and fails
// somewhere inside code generation with a message about flags rather than
// about a missing row. The reverse — present in the second, absent from the
// first — is dead data that reads as support.
//
// The check is possible only because both are compile-time tables with a
// single read point each. It costs fifteen lines and removes an entire class
// of "added a target, forgot half of it".
UTest every_bare_row_in_the_target_table_has_an_isa_profile{"FreestandingTarget/EveryBareRowInTheTargetTableHasAnIsaProfile", [] {
    for (const auto& info : mcpp::toolchain::triple::known_targets()) {
        if (info.note != "bare") continue;
        auto t = mcpp::toolchain::triple::parse(info.canonical);
        expect(fatal(t.has_value())) << info.canonical;
        expect(mcpp::freestanding::resolve(*t).has_value())
            << info.canonical
            << " is a bare row in kKnownTargets with no row in freestanding::kTable";
    }
}};

UTest every_isa_profile_has_a_bare_row_in_the_target_table{"FreestandingTarget/EveryIsaProfileHasABareRowInTheTargetTable", [] {
    for (const auto& spec : mcpp::freestanding::known()) {
        auto t = mcpp::toolchain::triple::parse(spec.triple);
        expect(fatal(t.has_value())) << spec.triple;
        const auto* info = mcpp::toolchain::triple::find_known_target(*t);
        expect(fatal(ne(info, nullptr)))
            << spec.triple << " has an ISA profile but no row in kKnownTargets";
        expect(eq(info->note, "bare"))
            << spec.triple << " has an ISA profile but is not marked bare";
    }
}};

// ── Cortex-M ────────────────────────────────────────────────────────────────
//
// THESE ARE RULES OVER THE TABLE, WHICH IS THE ONLY PLACE THEY CAN BE
// STATED. The e2e boots four M-profile images and measures instruction counts,
// but it can only speak about the rows it happens to exercise. A rule quantified
// over every row is what stops the eighth one from being added wrong, and the
// property it protects is invisible in a build: a soft-float row that reaches
// the FPU compiles, links, and faults on real silicon.

namespace {
// EVERY 32-BIT ARM ROW, NOT ONLY THE M-PROFILE ONES. The first version of
// this predicate was `starts_with("thumb")` — a SPELLING rather than the
// property the rule is about. When `armv7a-none-eabi` was added, the rule
// applied to it and this test did not, silently: the loop simply skipped the
// new rows and every assertion still passed. The property is "32-bit ARM with
// a float-ABI suffix", and both spellings have it.
bool is_arm32(std::string_view triple) {
    return triple.starts_with("thumb") || triple.starts_with("armv");
}
bool has_flag(const mcpp::freestanding::Spec& s, std::string_view f) {
    for (auto e : s.extra) if (e == f) return true;
    return false;
}
}  // namespace

// The pair that the float-ABI suffix does NOT settle on its own. clang reads
// `eabi`/`eabihf` and sets `-mfloat-abi` accordingly, but the ABI governs how
// floats cross a call boundary, not whether the compiler may use the FPU inside
// one — and `thumbv7em` implies an FPU. Measured on llvm 22.1.8: without
// `-mfpu=none` the soft row emits `vmul.f32`.
UTest soft_float_arm32_rows_disable_the_fpu{"FreestandingTarget/SoftFloatArm32RowsDisableTheFpu", [] {
    int soft = 0, hard = 0;
    for (const auto& spec : mcpp::freestanding::known()) {
        if (!is_arm32(spec.triple)) continue;
        if (spec.triple.ends_with("-eabihf")) {
            ++hard;
            expect(!has_flag(spec, "-mfpu=none"))
                << spec.triple << " is a hard-float row and must not discard the FPU";
        } else {
            ++soft;
            expect(has_flag(spec, "-mfpu=none"))
                << spec.triple
                << " is a soft-float row without -mfpu=none: it will emit FPU"
                   " instructions that fault on a part with no FPU";
        }
    }
    // A denominator, because a loop that never ran satisfies every EXPECT
    // above. Both halves must be non-empty for the contrast to mean anything.
    expect(gt(soft, 0));
    expect(gt(hard, 0));
    // And the A-profile rows are in the denominator, which is the half a
    // spelling-based predicate lost without failing.
    int a_profile = 0;
    for (const auto& spec : mcpp::freestanding::known())
        if (spec.triple.starts_with("armv")) ++a_profile;
    expect(gt(a_profile, 0));
}};

// 32-bit ARM has no `-mcmodel`, and clang has a BareMetal toolchain for arm so
// its driver reaches `ld.lld` without the x86_64 row's workaround. Both columns
// being empty is what says so; a filled one would be a value nothing checks.
UTest arm32_rows_need_no_code_model_and_no_direct_lld_driving{"FreestandingTarget/Arm32RowsNeedNoCodeModelAndNoDirectLldDriving", [] {
    int rows = 0;
    for (const auto& spec : mcpp::freestanding::known()) {
        if (!is_arm32(spec.triple)) continue;
        ++rows;
        expect(spec.mcmodel.empty()) << spec.triple << " has no -mcmodel axis";
        expect(spec.lldEmulation.empty())
            << spec.triple << " reaches ld.lld through the clang driver";
        expect(eq(spec.mabi, "aapcs")) << spec.triple;
    }
    expect(gt(rows, 0));
}};

// The compile half of `--gc-sections`, which has to hold for EVERY freestanding
// target rather than only the M-profile ones: a dependency's translation units
// carry these flags too, and a project cannot reach those.
UTest every_row_compiles_with_per_function_sections{"FreestandingTarget/EveryRowCompilesWithPerFunctionSections", [] {
    int rows = 0;
    for (const auto& spec : mcpp::freestanding::known()) {
        ++rows;
        auto flags = mcpp::freestanding::compile_flags(spec);
        expect(ne(std::find(flags.begin(), flags.end(), "-ffunction-sections"), flags.end())) << spec.triple;
        expect(ne(std::find(flags.begin(), flags.end(), "-fdata-sections"), flags.end())) << spec.triple;
    }
    expect(gt(rows, 0));
}};

// THE MULTILIB KEY IS NOT `<march>/<mabi>` ON ARM, AND ASSUMING IT WAS
// PRODUCES AN ABI SUBSTITUTION THAT NOTHING REPORTS.
//
// The column names the sub-directory a multilib C library uses. On riscv,
// `<march>/<mabi>` separates every profile because `mabi` there IS the float
// ABI — `lp64d` and `lp64` are different values. On ARM `mabi` names the
// procedure call standard and is `aapcs` for both variants, while the float ABI
// lives in the triple's `eabi`/`eabihf` suffix.
//
// Measured while building `xim:picolibc-arm`: under the sibling convention the
// seven M-profile profiles collapsed into five directories, and
// `armv7e-m/aapcs/libc.a` came out carrying `Tag_ABI_HardFP_use` — the
// hard-float build, where a soft-float program would find it. Nothing failed.
//
// So the assertion is not "libdir is non-empty": it is that the soft and hard
// variants of ONE architecture name DIFFERENT directories, which is the
// property the layout exists to preserve.
UTest arm32_soft_and_hard_variants_name_different_libdirs{"FreestandingTarget/Arm32SoftAndHardVariantsNameDifferentLibdirs", [] {
    std::map<std::string, std::vector<std::string>> byMarch;
    int rows = 0;
    for (const auto& spec : mcpp::freestanding::known()) {
        if (!is_arm32(spec.triple)) continue;
        ++rows;
        expect(!spec.libdir.empty())
            << spec.triple << " has no libdir, so an opt-in sysroot cannot be found";
        byMarch[std::string(spec.march)].push_back(std::string(spec.libdir));
    }
    expect(gt(rows, 0));

    int pairs = 0;
    for (auto const& [march, dirs] : byMarch) {
        if (dirs.size() < 2) continue;
        ++pairs;
        std::set<std::string> distinct(dirs.begin(), dirs.end());
        expect(eq(distinct.size(), dirs.size()))
            << march << " maps " << dirs.size() << " rows onto "
            << distinct.size() << " directories: a soft-float program would "
               "link a hard-float library, silently";
    }
    // A denominator. If no architecture had two rows the loop above would
    // assert nothing, and the property would be untested rather than held.
    expect(gt(pairs, 0)) << "no architecture carries both float ABIs; the check "
                           "above quantified over nothing";
}};
