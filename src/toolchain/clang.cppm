// mcpp.toolchain.clang - Clang/libc++ compiler behavior.

export module mcpp.toolchain.clang;

import std;
import mcpp.toolchain.model;
import mcpp.run;
import mcpp.toolchain.msvc;

export namespace mcpp::toolchain::clang {

bool matches_version_output(std::string_view firstLineLower,
                            std::string_view fullOutputLower);

// THE TOOLCHAIN'S TREE, the root its driver's answers are held to (design
// 2026-11-27 §3.1.3): the directory a path-named toolchain names, else the
// one above the driver's `bin/`; with the tree its driver resolves to when
// the driver lies inside it (a tree of links). Empty for a toolchain of the
// host (neither managed nor named by path): choosing it is the opt-in to the
// host's files, as for the hermetic link check.
std::vector<std::filesystem::path> tree_roots(const Toolchain& tc);

// The std module source libc++ ships, asked of the driver with `words` (the
// build's target and base; none at identification, where the question is
// the host's) and taken only inside `roots` (design 2026-11-27 §3.1.3). An
// answer outside them is not taken: the next probe is asked, and `rejected`
// gains one line naming the answer and the question.
std::optional<std::filesystem::path> find_libcxx_std_module_source(
    const std::filesystem::path& cxx_binary,
    const mcpp::run::Env& env,
    const std::vector<std::string>& words = {},
    const std::vector<std::filesystem::path>& roots = {},
    std::vector<std::string>* rejected = nullptr);

void enrich_toolchain(Toolchain& tc, const mcpp::run::Env& env);

// The C++ library clang compiles against for the target of `tc`, where no
// package and no paired system supplies another.
std::string_view stdlib_of(const Toolchain& tc);

std::filesystem::path std_bmi_path(const std::filesystem::path& cacheDir);
std::filesystem::path staged_std_bmi_path(const std::filesystem::path& outputDir);

// `crtFlag` (#718): empty off the MSVC ABI; on it, `-fms-runtime-lib=static`
// or `=dll` (`mcpp.toolchain.dialect::msvc_abi_crt_word`), applied to BOTH
// commands below — the precompile step needs it as much as the codegen step
// does, since the CRT choice also selects which `<vcruntime.h>` declarations
// this compile sees.
std::vector<std::string> std_module_build_commands(const Toolchain& tc,
                                                   const std::filesystem::path& cacheDir,
                                                   const std::filesystem::path& bmiPath,
                                                   std::string_view sysrootFlag,
                                                   std::string_view cppStandardFlag,
                                                   std::string_view crtFlag = {});

// What the first of those commands reads beside the library's own files, by path and content; written before it runs.
//
// VISUAL STUDIO'S std MODULE FOR ARM64 (mcpp#1027, UP-18). Its `std.ixx` reaches the UCRT's <malloc.h> in the module's
// purview. Clang makes the builtin `_alloca' a declaration of the module there, and the header's own, `extern "C"' and
// so of the global module, contradicts it: "declaration of '_alloca' in the global module follows declaration in module
// std". On x86-64 the <intrin.h> of the global module fragment has brought <malloc.h> already. An <assert.h> ahead of
// the UCRT's, the first header of that fragment, includes <malloc.h> and then the UCRT's own; no file of Visual Studio
// is changed. Measured on windows-11-arm with clang 23.1.3 and MSVC 14.52.37025.
std::vector<std::pair<std::filesystem::path, std::string>> std_module_files(const Toolchain& tc,
                                                                            const std::filesystem::path& cacheDir);

// `std.compat.cppm` beside the std module source `stdSource`, when it is there.
std::optional<std::filesystem::path> find_libcxx_std_compat_source(const std::filesystem::path& stdSource);

std::filesystem::path std_compat_bmi_path(const std::filesystem::path& cacheDir);
std::filesystem::path staged_std_compat_bmi_path(const std::filesystem::path& outputDir);

std::vector<std::string> std_compat_build_commands(const Toolchain& tc,
                                                    const std::filesystem::path& cacheDir,
                                                    const std::filesystem::path& bmiPath,
                                                    const std::filesystem::path& stdBmiPath,
                                                    std::string_view sysrootFlag,
                                                    std::string_view cppStandardFlag,
                                                    std::string_view crtFlag = {});

// Locate clang-scan-deps in the same bin/ directory as clang++.
std::optional<std::filesystem::path> find_scan_deps(const Toolchain& tc);

// THE DEPENDENCY SCAN'S PROGRAM (design 2026-12-21 D5): the toolchain's `scan-deps` role
// where it states one (the project's `[toolchain] tools`, the payload's descriptor or its
// built-in entry), else `clang-scan-deps` beside a clang frontend. A program that takes
// clang-scan-deps' command line and writes the P1689 record on its standard output.
// `stated` with `program` absent: the role names a program that is not there.
struct ScanProgram {
    std::optional<std::filesystem::path> program;
    std::filesystem::path                stated;
};
ScanProgram scan_program(const Toolchain& tc);

// The file the driver links for `archive` (`libc++.a`, `libc++abi.a`,
// `libunwind.a`) under `driverFlags`, which carry the target the link names.
// Empty when the driver cannot place it. Asked once per process for each
// (compiler, flags, archive) triple.
std::filesystem::path runtime_archive_path(const Toolchain& tc,
                                           const std::vector<std::string>& driverFlags,
                                           std::string_view archive);

} // namespace mcpp::toolchain::clang

module :private;

import mcpp.toolchain.probe;
import mcpp.provider;
import mcpp.provider.select;
import mcpplibs.os.platform;
import mcpp.build.command_line;
import mcpp.freestanding.target;
import mcpp.libs.path_identity;   // tree_roots: the tree a driver's link leads to

// mcpp.toolchain.clang — the implementation, apart from the interface so that its
// instantiations are not carried by every module that imports it.

namespace mcpp::toolchain::clang {

bool matches_version_output(std::string_view firstLineLower,
                            std::string_view fullOutputLower) {
    return firstLineLower.find("clang version") != std::string::npos
        || firstLineLower.find("apple clang version") != std::string::npos
        || fullOutputLower.find("clang") != std::string::npos;
}

std::optional<std::filesystem::path> find_libcxx_std_module_source(
    const std::filesystem::path& cxx_binary,
    const mcpp::run::Env& env,
    const std::vector<std::string>& words,
    const std::vector<std::filesystem::path>& roots,
    std::vector<std::string>* rejected)
{
    std::string asked;
    for (auto const& w : words) asked += (asked.empty() ? "" : " ") + w;
    // An answer outside the build's roots is the host's, or another target's:
    // said, and the next probe asked.
    auto take = [&](const std::filesystem::path& p, std::string_view question) {
        if (mcpp::toolchain::inside_roots(p, roots)) return true;
        if (rejected)
            rejected->push_back(std::format("`{}{}{}` answered '{}', outside the build's roots",
                                            question, asked.empty() ? "" : " ", asked, p.generic_string()));
        return false;
    };
    const auto manifestAnswer = mcpp::toolchain::ask_driver(
        cxx_binary, words, "-print-library-module-manifest-path", env);
    if (const std::filesystem::path manifestPath(manifestAnswer);
        !manifestPath.empty() && std::filesystem::exists(manifestPath)
        && take(manifestPath, "-print-library-module-manifest-path"))
        if (auto p = mcpp::toolchain::manifest_module_source(manifestPath, "std");
            p && take(*p, "-print-library-module-manifest-path"))
            return *p;

    // SECOND PROBE: ASK WHICH libc++ WILL BE LINKED, THEN LOOK BESIDE IT.
    //
    // `-print-library-module-manifest-path` is the primary answer and the one
    // llvm's own payload gives. `em++` does not forward it -- it answers
    // `em++: error: no input files` -- so a toolchain that ships the surface
    // was reported as shipping none, and `import std` was refused on a target
    // where it demonstrably works.
    //
    // `--print-file-name=libc++.a` IS forwarded, and what it names is exactly
    // the library the link will use, so the surface beside it is the surface
    // that matches. Measured 2026-09-11:
    //
    //   xim:llvm 22.1.8  <root>/bin/../lib/x86_64-unknown-linux-gnu/libc++.a
    //                    surface at <root>/bin/../share/libc++/v1/   (3 up)
    //   xim:emsdk 6.0.9  <root>/emscripten/cache/sysroot/lib/wasm32-emscripten/libc++.a
    //                    surface at <root>/.../sysroot/share/libc++/v1/ (2 up)
    //
    // THE TWO DEPTHS ARE WHY THIS WALKS RATHER THAN INDEXES. A fixed `up 3`
    // would have been written against llvm, passed, and then been a guessed
    // layout for the next payload -- which is the mistake the line this
    // replaces made with `bin/../share`.
    if (auto answer = mcpp::toolchain::ask_driver(cxx_binary, words, "--print-file-name=libc++.a", env);
        !answer.empty()) {
        std::filesystem::path lib(answer);
        if (take(lib, "--print-file-name=libc++.a")) {
            auto dir = mcpp::libs::path_identity::resolved(lib.parent_path());
            for (int up = 0; up < 4 && !dir.empty(); ++up) {
                auto cand = dir / "share" / "libc++" / "v1" / "std.cppm";
                if (std::filesystem::exists(cand) && mcpp::toolchain::inside_roots(cand, roots)) return cand;
                if (!dir.has_relative_path()) break;
                dir = dir.parent_path();
            }
        }
    }

    // THIRD: the layout guess, kept for a driver that answers neither probe.
    auto root = cxx_binary.parent_path().parent_path();
    auto fallback = root / "share" / "libc++" / "v1" / "std.cppm";
    if (std::filesystem::exists(fallback)) return fallback;
    return std::nullopt;
}

std::vector<std::filesystem::path> tree_roots(const Toolchain& tc) {
    if (tc.localRoot.empty() && !mcpp::provider::store_of(tc.binaryPath)) return {};
    const auto tree = tc.localRoot.empty() ? tc.binaryPath.parent_path().parent_path() : tc.localRoot;
    std::vector<std::filesystem::path> roots{tree};
    const auto rel = tc.binaryPath.lexically_normal().lexically_relative(tree.lexically_normal());
    if (!rel.empty() && *rel.begin() != "..")
        if (auto resolved = mcpp::libs::path_identity::resolved(tc.binaryPath).parent_path().parent_path();
            resolved != tree)
            roots.push_back(resolved);
    return roots;
}

std::string_view stdlib_of(const Toolchain& tc) { return is_msvc_target(tc) ? "msvc-stl" : "libc++"; }

void enrich_toolchain(Toolchain& tc, const mcpp::run::Env& env) {
    // Clang targeting MSVC uses MSVC STL, not libc++.
    bool msvTarget = is_msvc_target(tc);
    tc.stdlibId      = stdlib_of(tc);
    tc.stdlibVersion = tc.version.empty() ? "unknown" : tc.version;
    tc.linkRuntimeDirs = mcpp::toolchain::discover_link_runtime_dirs(
        tc.binaryPath, tc.targetTriple);
    // Not asked of a driver for the MSVC ABI, whose objects record their path
    // and are written in place whatever it takes (`output_relocation`).
    tc.takesDumpdir = !msvTarget && mcpp::toolchain::driver_takes_dumpdir(tc.binaryPath, env);

    // Asked without a target, for the queries that have none, and held to the
    // toolchain's tree: a driver that serves several targets answers for the
    // host without one (mcpp#1039: an NDK clang named the host GCC's
    // `libstdc++.modules.json`); the next probe finds its own. A build asks
    // again with its words (prepare, `step2_ask_std_module_with_words`).
    // The driver sees itself by the path it was started by (SPEC-020 §9).
    const auto self = mcpp::toolchain::driver_self_words(tc);
    std::vector<std::string> rejected;
    if (auto p = find_libcxx_std_module_source(tc.binaryPath, env, self, tree_roots(tc), &rejected)) {
        tc.set_std_modules(*p, find_libcxx_std_compat_source(*p).value_or(std::filesystem::path{}));
        // libc++ documents the std module for C++20 and later, and its
        // std.cppm carries no __cplusplus guard. Verified on clang 22.1.8 +
        // libc++ (std and std.compat) at -std=c++20 (design §2.2).
        tc.importStdMinLevel = 20;
    } else if (!msvTarget) {
        // Not an answer: the driver failed the question the second probe
        // asks (a compiler that does not start, a broken payload). Said by
        // the refusal of `import std`, which otherwise names only its absence.
        // A driver for the MSVC ABI is not asked: its std module is the STL's,
        // looked for below.
        std::vector<std::string> argv{tc.binaryPath.string()};
        argv.insert(argv.end(), self.begin(), self.end());
        argv.push_back("--print-file-name=libc++.a");
        if (auto r = mcpp::toolchain::run_capture(argv, env, /*withErrors=*/true); !r)
            tc.stdModuleUnanswered = r.error().message;
    }
    for (auto const& r : rejected)
        tc.stdModuleRejected += (tc.stdModuleRejected.empty() ? "" : "\n         ") + r;

    if (mcpplibs::os::host() == mcpplibs::os::platform::windows) {
        // Fallback: if libc++ std.cppm not found, look for MSVC STL's std.ixx.
        // This is the machine's default toolset by the one selection both rows
        // use (msvc::select_system_toolset, selector `system`). A build replaces it
        // with the toolset its row names (`[target.<triple>].sysroot`, see
        // prepare's bind_msvc_sysroot); this answer serves what only detects, such
        // as `mcpp toolchain list`.
        if (!tc.hasImportStd && msvTarget) {
            if (auto p = mcpp::toolchain::msvc::find_std_module_source()) {
                // The STL's own pair: `std.compat.ixx` beside `std.ixx`.
                std::error_code ec;
                const auto compat = p->parent_path() / "std.compat.ixx";
                tc.set_std_modules(*p, std::filesystem::exists(compat, ec)
                                           ? compat : std::filesystem::path{});
                // This is MSVC STL's std.ixx, so the STL's own C++20 policy
                // applies rather than libc++'s. `tc.version` is clang's and cannot
                // answer it -- which is a reason to change the input, not to assume
                // the worst. The toolset version is in the path of the file just
                // selected, and that is the STL that will be compiled.
                tc.importStdMinLevel =
                    mcpp::toolchain::msvc::std_module_min_level_for_stl(*p);
            }
        }
    }
}

std::filesystem::path std_bmi_path(const std::filesystem::path& cacheDir) {
    return cacheDir / "pcm.cache" / "std.pcm";
}

std::filesystem::path staged_std_bmi_path(const std::filesystem::path& outputDir) {
    return outputDir / "pcm.cache" / "std.pcm";
}

// THE LANGUAGE OF A STANDARD LIBRARY MODULE SOURCE, FROM ITS NAME, ON EVERY HOST.
//
// MSVC STL names its module sources `.ixx`, which clang does not infer as a
// module interface: given one without `-x c++-module`, `--precompile` treats
// it as linker input, writes nothing and exits 0. It also includes headers in
// the module purview, which clang reports. One answer for `std` and
// `std.compat`, decided by the file and not by the machine running the build;
// a libc++ `.cppm` receives nothing, so its commands are unchanged.
// The language of a `std` module source clang does not know by its name.
// `.cppm` (libc++'s) and the other module-interface extensions are
// recognised; the MSVC STL's `.ixx` and libstdc++'s `bits/std.cc` are not --
// the second precompiled as an ordinary translation unit, and the object step
// then answered `unable to load precompiled file` (design 2026-10-26 §6.4: a
// graph-supplied libstdc++ under clang). The `.ixx` spelling is unchanged, so
// the std module caches built from it keep their identity.
// What a module of this toolchain is given on both of its steps, the precompile and the code generation, beside the
// machine (`stdModuleTargetFlags`): a base package's own words (design 2026-11-10 E5, SPEC-002 §2.3
// `std-module-flags`), which the system's headers need for the module to export them, and the words of a row a platform
// defines, which every unit that imports the module has (SPEC-016 §2.1).
static std::string module_words(const Toolchain& tc) {
    std::string out;
    for (auto const& w : tc.base.layers.stdModuleFlags) out += " " + w;
    for (auto const& w : mcpp::freestanding::hosted_row_words(tc.targetTriple))
        out += " " + mcpp::build::command_line::quote(w);
    return out;
}

static std::string module_source_language_flags(const std::filesystem::path& source) {
    const auto ext = source.extension().string();
    if (ext == ".ixx") return " -x c++-module -Wno-include-angled-in-module-purview";
    if (ext == ".cppm" || ext == ".ccm" || ext == ".cxxm" || ext == ".c++m") return "";
    return " -x c++-module";
}

std::vector<std::pair<std::filesystem::path, std::string>> std_module_files(const Toolchain& tc,
                                                                            const std::filesystem::path& cacheDir) {
    const bool arm64 = tc.targetTriple.starts_with("aarch64") || tc.targetTriple.starts_with("arm64");
    if (!arm64 || !is_msvc_target(tc) || tc.stdModuleSource.extension() != ".ixx") return {};
    return {{cacheDir / "ahead" / "assert.h", "#include <malloc.h>\n#include_next <assert.h>\n"}};
}

std::vector<std::string> std_module_build_commands(const Toolchain& tc,
                                                   const std::filesystem::path& cacheDir,
                                                   const std::filesystem::path& bmiPath,
                                                   std::string_view sysrootFlag,
                                                   std::string_view cppStandardFlag,
                                                   std::string_view crtFlag) {
    auto relBmi = std::filesystem::relative(bmiPath, cacheDir).string();
    // #718: rendered as its own token, with a leading space, so an empty
    // `crtFlag` (every non-MSVC-ABI row) leaves both commands byte-identical
    // to what they were before this parameter existed.
    const std::string crtToken =
        crtFlag.empty() ? std::string{} : std::format(" {}", crtFlag);
    // A PACKAGE-PROVIDED std MODULE REPLACES THE TOOLCHAIN'S SYSROOT FLAGS
    // RATHER THAN BEING APPENDED TO THEM.
    //
    // Those flags describe the standard library the COMPILER ships and the C
    // library the HOST has, and they lead with `-isystem' — so appending to them
    // puts the host's headers ahead of the package's, and no later flag can
    // undo it. Measured: the module then compiles the host C library's
    // <wchar.h> and stops on names that library expects the host compiler to
    // have supplied.
    //
    // The triple has to be restated for the same reason: it was in the flags
    // being replaced, and without it the module is built for whatever machine
    // is doing the building.
    // The replacement is complete: whoever set stdModuleFlags stated the target
    // as well, because the triple was in the string being replaced and a module
    // built without it is built for whatever machine is doing the building.
    if (!tc.stdModuleFlags.empty()) sysrootFlag = {};
    const std::string& extraFlags = tc.stdModuleFlags;
    // The codegen step compiles a BMI, which already carries what the
    // headers contributed; only the machine has to be restated. See
    // Toolchain::stdModuleTargetFlags.
    const std::string moduleWords  = module_words(tc);
    const std::string codegenFlags = tc.stdModuleTargetFlags + moduleWords;
    // AND THE PRECOMPILE NEEDS THE MACHINE TOO, FROM WHICHEVER SOURCE HAS IT.
    //
    // `stdModuleTargetFlags` reached only the CODEGEN command, on the reading
    // that the first step needs headers and the second needs the machine. The
    // first step needs both: a `--precompile` that does not say which target
    // resolves the standard library's own `#include <__config>` against the
    // BUILDING machine.
    //
    // It was invisible while exactly two kinds of toolchain existed. A payload
    // whose compiler IS its target needs no flag, and a PACKAGE-provided module
    // carries the target inside `stdModuleFlags` -- which is why the comment
    // above insists that whoever sets that string states the target as well. A
    // payload whose compiler serves several targets is a third kind, and it has
    // neither: the NDK's one clang++ compiles for both Android arches and is
    // told which by `--target` alone. Measured on `aarch64-linux-android`:
    //
    //     clang++ -std=c++23 -Wno-reserved-module-identifier \
    //             --precompile .../share/libc++/v1/std.cppm -o pcm.cache/std.pcm
    //     std.cppm:16:10: fatal error: '__config' file not found
    //
    // Five tokens, and the same error text this file already records from a
    // Windows host in 2026-08 -- same cause, reached by a different route.
    //
    // The two sources are never both needed: `stdModuleFlags` is a SUPERSET of
    // `stdModuleTargetFlags` when it is set at all (the producer builds the
    // machine part first and appends the include part), so taking it in
    // preference keeps `--target` off the command line twice.
    std::string precompileFlags =
        extraFlags.empty() ? codegenFlags : extraFlags + moduleWords;
    for (auto const& [file, _] : std_module_files(tc, cacheDir))
        precompileFlags += " -isystem " + mcpp::build::command_line::quote(file.parent_path().string());
    const bool windows = mcpplibs::os::host() == mcpplibs::os::platform::windows;
    if (windows || mcpp::run::starts_without_a_shell()) {
        // No `cd` and no redirection, on Windows and where no shell reads the line.
        // Windows: use absolute paths, raw binary path as first token
        // (cmd.exe strips leading quotes), shq for args with spaces.
        // -x c++-module is needed for MSVC STL's .ixx files (Clang doesn't
        // recognize the .ixx extension as a module source by default).
        auto absBmi = (cacheDir / relBmi).string();
        std::string ixxFlags = module_source_language_flags(tc.stdModuleSource);
        // AND THE RESERVED-NAME WARNING UNCONDITIONALLY, WHICH IS WHAT THE OTHER
        // BRANCH DOES.
        //
        // `export module std;` is a reserved identifier and every standard library
        // that ships one triggers the warning; the non-Windows command has carried
        // the suppression since it was written. This branch tied it to `.ixx`,
        // which was correct while the only `std` module a Windows host ever saw was
        // the MSVC STL's — and stopped being correct when a package could supply
        // its own. Measured 2026-08-23, a Windows host building the openkal
        // runtime's `llvm-generated/std.cppm`:
        //
        //     std.cppm:167:15: warning: 'std' is a reserved name for a module
        //       [-Wreserved-module-identifier]
        //
        // A warning that is correct, unavoidable, and printed on every build is
        // noise of the kind that hides the next one.
        ixxFlags += " -Wno-reserved-module-identifier";
        // `extraFlags` IS ON BOTH COMMANDS HERE, AND IT WAS ON NEITHER.
        //
        // This branch was written when a Windows host built for itself against the
        // MSVC STL, and `stdModuleFlags` did not exist — so the omission was not
        // visible: there was nothing to omit. It became a defect when a package
        // could supply its own `std` module, because that string is where the
        // package's own headers, `-nostdinc` and the target triple live.
        //
        // Measured 2026-08-23, a Windows host cross-building for
        // `x86_64-linux-gnu` over openkal — the command it produced carried FIVE
        // tokens:
        //
        //     clang++.exe -std=c++23 --precompile "…/std.cppm" -o "…/std.pcm"
        //     …/llvm-generated/std.cppm:16:10: fatal error: '__config' file not found
        //
        // The same build from a Linux host had `--target=`, `--no-default-config`,
        // `-nostdinc`, `-nostdinc++` and eight `-I`s. The error names a header, and
        // the cause is a branch keyed on which machine is doing the building.
        return {
            std::format(
                "{} {}{}{}{}{} "
                "--precompile {} -o {}",
                windows ? tc.binaryPath.string() : mcpp::build::command_line::quote(tc.binaryPath.string()),
                cppStandardFlag,
                crtToken,
                ixxFlags,
                sysrootFlag,
                precompileFlags,
                mcpp::build::command_line::quote(tc.stdModuleSource.string()),
                mcpp::build::command_line::quote(absBmi)),
            std::format(
                "{} {}{}{}{} "
                "{} -c -o {}",
                windows ? tc.binaryPath.string() : mcpp::build::command_line::quote(tc.binaryPath.string()),
                cppStandardFlag,
                crtToken,
                sysrootFlag,
                codegenFlags,
                mcpp::build::command_line::quote(absBmi),
                mcpp::build::command_line::quote((cacheDir / "std.o").string()))
        };
    } else {
        return {
            std::format(
                "cd {} && {}{} {}{} -Wno-reserved-module-identifier{}{}{} "
                "--precompile {} -o {} 2>&1",
                mcpp::build::command_line::quote(cacheDir.string()),
                mcpp::toolchain::compiler_env_prefix(tc),
                mcpp::build::command_line::quote(tc.binaryPath.string()),
                cppStandardFlag,
                crtToken,
                sysrootFlag,
                precompileFlags,
                module_source_language_flags(tc.stdModuleSource),
                mcpp::build::command_line::quote(tc.stdModuleSource.string()),
                mcpp::build::command_line::quote(relBmi)),
            std::format(
                "cd {} && {}{} {}{} -Wno-reserved-module-identifier{}{} "
                "{} -c -o std.o 2>&1",
                mcpp::build::command_line::quote(cacheDir.string()),
                mcpp::toolchain::compiler_env_prefix(tc),
                mcpp::build::command_line::quote(tc.binaryPath.string()),
                cppStandardFlag,
                crtToken,
                sysrootFlag,
                codegenFlags,
                mcpp::build::command_line::quote(relBmi))
        };
    }
}

std::optional<std::filesystem::path> find_scan_deps(const Toolchain& tc) {
    auto p = tc.binaryPath.parent_path() /
        (std::string("clang-scan-deps") + std::string(mcpplibs::os::conventions().exe_suffix));
    if (std::filesystem::exists(p)) return p;
    return std::nullopt;
}

ScanProgram scan_program(const Toolchain& tc) {
    // A ROLE WRITTEN DOWN WINS, as for every tool (binutils_tool): the layout guess is for
    // a payload that says nothing. A stated program that is not there is said, not guessed
    // around: emsdk before 4.0.3 has no emscan-deps.
    if (auto const* stated = tc.tool_override("scan-deps")) {
        std::error_code ec;
        if (std::filesystem::exists(*stated, ec)) return {*stated, *stated};
        return {std::nullopt, *stated};
    }
    if (tc.compiler != CompilerId::Clang) return {};
    return {find_scan_deps(tc), {}};
}

// THE DRIVER KNOWS WHERE ITS ARCHIVES ARE FOR A TARGET, AND A DIRECTORY
// SEARCH ONLY KNOWS ONE LAYOUT.
//
// The self-contained contract used to look for `libc++.a` under the LLVM
// payload's `lib/` alone. The Android NDK keeps its archives in the sysroot,
// per API level, so the search found nothing, the contract degraded to
// toolchain-coupled, and every test program on an Android row needed
// `libc++_shared.so`, which a device does not have (#634 A6, measured on an
// API 34 emulator: `CANNOT LINK EXECUTABLE ... library "libc++_shared.so" not
// found` for every test). The drivers answer directly, measured 2026-09-14:
//
//   xim:android-ndk 30  --target=x86_64-linux-android24
//                       libc++.a    <sysroot>/usr/lib/x86_64-linux-android/24/libc++.a
//                                   (a linker script: INPUT(-lc++_static -lc++abi))
//                       libc++abi.a <sysroot>/usr/lib/x86_64-linux-android/libc++abi.a
//                       libunwind.a <root>/lib/clang/21/lib/linux/x86_64/libunwind.a
//   xim:llvm 22.1.8     libc++.a    <root>/bin/../lib/x86_64-unknown-linux-gnu/libc++.a
//
// THE TARGET IN THE QUESTION IS THE ONE THE LINK NAMES. The same NDK asked
// with `--target=x86_64-linux-android`, no API level, answers
// `<root>/lib/clang/21/../../libc++.a`, a symlink to the HOST's
// `x86_64-unknown-linux-gnu/libc++.a`. The caller passes the flags its link
// line carries, API level included.
//
// A driver that cannot place a file echoes the bare name back, which is a
// miss rather than a relative path. The answer is made lexically normal: the
// `bin/..` in it is a spelling of the driver's, and a link line that spells
// one file two ways is two commands to ninja.
std::filesystem::path runtime_archive_path(const Toolchain& tc,
                                           const std::vector<std::string>& driverFlags,
                                           std::string_view archive) {
    static std::mutex mu;
    static std::map<std::string, std::filesystem::path> answered;
    std::vector<std::string> argv{ tc.binaryPath.string() };
    argv.insert(argv.end(), driverFlags.begin(), driverFlags.end());
    argv.push_back(std::format("--print-file-name={}", archive));
    std::string key;
    for (auto const& a : argv) key += a + "\n";
    {
        std::scoped_lock lock(mu);
        if (auto it = answered.find(key); it != answered.end()) return it->second;
    }
    std::filesystem::path out;
    {
        std::filesystem::path lib(mcpp::toolchain::ask_driver(
            tc.binaryPath, driverFlags, std::format("--print-file-name={}", archive),
            mcpp::toolchain::compiler_env(tc)));
        std::error_code ec;
        if (lib.is_absolute() && std::filesystem::is_regular_file(lib, ec))
            out = lib.lexically_normal();
    }
    std::scoped_lock lock(mu);
    answered.emplace(std::move(key), out);
    return out;
}

std::optional<std::filesystem::path> find_libcxx_std_compat_source(const std::filesystem::path& stdSource)
{
    // DERIVED FROM THE SIBLING, NOT SEARCHED FOR SEPARATELY.
    //
    // The comment here used to say "same search strategy as
    // find_libcxx_std_module_source", and it was not: that function has three
    // probes and this one had the last of them, so on any payload the layout
    // guess does not reach -- emsdk, for one -- `std` was found and
    // `std.compat` was not, from one directory.
    //
    // `std.compat.cppm` sits beside `std.cppm` in every libc++ layout, because
    // the same install rule places both. Deriving it makes the two answers
    // structurally consistent rather than two searches that can disagree,
    // which is what the comment claimed all along. The sibling of the answer
    // already taken, so it is asked by the same words and held to the same roots.
    std::error_code ec;
    auto p = stdSource.parent_path() / "std.compat.cppm";
    if (std::filesystem::exists(p, ec)) return p;
    return std::nullopt;
}

std::filesystem::path std_compat_bmi_path(const std::filesystem::path& cacheDir) {
    return cacheDir / "pcm.cache" / "std.compat.pcm";
}

std::filesystem::path staged_std_compat_bmi_path(const std::filesystem::path& outputDir) {
    return outputDir / "pcm.cache" / "std.compat.pcm";
}

std::vector<std::string> std_compat_build_commands(const Toolchain& tc,
                                                    const std::filesystem::path& cacheDir,
                                                    const std::filesystem::path& bmiPath,
                                                    const std::filesystem::path& stdBmiPath,
                                                    std::string_view sysrootFlag,
                                                    std::string_view cppStandardFlag,
                                                    std::string_view crtFlag)
{
    auto relBmi = std::filesystem::relative(bmiPath, cacheDir).string();
    auto relStdBmi = std::filesystem::relative(stdBmiPath, cacheDir).string();
    // #718: see `std_module_build_commands` — empty keeps both commands
    // byte-identical off the MSVC ABI.
    const std::string crtToken =
        crtFlag.empty() ? std::string{} : std::format(" {}", crtFlag);
    // THE SAME REPLACEMENT THE `std` BUILDER MAKES, FOR THE SAME REASON.
    //
    // `std.compat` is a second module over the SAME library, and it therefore
    // needs the same headers, the same target and the same configuration. This
    // used to take `sysrootFlag` unconditionally while its sibling above
    // replaced it — so a package-provided pair had one module built against its
    // own libc++ and the other against the toolchain's.
    //
    // It does not fail where the two are chosen. Measured on a macOS cross:
    //
    //   error: std module precompile failed (rc=1):
    //     …/openkal-llvm-runtime/llvm-generated/std.compat.cppm:16
    //     …/xim-x-llvm/22.1.8/include/c++/v1/__config:13
    //         fatal error: '__config_site' file not found
    //
    // The SOURCE named is the package's; the header it opened is the
    // toolchain's, whose per-installation configuration was never generated for
    // this target. Reading that message, the mixture is invisible.
    if (!tc.stdModuleFlags.empty()) sysrootFlag = {};
    const std::string& extraFlags = tc.stdModuleFlags;
    // Same split as the `std` builder above: the second command compiles a BMI
    // and needs the machine restated, not the include paths.
    const std::string moduleWords  = module_words(tc);
    const std::string codegenFlags = tc.stdModuleTargetFlags + moduleWords;
    // Same third kind of toolchain as the `std` builder above, same reason.
    const std::string precompileFlags =
        extraFlags.empty() ? codegenFlags : extraFlags + moduleWords;
    // std.compat depends on std, so we need -fmodule-file=std=<std.pcm>
    // Note: the path after = must NOT be shell-quoted separately; the
    // entire -fmodule-file flag is a single token to the compiler.
    //
    // ABSOLUTE PATHS AND NO `cd`, AND ONE FORM RATHER THAN TWO.
    //
    // This used to be `cd <cacheDir> && … pcm.cache/std.pcm …`. `cd X && …`
    // DOES NOT CHANGE THE DRIVE in cmd.exe — the build cache lives under the
    // user's profile and a checkout lives wherever the runner put it, so on CI
    // those are `C:` and `D:`. The `cd` succeeds, the drive stays where it was,
    // and every relative path resolves against the wrong root. Measured
    // 2026-08-23, a Windows host cross-building for `x86_64-linux-gnu`:
    //
    //     std.compat.cppm:84:8: fatal error: module file 'pcm.cache\std.pcm'
    //       not found: module file not found
    //
    // — and `std.pcm` had been built successfully one command earlier.
    //
    // The obvious repair was a `#if defined(_WIN32)` branch, which is what
    // the `std` builder above has. It was written and then withdrawn: a branch
    // that only compiles on one platform is a branch this machine cannot check,
    // and every defect this session found in the host dimension had exactly
    // that shape — code shaped by which machine was doing the building. Naming
    // absolute paths is correct everywhere, so there is one form.
    auto absBmi    = (cacheDir / relBmi).string();
    auto absStdBmi = (cacheDir / relStdBmi).string();
    auto absObj    = (cacheDir / "std.compat.o").string();
    // Applied when parsing the source, never when compiling the BMI.
    std::string ixxFlags = module_source_language_flags(tc.stdCompatSource);
    const std::string_view merged = mcpp::run::starts_without_a_shell() ? "" : " 2>&1";
    return {
        std::format("{}{} {}{} -Wno-reserved-module-identifier{}{}{} "
                    "-fmodule-file=std={} "
                    "--precompile {} -o {}{}",
                    mcpp::toolchain::compiler_env_prefix(tc),
                    mcpp::build::command_line::quote(tc.binaryPath.string()),
                    cppStandardFlag,
                    crtToken,
                    sysrootFlag,
                    precompileFlags,
                    ixxFlags,
                    absStdBmi,
                    mcpp::build::command_line::quote(tc.stdCompatSource.string()),
                    mcpp::build::command_line::quote(absBmi), merged),
        std::format("{}{} {}{} -Wno-reserved-module-identifier{}{} "
                    "-fmodule-file=std={} "
                    "{} -c -o {}{}",
                    mcpp::toolchain::compiler_env_prefix(tc),
                    mcpp::build::command_line::quote(tc.binaryPath.string()),
                    cppStandardFlag,
                    crtToken,
                    sysrootFlag,
                    codegenFlags,
                    absStdBmi,
                    mcpp::build::command_line::quote(absBmi),
                    mcpp::build::command_line::quote(absObj), merged)
    };
}

} // namespace mcpp::toolchain::clang
