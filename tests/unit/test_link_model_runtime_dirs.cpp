// An artifact must find every library it needs inside the sandbox — in BOTH
// link modes.
//
// RUNPATH is assembled by two separate paths, CLibMode::Sysroot and
// CLibMode::PayloadFirst, and any given machine only ever takes one of them.
// The compiler's own runtime (libgcc_s.so.1) lives beside the compiler, not in
// the C library, and a produced binary links it whether or not the build ever
// mentions it. gcc's patched specs used to supply that directory; removing the
// specs rewrite therefore has to supply it explicitly — and at first only the
// Sysroot path did.
//
// The consequence was invisible where it was written: on a machine with a host
// toolchain the artifact simply resolved libgcc_s.so.1 from /lib and ran. It
// failed only in a throw-away home on CI, as `error while loading shared
// libraries` with nothing said about what was missing.
//
// Asserted here rather than in e2e on purpose. Which mode an e2e reaches
// depends on whether the machine happens to have a usable sysroot — this one
// does, so an e2e leg written for PayloadFirst quietly ran Sysroot twice and
// passed with the defect in place. The link model takes its mode from its
// input, so a test can name the mode instead of hoping for it.


import std;
import mcpplibs.mtest;
import mcpp.build.flags;
import mcpp.manifest.types;
import mcpp.toolchain.linkmodel;
import mcpp.toolchain.model;

using namespace mcpplibs::mtest;

namespace tc = mcpp::toolchain;

namespace {

void touch(const std::filesystem::path& p) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p) << "x";
}

// A payload tree with a glibc beside a gcc, as xlings lays them out.
struct Payload {
    std::filesystem::path root, compiler, glibcLib, gccLib, sysroot;
    Payload() {
        root = std::filesystem::temp_directory_path()
             / std::format("mcpp_linkmodel_{}", std::random_device{}());
        auto xpkgs = root / "data" / "xpkgs";
        compiler = xpkgs / "xim-x-gcc" / "16.1.0" / "bin" / "g++";
        touch(compiler);
        gccLib = xpkgs / "xim-x-gcc" / "16.1.0" / "lib64";
        touch(gccLib / "libgcc_s.so.1");
        glibcLib = xpkgs / "xim-x-glibc" / "2.39" / "lib64";
        touch(glibcLib / "libc.so.6");
        touch(glibcLib / "ld-linux-x86-64.so.2");
        touch(xpkgs / "xim-x-glibc" / "2.39" / "include" / "features.h");
        sysroot = root / "subos" / "default";
        touch(sysroot / "usr" / "include" / "stdlib.h");
    }
    ~Payload() { std::error_code ec; std::filesystem::remove_all(root, ec); }

    tc::Toolchain toolchain(bool withSysroot) const {
        tc::Toolchain t;
        t.compiler     = tc::CompilerId::GCC;
        t.version      = "16.1.0";
        t.binaryPath   = compiler;
        t.targetTriple = "x86_64-linux-gnu";
        t.runtimeBinding = "glibc@2.39";
        tc::PayloadPaths pp;
        pp.glibcLib     = glibcLib;
        pp.glibcInclude = glibcLib.parent_path() / "include";
        t.base.payload  = pp;
        if (withSysroot) t.base.root = sysroot;
        return t;
    }
};

std::string joined(const tc::ToolchainLinkModel& lm) {
    auto id = [](const std::filesystem::path& p) { return p.string(); };
    std::string s;
    for (auto& tok : lm.link_tokens(id)) { s += tok; s += ' '; }
    return s;
}

UTest payload_first_carries_the_compiler_runtime{"LinkModelRuntimeDirs/PayloadFirstCarriesTheCompilerRuntime", [] {
    Payload p;
    auto lm = tc::resolve_link_model(p.toolchain(/*withSysroot=*/false));
    expect(fatal(eq(lm.mode, tc::CLibMode::PayloadFirst)));
    auto line = joined(lm);
    expect(ne(line.find("-Wl,-rpath," + p.gccLib.string()), std::string::npos))
        << "libgcc_s.so.1 lives here and nothing else will find it:\n" << line;
}};

UTest sysroot_carries_the_compiler_runtime{"LinkModelRuntimeDirs/SysrootCarriesTheCompilerRuntime", [] {
    Payload p;
    auto lm = tc::resolve_link_model(p.toolchain(/*withSysroot=*/true));
    expect(fatal(eq(lm.mode, tc::CLibMode::Sysroot)));
    auto line = joined(lm);
    expect(ne(line.find("-Wl,-rpath," + p.gccLib.string()), std::string::npos))
        << line;
}};

// The C library's own directory, in both modes, for the same reason.
UTest both_modes_carry_the_c_library{"LinkModelRuntimeDirs/BothModesCarryTheCLibrary", [] {
    Payload p;
    for (bool withSysroot : {false, true}) {
        auto line = joined(tc::resolve_link_model(p.toolchain(withSysroot)));
        expect(ne(line.find("-Wl,-rpath," + p.glibcLib.string()), std::string::npos))
            << "withSysroot=" << withSysroot << "\n" << line;
    }
}};

// And the interpreter. A sysroot says where headers live; it says nothing
// about which loader runs the result, and gcc's `*link:` no longer answers.
UTest both_modes_name_the_interpreter{"LinkModelRuntimeDirs/BothModesNameTheInterpreter", [] {
    Payload p;
    for (bool withSysroot : {false, true}) {
        auto line = joined(tc::resolve_link_model(p.toolchain(withSysroot)));
        expect(ne(line.find("--dynamic-linker=" + p.glibcLib.string()), std::string::npos))
            << "withSysroot=" << withSysroot << "\n" << line;
    }
}};

UTest keeps_link_search_transitive_search_and_runtime_search_separate{"LinkIntent/KeepsLinkSearchTransitiveSearchAndRuntimeSearchSeparate", [] {
    mcpp::manifest::LinkIntent intent;
    intent.libraries = {"widget"};
    intent.linkLibraryDirs = {"/contract/link"};
    intent.transitiveNeededDirs = {"/contract/needed"};
    intent.runtimeSearchDirs = {"/contract/run"};
    intent.frameworks = {"WindowKit"};
    intent.deployFiles = {"/contract/bin/widget.dll"};

    auto elf = mcpp::build::render_link_intent_flags(
        intent, mcpp::build::LinkIntentFlavor::Elf);
    expect(ne(elf.find("-L/contract/link"), std::string::npos)) << elf;
    expect(ne(elf.find("-Wl,-rpath-link,/contract/needed"), std::string::npos))
        << elf;
    expect(ne(elf.find("-Wl,-rpath,/contract/run"), std::string::npos)) << elf;
    expect(eq(elf.find("-L/contract/run"), std::string::npos)) << elf;
    expect(eq(elf.find("widget.dll"), std::string::npos)) << elf;

    // The caller that places the run-time search itself (ELF: after `$ORIGIN`) asks for the rest.
    auto elfWithout = mcpp::build::render_link_intent_flags(
        intent, mcpp::build::LinkIntentFlavor::Elf, false);
    expect(ne(elfWithout.find("-L/contract/link"), std::string::npos)) << elfWithout;
    expect(eq(elfWithout.find("/contract/run"), std::string::npos)) << elfWithout;
    expect(eq(mcpp::build::render_runtime_search_dirs(intent, mcpp::build::LinkIntentFlavor::Elf),
              " -Wl,-rpath,/contract/run"));
    expect(eq(mcpp::build::render_runtime_search_dirs(intent, mcpp::build::LinkIntentFlavor::PeMsvc),
              ""));

    auto macho = mcpp::build::render_link_intent_flags(
        intent, mcpp::build::LinkIntentFlavor::MachO);
    expect(ne(macho.find("-Wl,-rpath,/contract/run"), std::string::npos))
        << macho;
    expect(ne(macho.find("-framework WindowKit"), std::string::npos)) << macho;
    expect(eq(macho.find("rpath-link"), std::string::npos)) << macho;

    auto pe = mcpp::build::render_link_intent_flags(
        intent, mcpp::build::LinkIntentFlavor::PeMsvc);
    expect(ne(pe.find("/LIBPATH$:/contract/link"), std::string::npos)) << pe;
    expect(eq(pe.find("rpath"), std::string::npos)) << pe;
    expect(eq(pe.find("/contract/run"), std::string::npos)) << pe;
    expect(eq(pe.find("widget.dll"), std::string::npos)) << pe;
}};

}  // namespace
