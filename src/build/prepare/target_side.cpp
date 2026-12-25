// target_side.cpp -- P9 and P10: the target side resolved against the
// graph, and the form each dependency is linked in.

module mcpp.build.prepare;
import :state;

import mcpp.build.prepare_inputs;

import std;
import mcpp.targetside;
import mcpp.diag;
import mcpp.build.refusal;
import mcpp.build.version_floor;
import mcpp.build.command_line;
import mcpp.home;
import mcpp.toolchain.platform;
import mcpp.toolchain.base;
import nlohmann.json;
import mcpp.log;
import mcpp.manifest;
import mcpp.pm.package_manifest;   // the features of a graph entry (mcpp#992)
import mcpp.source_kind;
import mcpp.modgraph.glob;
import mcpp.graph;
import mcpp.build.progress;   // the members' programs wait in order (design 2026-09-29 §4.2)
import mcpp.build.schedule.policy;   // resolve_jobs — how many programs compile at once (#748, B2)
import mcpp.modgraph.graph;
import mcpp.modgraph.scanner;
import mcpp.modgraph.validate;
import mcpp.toolchain.hostflags;   // the compile-token producer the package std module reuses
import mcpp.toolchain.cenv;        // [c-abi] declaration → compiler configuration (design 2026-09-18)
import mcpp.toolchain.cenv_probe;  // [c-abi] declaration is checked, not trusted (design §3.2)
import mcpp.toolchain.predefines;  // the macros this engine defines: contract and emission in one module
import mcpp.toolchain.cppfly;
import mcpp.toolchain.detect;
import mcpp.toolchain.dialect;
import mcpp.toolchain.fingerprint;
import mcpp.toolchain.registry;
import mcpp.toolchain.linkmodel;
// For `resolve_version_match` / `list_installed_versions`: a bare compiler
// family named by the dependency graph resolves to a concrete version through
// exactly the path `mcpp toolchain default <family>` uses.
import mcpp.toolchain.lifecycle;
import mcpp.toolchain.stdmod;
import mcpp.freestanding.target;   // the target sysroot layout (libdir)
import mcpp.freestanding.linkline; // the ISA profile, for the std module command
import mcpp.toolchain.post_install;
import mcpp.toolchain.abi;
import mcpp.toolchain.triple;
import mcpp.toolchain.target_rows;
import mcpp.build.linkage_form;   // #519 — which form each dependency takes
import mcpp.build.plan;
import mcpp.build.flags;          // compute_flags — the per-role contracts (#418)
import mcpp.build.graph_shape;  // #407: the graph says which mode wrote it
import mcpp.pack.abi_tag;      // the tag a prebuilt dependency is checked against
import mcpp.pack.prebuilt;     // …and the check itself
import mcpp.pack.stage_tree;   // where `${mcpp.stage_dir}` points, and its manifest
import mcpp.build.build_program;
import mcpp.build.backend;      // BuildOptions for the tool sub-build
import mcpp.build.ninja;        // make_ninja_backend — driving that sub-build
import mcpp.toolchain.post_install;
import mcpp.ui;
import mcpp.log;
import mcpp.wire;               // Severity, for PlanNote (#699 item 2, E3)

namespace mcpp::build {

// STEP FUNCTIONS (mcpp#722 / T6), one per section phase9's own banners
// already named. Statements moved verbatim; two scoping braces that
// wrapped several sections at once (no matching close inside any one
// of them) are dropped as redundant, the same treatment graph.cpp and
// features.cpp needed for their own such wrappers.

// Hoisted from a local declaration inside phase9_target_side (mcpp#722 /
// T6): `byLayer`'s element type, needed by the struct that now carries
// gather state across step boundaries.
struct TargetSideCandidate { mcpp::targetside::Provider p; bool direct; std::size_t index = 0; };

// The locals phase9_target_side's first section (candidate gathering)
// used to declare and every later section still reads: the PrepareState
// pattern, one level deeper, for one phase's own steps.
struct TargetSideGather {
    mcpp::targetside::Inputs in;
    std::map<int, std::vector<TargetSideCandidate>> byLayer;
    std::vector<mcpp::targetside::Requirement> requirements;
};

static std::expected<TargetSideGather, std::string>
step9_gather_target_side_candidates(PrepareState& state) {
    namespace tsd = mcpp::targetside;
    TargetSideGather gather;
        namespace tsd = mcpp::targetside;

        // Scan the graph once for every layer. A package declares the layer it
        // supplies and, optionally, the interface name it answers to:
        //
        //     provides = ["mcpp:kernel-abi=openkal"]
        //
        // The engine knows the five layer names and nothing about the
        // implementations that fill them. `hosted-standard-library` is accepted
        // for the C++ layer as the spelling that shipped before this one, so an
        // existing package keeps working unchanged.
        //
        // ONE SUPPLIER PER LAYER, AND TWO IS AN ERROR RATHER THAN A PICK.
        // A C library, a kernel interface and a C++ runtime are mutually
        // exclusive choices; the same rule already governs `[build] runner` for
        // the same reason. Until this scan collected candidates instead of
        // keeping the first acceptable one, two suppliers resolved by graph
        // traversal order — an order the author neither writes nor can predict —
        // and the loser's `[build]` section still reached the command line.
        // `index` — WHICH PACKAGE this candidate is, not just its name.
        //
        // Needed once resolution is done: a layer supplied from the graph
        // publishes an include set the WHOLE build must see (see
        // `targetSideUsage` below), and reaching that package by name would be
        // a second lookup of something already in hand.
        using Candidate = TargetSideCandidate;
                
        // The root's own edges, and in a workspace plan the selected members'
        // (`PrepareState::declaredByRoot`), whose dependencies the author
        // wrote as directly as a root's.
        std::vector<const std::map<std::string, mcpp::manifest::DependencySpec>*> rootDeps{
            &state.m->dependencies};
        for (std::size_t i = 1; i < state.packages.size(); ++i)
            if (state.packages[i].selectedMember)
                rootDeps.push_back(&state.packages[i].manifest.dependencies);
        auto is_direct = [&](std::string_view name) {
            for (auto const* deps : rootDeps)
                for (auto const& [k, _] : *deps) {
                    if (k == name) return true;
                    // Selectors are `<namespace>.<name>` or a bare tail; a tail
                    // match is what the author sees in their own manifest.
                    if (k.size() > name.size() && k.ends_with(name)
                        && k[k.size() - name.size() - 1] == '.')
                        return true;
                }
            return false;
        };

        for (std::size_t pkgIndex = 0; pkgIndex < state.packages.size(); ++pkgIndex) {
            auto const& pkg = state.packages[pkgIndex];
            const auto pkgId = pkg.manifest.package.version.empty()
                ? pkg.manifest.package.name
                : std::format("{}@{}", pkg.manifest.package.name,
                              pkg.manifest.package.version);

            // EVERY PACKAGE KIND, NOT ONLY THE ONES WITH AN XPKG
            // DESCRIPTOR. `warn_unknown_xpkg_keys` reaches a dependency
            // resolved through the index; a path or git dependency carries a
            // manifest of its own and reached no warning at all, so a layer
            // this engine does not know went by in silence. This loop sees
            // every package in the graph.
            for (auto const& cap : pkg.manifest.unknownCapabilities) {
                if (&pkg == &state.packages.front()) continue;   // root: already refused
                // The same text the root's refusal carries, including the list
                // of layers that do exist. A warning that says less than the
                // error it replaced would be a worse diagnostic wearing a
                // milder severity.
                auto why = tsd::parse_capability(cap);
                mcpp::diag::warning("build", std::format(
                    "package '{}': {}\n"
                    "       Ignored, and this build proceeds without that layer. "
                    "A newer mcpp may resolve it.",
                    pkgId,
                    why ? std::format("`{}` names no capability mcpp knows.", cap)
                        : why.error()));
            }

            // Build-program-only packages supply the host sub-build's layers.
            // Their declarations must not select or constrain this artifact.
            if (pkg.buildTimeOnly) continue;

            for (auto const& entry : pkg.manifest.provides) {
                std::optional<tsd::CapDecl> decl;
                if (auto parsed = tsd::parse_capability(entry); parsed && *parsed)
                    decl = **parsed;
                else if (entry == "hosted-standard-library")
                    decl = tsd::CapDecl{ tsd::CapLayer::CxxAbi, {} };
                if (!decl) continue;
                if (!tsd::layer_is_suppliable_by_package(decl->layer)) {
                    return std::unexpected(std::format(
                        "package '{}' declares `provides = [\"{}\"]`, and the "
                        "compiler is not a layer a package can supply.\n"
                        "       A compiler is a payload this engine installs and "
                        "drives; the differences between families are things the "
                        "engine must know rather than data a package can "
                        "describe.\n"
                        "       A package may REQUIRE one: `requires = "
                        "[\"mcpp:compiler=<family>\"]`.",
                        pkgId, entry));
                }

                tsd::Provider p;
                p.name          = pkg.manifest.package.name;
                p.version       = pkg.manifest.package.version;
                p.interfaceName = decl->interfaceName;
                p.hasStdModule  = !pkg.manifest.stdModule.empty();
                p.cAbiDecl      = pkg.manifest.cAbiDecl;

                auto& slot = gather.byLayer[static_cast<int>(decl->layer)];
                // A package may carry both spellings during the transition, and
                // the array order is the author's, not a preference. Two entries
                // from the SAME package are one supplier; the current spelling
                // names the interface and the older one cannot, so the entry
                // that carries an interface name wins.
                auto same = std::find_if(slot.begin(), slot.end(),
                    [&](const Candidate& c){ return c.p.name == p.name; });
                if (same != slot.end()) {
                    // `index` MOVES WITH `p` AND NOT ON ITS OWN. The two
                    // describe one package, and this branch is reached only
                    // from the same `pkgIndex` today — a package carrying both
                    // spellings — so they cannot differ yet. Tying them keeps
                    // it that way if a second package ever reaches here.
                    if (same->p.interfaceName.empty() && !p.interfaceName.empty()) {
                        same->p     = p;
                        same->index = pkgIndex;
                    }
                } else {
                    slot.push_back({ p, is_direct(p.name), pkgIndex });
                }
            }

            // `requires` — the symmetric half. An entry naming a layer this
            // engine does not know is an error for the same reason a `provides`
            // one is: a typo would otherwise disable a check silently.
            for (auto const& entry : pkg.manifest.requires_) {
                auto parsed = tsd::parse_capability(entry);
                // An unknown layer name is reported where the manifest was
                // read — as an error for the root and a warning for a
                // dependency — so it is skipped rather than refused twice.
                if (!parsed || !*parsed) continue;
                gather.requirements.push_back({ pkgId, (*parsed)->layer,
                                         (*parsed)->interfaceName });
            }
            // The private ones (design 2026-10-26 §6.3): the manifest parser
            // accepted them for `mcpp:c++-abi` only.
            for (auto const& entry : pkg.manifest.privateRequires) {
                auto parsed = tsd::parse_capability(entry);
                if (!parsed || !*parsed) continue;
                gather.requirements.push_back({ pkgId, (*parsed)->layer,
                                         (*parsed)->interfaceName, /*privateScope=*/true });
            }
        }

        for (auto const& [layerInt, slot] : gather.byLayer) {
            if (slot.size() < 2) continue;
            tsd::Conflict c;
            c.layer     = static_cast<tsd::CapLayer>(layerInt);
            c.first     = slot[0].p.id();
            c.firstVia  = slot[0].direct ? "" : "a transitive dependency";
            c.second    = slot[1].p.id();
            c.secondVia = slot[1].direct ? "" : "a transitive dependency";
            return std::unexpected(tsd::format_conflict(c));
        }

        auto provider_of = [&](tsd::CapLayer want)
            -> std::optional<tsd::Provider> {
            auto it = gather.byLayer.find(static_cast<int>(want));
            if (it == gather.byLayer.end() || it->second.empty()) return std::nullopt;
            return it->second.front().p;
        };

        auto& in = gather.in;
        if (state.tc) {
            if (auto tt = mcpp::toolchain::triple::parse(state.tc->targetTriple)) {
                in.llvmTriple         = tt->llvm_triple(
                    min_platform_version(*state.m, *tt, state.tc->binaryPath));
                in.targetOs           = tt->os;
                in.targetEnv          = tt->env;
                in.freestandingTarget = tt->is_freestanding();
                in.loaderTarget       = tt->loader_supplies_os();
                // NOT `tt->envExplicit`. By this line the triple has been
                // canonicalised, and the canonical form of `x86_64-linux` is
                // `x86_64-linux-gnu` — re-parsing it reports a segment the
                // project never wrote. The request was captured upstream, where
                // the distinction still existed.
                in.requestedCAbi = state.requestedCAbi;
                if (!state.requestedCAbi.empty()) {
                    auto bare = *tt; bare.env.clear();
                    in.requestFreeTarget = bare.str();
                }
                // The segment names a different axis on each platform, and
                // saying WHICH lets the report gloss it instead of merely
                // withholding a warning. Only the C-library case can contradict
                // what the graph resolved; the other two are simply a different
                // question, and the report says so.
                in.envAxis =
                    tt->os == "linux"   ? tsd::EnvAxis::CLibrary
                  : tt->os == "windows" ? tsd::EnvAxis::ObjectAbi
                  : tt->is_freestanding() ? tsd::EnvAxis::ObjectFormat
                                          : tsd::EnvAxis::Unknown;

                // `sysroot = ""` and "no sysroot key" are different answers and
                // must not be collapsed: the first says this project wants no
                // prebuilt C library, the second says it did not say.
                // On an MSVC-ABI row the key names the MSVC toolset, which the
                // toolchain binding consumes (`bind_msvc_sysroot`); it is not a
                // C library package for this model to report as one.
                //
                // The statement is the base's (base.cpp): from the project,
                // an override or this machine's defaults alike. A base named
                // by path or by a locator is reported by the C library it was
                // measured to supply.
                if (tt->is_msvc_env())
                    ;
                else if (auto const* ovr = base_statement_text(state, *tt); ovr && ovr->empty())
                    in.sysrootDeclaredEmpty = true;
                // A base that is a package of the graph is a supplier like any
                // other, and `provides` already said what it supplies.
                else if (mcpp::toolchain::base::row_base(*tt).address
                         == mcpp::toolchain::base::Address::Graph)
                    ;
                // A LOCATED Apple SDK is the platform's, not a C library
                // package: the layers it supplies are reported as they were.
                else if (tt->is_apple() && ovr
                         && (ovr->starts_with("path:") || ovr->find(':') == std::string::npos))
                    ;
                else {
                    in.sysrootXpkg = mcpp::toolchain::triple::effective_sysroot(*tt, ovr);
                    if (ovr && (ovr->starts_with("path:") || ovr->find(':') == std::string::npos))
                        in.sysrootLibc = state.tc->base.libc.empty() ? std::string("sysroot")
                                                                     : state.tc->base.libc;
                    // A base package states its C library (`provides`, E5),
                    // and that name is the layer's, not the package's.
                    else if (!state.tc->base.layers.cAbi.empty())
                        in.sysrootLibc = state.tc->base.layers.cAbi;
                    // A hosted base whose C library is the row's own, measured
                    // and floor-checked by `step2_resolve_base`.
                    const auto& b = state.tc->base;
                    in.sysrootFitsPayloadCxx = b.stated()
                        && b.address == mcpp::toolchain::base::Address::GnuSysroot
                        && ((b.libc == "glibc" && tt->env == "gnu")
                            || (b.libc == "musl" && tt->env == "musl"));
                }
            }
            in.payloadLibcRef      = state.tc->base.package;
            in.payloadCxxInterface = state.tc->stdlibId;
            if (auto const& L = state.tc->base.layers; !L.cxx.empty() || !L.compilerRuntime.empty()) {
                in.baseRef = L.ref;
                in.baseCxx = L.cxx;
                in.baseCompilerRuntime = L.compilerRuntime;
                in.baseHasStdModule = !L.stdModule.empty();
            }
            // The compiler is a layer, and it is the one layer no package can
            // supply. It enters here so that a requirement has something to be
            // checked against and so the report can show the whole stack.
            in.compilerFamily  = std::string(state.tc->compiler_family());
            in.compilerVersion = state.tc->version;
            in.compilerFromTree = !state.tc->localRoot.empty();
            // WHETHER THE PAYLOAD HAS A COMPILER RUNTIME FOR AN APPLE CROSS
            // TARGET, read from the payload's own resource directory. Clang's
            // Darwin driver adds `libclang_rt.<platform>.a` from there when
            // the file exists and continues silently when it does not, and
            // the official payload builds only the macOS archive (measured,
            // 22.1.8: `lib/clang/22/lib/darwin/` holds `libclang_rt.osx.a` and
            // no `ios` or `iossim`). The consequence without this line is
            // `__isPlatformVersionAtLeast` undefined at link with nothing
            // said earlier (mcpp#630). The engine never looks in Xcode for the
            // archive: a compiler runtime the payload lacks is a graph
            // package, as it is on the bare rows.
            if (!state.tc->base.apple.root.empty()) {
                if (auto tt = mcpp::toolchain::triple::parse(state.tc->targetTriple);
                    tt && tt->is_ios()) {
                    const std::string archive = std::format(
                        "libclang_rt.{}.a", tt->is_ios_simulator() ? "iossim" : "ios");
                    const auto payloadRoot =
                        state.tc->binaryPath.parent_path().parent_path();
                    bool found = false;
                    std::error_code ec;
                    for (auto const& ver : std::filesystem::directory_iterator(
                             payloadRoot / "lib" / "clang", ec)) {
                        if (std::filesystem::exists(
                                ver.path() / "lib" / "darwin" / archive, ec)) {
                            found = true;
                            break;
                        }
                    }
                    in.payloadCompilerRuntimeAbsent = !found;
                }
            }
        }
        in.compilerRuntime = provider_of(tsd::CapLayer::CompilerRuntime);
        in.kernelAbi       = provider_of(tsd::CapLayer::KernelAbi);
        in.cAbi            = provider_of(tsd::CapLayer::CAbi);
        in.cxxAbi          = provider_of(tsd::CapLayer::CxxAbi);

        // A ROW THAT LINKS THROUGH lld DIRECTLY, ON A PAYLOAD WITH NO lld.
        //
        // `x86_64-none-elf` is the only row carrying an `lldEmulation`, and its
        // column comment in mcpp.freestanding.target says why the driver is
        // bypassed for it: the driver "would hand the link to a host `g++` that
        // cannot take our linker's path".
        //
        // MEASURED TWICE ON windows-2022, AND THE SECOND TIME WAS MY OWN
        // FALLBACK. First, an empty `resolve_lld` left linker vocabulary on a
        // driver line:
        //
        //     clang++: error: unknown argument: '-m'
        //
        // Then, falling back to the driver line reproduced exactly what the
        // bypass exists to prevent:
        //
        //     clang++: error: linker (via gcc) command failed
        //     collect2.exe: error: ld returned 1 exit status
        //
        // There is no third shape. The row needs lld by name; when the
        // payload has none, the answer is a refusal at the decision, not a
        // different link.
        if (auto fsT = state.tc.has_value()
                     ? mcpp::toolchain::triple::parse(state.tc->targetTriple)
                     : std::nullopt;
            fsT && fsT->is_freestanding()) {
            auto fsSpec = mcpp::freestanding::resolve(*fsT);
            if (fsSpec && !fsSpec->lldEmulation.empty()
                && mcpp::freestanding::resolve_lld(state.tc->binaryPath).empty()) {
                refusal::record(refusal::Code::LldRequiredAbsent);
                return std::unexpected(std::format(
                    "target '{}' links through lld directly, and this toolchain "
                    "payload ships none.\n"
                    "       The row carries an lld emulation ('{}'), which means "
                    "the compiler driver is\n"
                    "       bypassed — for this target it would hand the link to "
                    "a host linker that\n"
                    "       cannot take a freestanding ELF.\n"
                    "       install a toolchain whose payload contains ld.lld, "
                    "or build this target\n"
                    "       from a host that has one.",
                    fsT->str(), fsSpec->lldEmulation));
            }
        }

    return gather;
}

static std::expected<void, std::string>
step9_resolve_and_realise_cabi(PrepareState& state, TargetSideGather& gather) {
    namespace tsd = mcpp::targetside;
    auto& in = gather.in;
        state.resolvedTargetSide = tsd::resolve(in);
        state.targetSideResolved = true;

        // `__OPENKAL__` — design 2026-09-18 §2.1, §3.4. Read from the
        // resolved LAYER's interface name, never from a package name, so a
        // second implementation of `mcpp:kernel-abi=openkal` needs no engine
        // change. Applies to every target-side unit unconditionally — even
        // one that declares `c-environment = "platform"`, because the
        // exception in §3.4 is about the C ENVIRONMENT a package sees, not
        // about whether `kal_*` may be called from it.
        if (state.tc) state.tc->kernelAbiIsOpenkal =
            state.resolvedTargetSide.kernelAbi.interfaceName == "openkal";
        // A KERNEL INTERFACE ONLY THE TESTS REACH. A dev-dependency that
        // reaches the layer (mcpplibs.mtest over mcpplibs.os) serves the tests;
        // the package's own sources compile under `mcpp test` as under `mcpp
        // build`, so the configuration -- its fingerprint and the units of the
        // shipped graph -- does not take the layer, and `__OPENKAL__` and the
        // layer's headers reach the dev-only packages and the test units
        // (docs/08 "Dev-dependencies"). A layer of the C environment or the
        // C++ runtime is a property of every object a test links and stays
        // the configuration's.
        if (state.tc && state.tc->kernelAbiIsOpenkal && state.resolvedTargetSide.kernelAbi.fromGraph()) {
            auto it = gather.byLayer.find(static_cast<int>(tsd::CapLayer::KernelAbi));
            if (it != gather.byLayer.end() && !it->second.empty()
                && it->second.front().index < state.packages.size()
                && state.packages[it->second.front().index].devOnly) {
                state.kernelAbiForTestsOnly = true;
                state.tc->kernelAbiIsOpenkal = false;
            }
        }

        // [c-abi] REALISATION — design §3.2-§3.4. Everything below is
        // skipped, and every command line unchanged, for the graph this
        // engine has always built.
        //
        // THE TEST IS `declared`, NOT THE OPTIONAL. `TargetSide::cAbiDecl` is
        // also set by a `[c-abi-absent]` table on a provider that wrote no
        // `[c-abi]` block, and those absences are diagnostic data with
        // nothing in them to realise — `cenv::realise` requires `declared`
        // (cenv.cppm) and would be reading fields nobody wrote.
        if (state.tc && state.resolvedTargetSide.cAbiDecl
            && state.resolvedTargetSide.cAbiDecl->declared) {
            // `cenv::realise` FIRST, THE COMPILER-FAMILY GATE SECOND — not
            // the other way around (coordinator report, openkal-musl 0.15.0
            // regression: GCC on Linux refused for a declaration
            // `presents = "posix", data-model = "arch-default", wchar = 32,
            // builtins = "iso"` that Linux/x86_64's own default ALREADY
            // satisfies, needing no substitution at all — a gratuitous
            // refusal that lost the package for every GCC user on Linux).
            // `cenv::realise` is a pure function of the declaration and the
            // TARGET, not of the compiler (`mcpp.toolchain.cenv`'s own
            // module header) — computing it before asking anything about the
            // compiler is what lets an EMPTY realisation answer "does this
            // compiler need to be Clang" correctly: no. The Clang-specific
            // mechanisms (`--target=` substitution, `-f[no-]short-wchar`,
            // the `builtins = "iso"` flags) are only needed when realisation
            // actually produces tokens; when it produces none, the target's
            // own default already IS the declaration, and any compiler that
            // can run the verification probe below (`-E -dM`, not a
            // Clang-specific flag) can be trusted to have gotten there —
            // which is exactly what that probe then confirms rather than
            // assumes. The Windows/GCC case is UNCHANGED by this: there the
            // realisation is non-empty (the Cygwin-flavoured substitution),
            // and MinGW's `long` is 32-bit regardless of flags (openkal-musl
            // measured), so the gate below still refuses it.
            auto tt = mcpp::toolchain::triple::parse(state.tc->targetTriple);
            auto realised = mcpp::toolchain::cenv::realise(
                *state.resolvedTargetSide.cAbiDecl, tt ? tt->os : std::string{},
                tt ? tt->arch : std::string{},
                tt ? mcpp::toolchain::triple::to_string(tt->object_format()) : std::string_view{},
                // A program its loader runs is told no operating system, as a
                // bare machine is, and so is a row whose compile triple names
                // none: the C library's identity macros are the only ones.
                tt && tt->compiler_told_no_os());
            if (!realised) {
                refusal::record(refusal::Code::CEnvUnrealisable);
                return std::unexpected(realised.error());
            }
            if ((!realised->tokens.empty() || !realised->builtinsTokens.empty())
                && !mcpp::toolchain::is_clang(*state.tc)) {
                refusal::record(refusal::Code::CEnvUnrealisable);
                return std::unexpected(std::format(
                    "the C library ('{}', {}) declares [c-abi] whose "
                    "realisation for this target requires Clang-specific "
                    "substitution, and this build's compiler ('{}') cannot "
                    "carry it out.\n"
                    "       [c-abi] is realised, for targets that need "
                    "anything at all, with Clang-specific mechanisms — a "
                    "`--target=` substitution and `-f[no-]short-wchar` — so "
                    "a Clang toolchain is required for this target while "
                    "this declaration is in the graph.\n"
                    "       Select one: [toolchain] default = \"llvm@<version>\", "
                    "or [target.<triple>] toolchain = \"llvm@<version>\".",
                    state.resolvedTargetSide.cAbi.interfaceName,
                    state.resolvedTargetSide.cAbi.impl, state.tc->compiler_family()));
            }
            state.tc->cEnvTokens          = realised->tokens;
            state.tc->cEnvBuiltinsTokens  = realised->builtinsTokens;
            state.tc->cEnvExpectWcharBits = realised->expectWcharBits;
            state.tc->cEnvExpectLongBytes = realised->expectLongBytes;
            state.tc->cEnvExpectDefined   = realised->expectDefined;
            state.tc->cEnvExpectUndefined = realised->expectUndefined;

            // VERIFICATION, NOT TRUST (design §3.2). The probe's argv is the
            // IDENTITY-AFFECTING SUBSET of the real command line — the
            // `--target=` substitution and the `-U`/`-f[no-]short-wchar`
            // tokens `cenv::realise` just produced — because those are the
            // only tokens that change what a compiler predefines; include
            // paths and library search flags do not, and leaving them out
            // is what makes this probe cheap AND cacheable across every
            // package that shares this build's target side.
            //
            if (state.tc->cEnvExpectWcharBits != 0 || state.tc->cEnvExpectLongBytes != 0
                || !state.tc->cEnvExpectDefined.empty()
                || !state.tc->cEnvExpectUndefined.empty()) {
                // THE FREESTANDING TARGET HAD NEVER REACHED THE PROBE, AND
                // THAT IS WHY 2026.9.18.3 MEASURED THE HOST (mcpp#674
                // review, 2026-09-20). `Toolchain::crossTargetFlag` is set
                // for a HOSTED target only — the assignment above states the
                // reason: a freestanding target carries its own `--target`
                // together with the ISA flags that must accompany it, and a
                // second one there would be the same decision in two places.
                // That other place is `mcpp.freestanding.linkline`, which the
                // real compile goes through and this probe did not.
                // `cenv::realise` adds no `--target` for a freestanding
                // target either, so the probe ran with NO target selection at
                // all and clang answered for the machine it was running on.
                //
                // Measured: the probe's own argv shape on a Linux host
                // (`-D__unix__ -fno-short-wchar -ffreestanding -x c++ -E -dM
                // -`) reports `__linux__`; with `--target=riscv64-none-elf`
                // it reports `__riscv`, no `__linux__`, and
                // `__SIZEOF_WCHAR_T__` 4. A Windows host answered `_WIN32`
                // and 2 for the same reason, and 2026.9.18.3 read that as the
                // `--target=` substitution failing to strip host predefines.
                // Clang's predefines follow the target; there was no
                // substitution to fail.
                //
                // `hostStripMacros` is therefore GONE, and its removal is the
                // point rather than a tidy-up: `-U_WIN32 -U_WIN64
                // -U__MINGW32__ -U__MINGW64__` deleted the one piece of
                // evidence that said the probe was measuring the wrong
                // machine. A future host leak, if one exists, must reach the
                // mismatch report rather than be undefined before it can.
                //
                // THE ASSEMBLY REFUSES THE OMISSION rather than this site
                // remembering not to make it — `cenv_probe::assemble_argv`
                // holds the invariant, and the unit tests reach it without a
                // cross toolchain.
                std::vector<std::string> freestandingFlags;
                if (tt && tt->is_freestanding()) {
                    auto spec = mcpp::freestanding::resolve(*tt);
                    if (spec) {
                        freestandingFlags.push_back(
                            "--target=" + std::string(spec->target));
                        for (auto const& f : mcpp::freestanding::compile_flags(*spec))
                            freestandingFlags.push_back(f);
                    }
                }
                auto assembled = mcpp::toolchain::cenv_probe::assemble_argv(
                    state.tc->crossTargetFlag, freestandingFlags,
                    state.tc->cEnvTokens, state.tc->cEnvBuiltinsTokens,
                    tt && tt->is_freestanding(), state.tc->targetTriple);
                if (!assembled) {
                    refusal::record(refusal::Code::CEnvUnrealisable);
                    return std::unexpected(assembled.error());
                }
                const auto& probeArgv = *assembled;
                auto probe = mcpp::toolchain::cenv_probe::verify(
                    state.tc->binaryPath, probeArgv,
                    state.tc->cEnvExpectWcharBits, state.tc->cEnvExpectLongBytes,
                    state.tc->cEnvExpectDefined, state.tc->cEnvExpectUndefined,
                    mcpp::home::cache_root());
                if (!probe) {
                    refusal::record(refusal::Code::CEnvUnrealisable);
                    return std::unexpected(probe.error());
                }
                if (!probe->mismatches.empty()) {
                    refusal::record(refusal::Code::CEnvVerificationMismatch);
                    std::string lines;
                    for (auto& mm : probe->mismatches)
                        lines += std::format(
                            "\n         {:<24} declared {:<10} measured {}",
                            mm.fact, mm.declared, mm.measured);
                    return std::unexpected(std::format(
                        "the C library's [c-abi] declaration does not match "
                        "what the compiler actually produced for '{}'.{}\n"
                        "       A declaration is checked, never trusted "
                        "(design 2026-09-18 §3.2) — the mismatch above was "
                        "measured from the compiler's own predefined macros, "
                        "compiled with the exact tokens this build derived "
                        "from the declaration.",
                        state.tc->targetTriple, lines));
                }
            }
        }

        // REPORTED, NOT REFUSED (mcpp#662, D4). `mcpp.toolchain.hostflags`
        // closes the compiler's own C-library search with `-nostdlibinc`
        // when a package supplies the target's C library (M1) — but only on
        // a Clang-family driver; GCC has no one-token equivalent
        // (`hostflags.cppm`'s own note on the shape it would need). Silently
        // building unisolated was ruled out once already: the resolver
        // refusing the combination outright was ALSO tried and reverted —
        // it fired before `format_report` below and broke three existing
        // e2e fixtures (268, 282, 303) that use a synthetic C-library
        // provider on this host's native, GCC-default target to assert
        // something else entirely, none of them about isolation. A
        // degradation is the third option: it changes no command line
        // (this branch decides nothing `hostflags.cppm` does not already
        // decide on its own), and it does not stop a build the previous
        // release would have allowed — it names, once, the gap the previous
        // release left silent.
        if (state.tc && state.resolvedTargetSide.cAbi.fromGraph()
            && !mcpp::toolchain::is_clang(*state.tc)) {
            mcpp::diag::degraded("target/c-abi-isolation", std::format(
                "the target's C library ('{}', {}) comes from the "
                "dependency graph, and the resolved compiler ('{}') has no "
                "way to stop its own driver from also searching the host's "
                "C library headers",
                state.resolvedTargetSide.cAbi.interfaceName,
                state.resolvedTargetSide.cAbi.impl, state.tc->compiler_family()),
                "a host header can still satisfy an #include the graph's "
                "own headers do not, silently — a Clang-family toolchain "
                "closes that search entirely (docs/22 'Adaptation To The "
                "Resolved Target Side')",
                "add [toolchain] default = \"llvm@<version>\", or for one "
                "target only [target.<triple>] toolchain = \"llvm@<version>\"");
        }

        // REPORTED ONCE, NOT REFUSED. A program that never reaches an
        // availability check links and runs without the archive; refusing it
        // would trade a diagnosed hazard for a regression. The degradation
        // names the platform, the file and the package that supplies it.
        // The runtime routines of a program its loader runs are its own by
        // design, so their absence there is not a gap to report.
        if (auto okt = state.tc ? mcpp::toolchain::triple::parse(state.tc->targetTriple)
                                : std::optional<mcpp::toolchain::triple::Triple>{};
            state.resolvedTargetSide.compilerRuntime.absent() && state.tc
            && !(okt && okt->loader_supplies_os())) {
            auto tt = mcpp::toolchain::triple::parse(state.tc->targetTriple);
            mcpp::diag::degraded("target/compiler-runtime", std::format(
                "the toolchain payload carries no compiler runtime for {} "
                "(no libclang_rt.{}.a under its lib/clang/*/lib/darwin), and no "
                "package in the graph provides mcpp:compiler-runtime",
                state.tc->targetTriple,
                tt && tt->is_ios_simulator() ? "iossim" : "ios"),
                "a program that reaches an availability check "
                "(`__builtin_available`, or a system header that uses it) fails "
                "at link with `__isPlatformVersionAtLeast` undefined",
                "declare `llvm.compiler-rt-builtins` under the target's "
                "[target.'cfg(os = \"ios\")'.dependencies]");
        }

        // RECORDED ON THE TOOLCHAIN THE MOMENT IT IS KNOWN, because three
        // producers of a compile line need it and only one of them can see
        // `resolvedTargetSide`.
        //
        // `flags.cppm` reads `plan.targetSide` directly; the std module build
        // (`mcpp.toolchain.stdmod`) and the build.mcpp host helper cannot —
        // they are in the toolchain layer and take a `Toolchain`. Giving them a
        // second way to derive the answer is exactly the shape this release
        // exists to remove, so the answer travels on the value they already
        // share.
        //
        // HERE AND NOT LATER: `ensure_built` runs at :7368 and every compile
        // line is assembled after it. A std BMI built against a different C
        // library than its importers is what e2e 181 catches.
        if (state.tc) state.tc->cAbiPrebuilt = state.resolvedTargetSide.cAbi.prebuilt();
    return {};
}

// What a layer only the tests reach gives: the dev-only packages' own units and
// the test units of the root and the selected members (`testBuild`).
static void for_tests(PrepareState& state, const mcpp::modgraph::UsageRequirements& usage) {
    for (std::size_t i = 0; i < state.packages.size(); ++i) {
        auto& p = state.packages[i];
        auto& to = p.devOnly ? p.privateBuild : p.testBuild;
        if (!p.devOnly && i != 0 && !p.selectedMember) continue;
        state.appendUniquePaths(to.includeDirs, usage.includeDirs);
        state.appendUniquePaths(to.includeDirsAfter, usage.includeDirsAfter);
        state.appendUniqueFlags(to.cflags, usage.cflags);
        state.appendUniqueFlags(to.cxxflags, usage.cxxflags);
    }
}

// THE PACKAGE THAT RESOLVED AS THE KERNEL-ABI LAYER AND STATES ITS INTERFACES;
// null when none states them. The list comes from the package that resolved as
// the layer, not from the first one in the graph that stated one: a graph may
// carry more than one candidate (a workspace member beside a dependency, a
// second implementation behind a feature that did not activate), and only one
// is the provider this build uses. `impl` is `name@version`; the name is what
// precedes the separator, so `openkal` is not matched against `openkal-linux`.
static const mcpp::modgraph::PackageRoot* kernel_abi_provider(const PrepareState& state) {
    for (auto const& pkg : state.packages) {
        if (pkg.manifest.kernelAbiProvidesInterfaces.empty()) continue;
        if (!state.resolvedTargetSide.kernelAbi.impl.empty()) {
            auto const& impl = state.resolvedTargetSide.kernelAbi.impl;
            const auto at = impl.find('@');
            const auto implName = at == std::string::npos ? impl : impl.substr(0, at);
            if (implName != pkg.manifest.package.name) continue;
        }
        return &pkg;
    }
    return nullptr;
}

// THE KERNEL-ABI LAYER'S INTERFACES (design 2026-11-22 §3.17): its package's
// `[kernel-abi] provides-interfaces`, or, where the layer is the system itself,
// the system's statement (`[[platform.system]] interfaces`). One list answers
// `cfg(interface = …)`, the report and `mcpp why toolchain`. A package that
// states none, and a system that states none, provide every interface.
static void step9_kernel_abi_interfaces(PrepareState& state) {
    auto& l = state.resolvedTargetSide.kernelAbi;
    if (auto const* pkg = kernel_abi_provider(state)) {
        l.interfaces = pkg->manifest.kernelAbiProvidesInterfaces;
        l.interfacesStated = true;
        return;
    }
    if (l.absent() || l.fromGraph() || !state.tc) return;
    auto tt = mcpp::toolchain::triple::parse(state.tc->targetTriple);
    if (!tt) return;
    // The row's statement, then its system's.
    if (auto const* row = mcpp::toolchain::target::find_row(tt->str()); row && row->interfacesStated) {
        l.interfaces.assign(row->interfaces.begin(), row->interfaces.end());
        l.interfacesStated = true;
        return;
    }
    auto const* sys = mcpp::toolchain::target::find_system(tt->os);
    if (!sys || !sys->interfacesStated) return;
    l.interfaces.assign(sys->interfaces.begin(), sys->interfaces.end());
    l.interfacesStated = true;
}

static std::expected<void, std::string>
step9_target_side_include_broadcast(PrepareState& state, TargetSideGather& gather) {
    namespace tsd = mcpp::targetside;
        // ── The target side's include set is a property of the BUILD ─────────
        //
        // IT WAS ALREADY COMPUTED, AND IT REACHED EXACTLY ONE TRANSLATION
        // UNIT.
        //
        // A package that supplies a target-side layer publishes the headers the
        // whole target is built against — libc++'s, the C library's, the
        // architecture's. Those travel today as an ordinary `publicUsage`,
        // which propagates ALONG DEPENDENCY EDGES. So a workspace member that
        // depends on the provider receives them and a SIBLING DEPENDENCY
        // PACKAGE does not: `nlohmann.json` is not downstream of
        // `openkal-llvm-runtime`, it is beside it.
        //
        // The result is two flavours of BMI in one build — `std` compiled over
        // the target's libc++ (correct: the block at :7232 hands it exactly
        // this set) and the dependency packages compiled over the payload's.
        // Any unit importing both fails at the first template instantiation
        // that touches a declaration present in both header sets:
        //
        //     istream:1245: error: reference to 'space' is ambiguous
        //     note: candidate … xim-x-llvm/…/__locale:321
        //     note: candidate … openkal-llvm-runtime/…/__locale:302
        //
        // mcpp#514. Reproduced in twenty lines with no openkal at all: a path
        // package declaring `provides = ["mcpp:c++-abi=libc++"]` and one
        // `include_dirs` entry reaches the root and its own units, and reaches
        // no sibling dependency package.
        //
        // THE FIX IS THE ONE `mcpp.targetside` OPENS WITH: resolve once,
        // after the graph is known, and have every consumer read that one
        // value. A `publicUsage` describes what a library asks of ITS USERS; a
        // target side is beneath everything. Modelling the second as the first
        // is what made it edge-scoped.
        //
        // ONLY LAYERS THE GRAPH SUPPLIES. `Layer::fromGraph()` is the whole
        // condition. A payload-supplied layer already reaches every unit
        // through `mcpp.toolchain.hostflags`, and emitting it twice would put
        // the ordering of one decision in two places.
        {
            std::set<std::size_t> layerProviderIndices;
            auto note_layer = [&](tsd::CapLayer which, const tsd::Layer& resolved) {
                if (!resolved.fromGraph()) return;
                auto it = gather.byLayer.find(static_cast<int>(which));
                if (it != gather.byLayer.end() && !it->second.empty()) {
                    layerProviderIndices.insert(it->second.front().index);
                    if (which == tsd::CapLayer::CxxAbi)
                        state.cxxLayerProviderIndex = it->second.front().index;
                    if (which == tsd::CapLayer::CAbi)
                        state.cLayerProviderIndex = it->second.front().index;
                }
            };
            note_layer(tsd::CapLayer::CompilerRuntime, state.resolvedTargetSide.compilerRuntime);
            if (!state.kernelAbiForTestsOnly)
                note_layer(tsd::CapLayer::KernelAbi, state.resolvedTargetSide.kernelAbi);
            else if (auto it = gather.byLayer.find(static_cast<int>(tsd::CapLayer::KernelAbi));
                     it != gather.byLayer.end() && !it->second.empty())
                for_tests(state, state.packages[it->second.front().index].publicUsage);
            note_layer(tsd::CapLayer::CAbi,            state.resolvedTargetSide.cAbi);
            note_layer(tsd::CapLayer::CxxAbi,          state.resolvedTargetSide.cxx);
            state.layerProviderIndices.assign(layerProviderIndices.begin(), layerProviderIndices.end());

            for (auto idx : layerProviderIndices) {
                if (idx >= state.packages.size()) continue;
                auto const& provider = state.packages[idx];
                state.appendUniquePaths(state.targetSideUsage.includeDirs,
                                  provider.publicUsage.includeDirs);
                state.appendUniquePaths(state.targetSideUsage.includeDirsAfter,
                                  provider.publicUsage.includeDirsAfter);
                state.appendUniqueFlags(state.targetSideUsage.cflags,
                                  provider.publicUsage.cflags);
                state.appendUniqueFlags(state.targetSideUsage.cxxflags,
                                  provider.publicUsage.cxxflags);
            }

            // Into `privateBuild` and NOT into `publicUsage`.
            //
            // It is visible to the whole graph already, so it needs no further
            // propagation; and writing it into `publicUsage` would fold the
            // target side into the usage requirements of any library this
            // build packages — a promise about a different machine.
            //
            // APPENDED, so a package's own directories keep coming first.
            // The target side only has to precede the DRIVER's own defaults,
            // and those are always searched last.
            if (!state.targetSideUsage.includeDirs.empty()
                || !state.targetSideUsage.includeDirsAfter.empty()
                || !state.targetSideUsage.cflags.empty()
                || !state.targetSideUsage.cxxflags.empty()) {
                // System headers (D17): the layers are beneath every package,
                // after the dependencies' and before the driver's own. Held
                // apart so that dependencies gathered later still come first.
                for (auto& p : state.packages) {
                    p.privateBuild.includeDirsLayer = state.targetSideUsage.includeDirs;
                    state.appendUniquePaths(p.privateBuild.includeDirsAfter,
                                      state.targetSideUsage.includeDirsAfter);
                    state.appendUniqueFlags(p.privateBuild.cflags,
                                      state.targetSideUsage.cflags);
                    state.appendUniqueFlags(p.privateBuild.cxxflags,
                                      state.targetSideUsage.cxxflags);
                }
            }
        }

        // `__OPENKAL__` AND THE REALISED [c-abi] ENVIRONMENT — design
        // 2026-09-18 §2.1, §3.2-§3.4. Broadcast into every package's OWN
        // `privateBuild`, the same channel `targetSideUsage` just used above:
        // it reaches that package's C/C++ compiles AND its dependency scan
        // (`mcpp.modgraph.scanner` reads `privateBuild.cflags`/`cxxflags`),
        // and it is APPENDED, so it follows every flag the package wrote for
        // itself and the driver's own defaults still come last.
        //
        // `c-environment = "platform"` (§3.4) opts a package OUT of the
        // [c-abi] REALISATION ONLY — `__OPENKAL__` still reaches it, because
        // the exception is about the C environment a package's headers see,
        // not about whether its own code may call `kal_*`. The base command
        // line these tokens are appended to is untouched either way, which is
        // what keeps a package that declares neither field byte-identical to
        // a build before this feature existed.
        //
        // ALSO INTO `privateBuild.asmflags` (openkal-musl spike, post-review):
        // the environment is a property of the TARGET, so it has to reach
        // every translation unit built for that target, assembly (.S/.s)
        // included — assembly is preprocessed with the same macros, and real
        // code selects on them (openkal-musl's own `okm_setjmp.S`; upstream
        // libunwind's `assembly.h`). `cflags`/`cxxflags` do not reach a .S
        // file wholesale (`mcpp.build.compile_commands::unit_asm_flags` keeps
        // only their -D/-U/-I words, on purpose — a -std= or -O token meant
        // for the C compiler has no meaning for GAS), so the object-format
        // and wchar-width tokens have to be named again here, into the
        // channel `unit_asm_flags` passes through UNFILTERED. `__OPENKAL__`
        // needs no second copy: it is a -D, and the -D/-U/-I filter already
        // carries it from `cflags` into every assembly unit.
        //
        // Every token in `cEnvTokens`/`cEnvBuiltinsTokens` was checked against
        // clang's GAS (`-x assembler-with-cpp`) front end before this was
        // written (`--target=`, `-f[no-]short-wchar`,
        // `-fno-builtin-memset_pattern16`) and none is rejected — so nothing
        // here is filtered a second time; if a future token IS GAS-hostile,
        // `cenv::realise` is where to split it, not this broadcast.
        // THE MACROS THIS ENGINE DEFINES --- the contract, the rules for
        // reading them and the reason each one exists rather than a manifest
        // key, are `mcpp.toolchain.predefines`. That module is the
        // specification and the implementation of the same thing, so this
        // site decides only WHERE the tokens go, never WHICH they are.
        if (state.tc) {
            std::string targetOs;
            if (auto ttOs = mcpp::toolchain::triple::parse(state.tc->targetTriple))
                targetOs = ttOs->os;
            const auto engineDefines =
                mcpp::toolchain::predefines::define_tokens(
                    targetOs, state.tc->kernelAbiIsOpenkal);
            // Into `cflags`/`cxxflags` only: these are all `-D`, and the
            // channel that builds an assembly unit's flags keeps the -D/-U/-I
            // words of those two (`compile_commands::unit_asm_flags`), so a
            // second copy here would put each one on a `.S` line twice.
            for (auto& p : state.packages) {
                state.appendUniqueFlags(p.privateBuild.cflags,   engineDefines);
                state.appendUniqueFlags(p.privateBuild.cxxflags, engineDefines);
            }
            if (state.kernelAbiForTestsOnly) {
                mcpp::modgraph::UsageRequirements kernel;
                for (auto const& d : mcpp::toolchain::predefines::define_tokens(targetOs, true))
                    if (std::ranges::find(engineDefines, d) == engineDefines.end()) {
                        kernel.cflags.push_back(d);
                        kernel.cxxflags.push_back(d);
                    }
                for_tests(state, kernel);
            }
        }

        // THE CONTRACT'S TARGET SIDE: everything above that every unit receives,
        // in one set, for `${mcpp.contract}` (a foreign build compiling for the
        // target reads it there; docs/30). The C environment is the default
        // one: `c-environment = "platform"` is a package's own exception.
        state.contractTargetSide = state.targetSideUsage;
        if (state.tc) {
            std::string contractOs;
            if (auto ttOs = mcpp::toolchain::triple::parse(state.tc->targetTriple))
                contractOs = ttOs->os;
            const auto defines = mcpp::toolchain::predefines::define_tokens(
                contractOs, state.tc->kernelAbiIsOpenkal);
            for (auto* words : {&state.contractTargetSide.cflags, &state.contractTargetSide.cxxflags}) {
                state.appendUniqueFlags(*words, defines);
                state.appendUniqueFlags(*words, state.tc->cEnvTokens);
                state.appendUniqueFlags(*words, state.tc->cEnvBuiltinsTokens);
            }
            state.appendUniqueFlags(state.contractTargetSide.asmflags, state.tc->cEnvTokens);
            state.appendUniqueFlags(state.contractTargetSide.asmflags, state.tc->cEnvBuiltinsTokens);
        }

        if (state.tc && (state.tc->kernelAbiIsOpenkal || !state.tc->cEnvTokens.empty()
                   || !state.tc->cEnvBuiltinsTokens.empty())) {
            for (auto& p : state.packages) {
                // `__OPENKAL__` is emitted above, with the rest of the
                // engine's own defines; it is NOT subject to the
                // `c-environment = "platform"` exception below, because that
                // exception is about which C environment a package's headers
                // see, not about whether its code may call `kal_*`.
                if (p.manifest.cEnvironment == "platform") continue;
                state.appendUniqueFlags(p.privateBuild.cflags, state.tc->cEnvTokens);
                state.appendUniqueFlags(p.privateBuild.cxxflags, state.tc->cEnvTokens);
                state.appendUniqueFlags(p.privateBuild.asmflags, state.tc->cEnvTokens);
                state.appendUniqueFlags(p.privateBuild.cflags, state.tc->cEnvBuiltinsTokens);
                state.appendUniqueFlags(p.privateBuild.cxxflags, state.tc->cEnvBuiltinsTokens);
                state.appendUniqueFlags(p.privateBuild.asmflags, state.tc->cEnvBuiltinsTokens);
            }
        }
    return {};
}

static std::expected<void, std::string>
step9_kernel_abi_interface_enumeration(PrepareState& state) {
        // INTERFACE ENUMERATION — THE RESOLUTION-TIME HALF OF THE CAPABILITY
        // MODEL (design 2026-09-20 §5.5; openkal SPEC 0.14 §3.3, §6.2).
        //
        // A package states which interfaces of the `kernel-abi` layer it uses;
        // the package that supplies the layer states which it provides. This
        // engine compares the two sets and knows no member of either: the
        // names belong to the specification that owns the layer, and one may
        // be added to it without a release of this engine.
        //
        // THE QUESTION IS ANSWERED HERE BECAUSE HERE IS WHERE THE ANSWER FIRST
        // EXISTS. §6.2 tabulates three times and states that each is the
        // earliest at which its information exists; "may this program be built
        // against this implementation" is the first of them. Source asking the
        // same question with `#ifdef` asks it during preprocessing, earlier
        // than any answer, which is why each macro-shaped answer to it has had
        // to be replaced by the next one.
        //
        // SILENT WHEN NOTHING DECLARES ANYTHING. A graph in which no package
        // writes `[kernel-abi]` reaches neither loop below, so this addition
        // changes no command line and no diagnostic for every project built
        // before it.
        // THE LIST COMES FROM THE PACKAGE THAT RESOLVED AS THE LAYER, NOT
        // FROM THE FIRST ONE IN THE GRAPH THAT STATED ONE. A graph may
        // carry more than one candidate for a layer — a workspace member
        // beside a dependency, a second implementation reached through a
        // feature that did not activate — and only one of them is the
        // provider this build resolved. Reading whichever came first in
        // `packages` would compare a consumer's requirements against an
        // implementation the build is not using, which is a wrong answer
        // rather than a missing one.
        std::vector<std::string> providedInterfaces;
        std::string providerId;
        if (auto const* pkg = kernel_abi_provider(state)) {
            providedInterfaces = pkg->manifest.kernelAbiProvidesInterfaces;
            providerId = pkg->manifest.package.name;
        }
        // A REQUIREMENT NOBODY ANSWERED IS SAID SO, because otherwise
        // "yes" and "never asked" are the same reading.
        //
        // Three situations exist and two of them build: the provider
        // states a list and it contains the requirement (build); it
        // states a list and does not (refuse, below); it states nothing
        // at all (build, and until this note, in silence). The third is
        // deliberate --- `provides-interfaces` is younger than the
        // implementations that exist, and a graph that has not adopted it
        // must keep building --- but a consumer reading a green build
        // cannot tell it from the first. One line closes that, and it
        // costs nothing to a graph where the provider does declare.
        std::size_t uncheckedRequirements = 0;
        for (auto& pkg : state.packages) {
            if (pkg.buildTimeOnly) continue;
            const auto& need = pkg.manifest.kernelAbiRequiresInterfaces;
            if (need.empty()) continue;
            if (providerId.empty()) {
                uncheckedRequirements += need.size();
                continue;
            }
            auto missing = mcpp::targetside::interfaces_not_provided(
                need, providedInterfaces);
            if (missing.empty()) continue;
            refusal::record(refusal::Code::InterfaceNotProvided);
            std::string names;
            for (auto const& mI : missing) {
                names += "\n         ";
                names += mI;
            }
            // THE CODE IS PRINTED, THE WAY E0006 IS, BECAUSE SOMETHING
            // READS THIS. A refusal that only a person can recognise
            // forces every machine consumer to match prose --- and prose
            // that a package's own compile error could coincidentally
            // contain. The mcpp-index compatibility measurement
            // distinguishes "this graph does not supply what the member
            // asked for" from "the member did not build" on exactly this
            // token, and that distinction decides whether a member counts
            // against a compatibility figure.
            // THE LABEL SAYS WHICH IMPLEMENTATION WAS RESOLVED, NOT
            // "provided by". The missing names are listed immediately
            // above it, and `provided by fakekernel` under `openkal.space`
            // reads as the statement that fakekernel provides it --- the
            // exact opposite of what this refusal is about. Read once,
            // rendered, which is the only way that kind of defect is
            // visible: every assertion on this message matches an
            // identifier inside it, and an identifier is in the right
            // place under either wording.
            return std::unexpected(std::format(
                "'{}' requires interfaces the resolved implementation does "
                "not provide. [interface-not-provided]{}\n"
                "       the resolved implementation is {} ({} interface{}), "
                "and none of those listed above is among them.\n"
                "       This is refused before anything is compiled "
                "because dependency resolution is the earliest time the "
                "question can be answered. Select an implementation that "
                "provides them, or remove them from [kernel-abi] "
                "requires-interfaces in '{}'.",
                pkg.manifest.package.name, names, providerId,
                providedInterfaces.size(),
                providedInterfaces.size() == 1 ? "" : "s",
                pkg.manifest.package.name));
        }

        if (uncheckedRequirements > 0) {
            // THE IMPLEMENTATION IS NAMED FROM THE RESOLVED LAYER, not
            // from whichever package happened to be first: the note has
            // to say WHOSE silence this is, or a reader cannot act on it.
            const auto& impl = state.resolvedTargetSide.kernelAbi.impl;
            mcpp::ui::info("note", std::format(
                "kernel-abi interfaces: {} states none, {} requirement{} "
                "unchecked",
                impl.empty() ? std::string("the resolved implementation")
                             : impl,
                uncheckedRequirements,
                uncheckedRequirements == 1 ? "" : "s"));
        }
    return {};
}

namespace {
thread_local std::optional<std::string> g_targetRestart;
}

std::optional<std::string> take_target_restart() {
    auto r = std::move(g_targetRestart);
    g_targetRestart.reset();
    return r;
}

static std::expected<void, std::string> cabi_identity(PrepareState& state) {
    namespace tt = mcpp::toolchain::triple;
    namespace tsd = mcpp::targetside;
    auto const& ts = state.resolvedTargetSide;
    if (ts.cAbi.absent() || !ts.cAbi.fromGraph() || ts.cAbi.interfaceName.empty()) return {};
    // A native build keeps its identity unless a platform supplies the C
    // library (SPEC-016 §4.7): the graph's own C library in a native build is
    // the project's arrangement, reported as such.
    const bool requested = !state.overrides.target_triple.empty();
    if (!requested && !state.platform.active) return {};
    auto id = tt::parse(requested ? state.overrides.target_triple : tt::host_triple().str());
    if (!id || id->is_freestanding() || id->loader_supplies_os()) return {};
    if (tsd::c_abi_request_satisfied(id->env.empty() ? tsd::payload_libc_name(id->os, id->env) : id->env,
                                     ts.cAbi.interfaceName))
        return {};
    const std::string env = ts.cAbi.interfaceName == "glibc" ? std::string("gnu") : ts.cAbi.interfaceName;
    const auto row = std::format("{}-{}-{}", id->arch, id->os, env);
    if (!mcpp::toolchain::target::find_row(row))
        return {};
    // A WRITTEN C LIBRARY IS THE PROJECT'S SPELLING AND STAYS: the mismatch is
    // reported (the target report's `asks for the ... C ABI`), not refused --
    // refusing broke every configuration spelling the host's identity over a
    // graph-supplied C library (e2e 282). Only a request that names none
    // follows the C library.
    if (!state.requestedCAbi.empty()) return {};
    if (state.overrides.target_request) return {};   // the second pass: the row it was given
    g_targetRestart = row;
    return std::unexpected(std::string("mcpp:target-restart"));
}

static std::expected<void, std::string>
step9_layering_and_requirement_checks(PrepareState& state, TargetSideGather& gather) {
    namespace tsd = mcpp::targetside;
        if (auto why = tsd::check_layering(state.resolvedTargetSide)) {
            refusal::record(refusal::Code::LayerOrdering);
            return std::unexpected(*why);
        }
        // RULE ONE, FOR A STATED BASE (design 2026-10-23 §2.4, SPEC-002 §3.1):
        // a base that supplies the C library is a supplier, and a second one
        // in the graph is two C libraries in one image. The row's own column
        // stands down for a graph supplier (§3.5 of SPEC-002); a STATED base
        // does not, so the two are named and the build refused.
        if (const auto& b = state.tc->base; b.stated() && gather.in.cAbi
            && (b.form == mcpp::toolchain::base::Form::Path
                || b.form == mcpp::toolchain::base::Form::Locator
                || b.form == mcpp::toolchain::base::Form::Package)
            && b.address != mcpp::toolchain::base::Address::MsvcRoots
            && b.address != mcpp::toolchain::base::Address::AppleIsysroot
            // The base IS the graph's supplier there, or gave way to it
            // (`take_graph_base`).
            && b.address != mcpp::toolchain::base::Address::Graph) {
            refusal::record(refusal::Code::TargetBase);
            return std::unexpected(std::format(
                "the C library is supplied twice: sysroot {}{} ← {} and graph {} ← {}@{}.\n"
                "       One image has one C library. Drop the sysroot statement, or the package "
                "that provides `mcpp:c-abi`.",
                b.libc.empty() ? std::string("(unmeasured)") : b.libc,
                b.libcVersion.empty() ? std::string{} : " " + b.libcVersion, b.text,
                gather.in.cAbi->interfaceName.empty() ? gather.in.cAbi->name
                                                      : gather.in.cAbi->interfaceName,
                gather.in.cAbi->name, gather.in.cAbi->version));
        }
        // REQUIREMENTS ARE CHECKED BEFORE ANYTHING IS COMPILED, WHICH IS THE
        // WHOLE POINT OF DECLARING THEM. The combination this rejects — a C++
        // runtime configured for one compiler family being handed to another —
        // otherwise fails inside that runtime's own headers, in a message that
        // names a file the reader has never opened and no decision mcpp made.
        // The origin travels with the check: reaching a compiler-layer refusal
        // now means the project stated its own compiler, and the remedy has to
        // name that statement rather than a global default it is not using.
        if (auto why = tsd::check_requirements(
                state.resolvedTargetSide, gather.requirements,
                tc_origin_is_user_explicit(state.tcOrigin) ? tc_origin_name(state.tcOrigin)
                                                     : std::string_view{})) {
            refusal::record(refusal::Code::LayerRequirement);
            return std::unexpected(*why);
        }
        if (auto why = tsd::check_layer_cycle(state.resolvedTargetSide, gather.requirements)) {
            refusal::record(refusal::Code::LayerCycle);
            return std::unexpected(*why);
        }
        // The islands: packages whose private C++ requirement the graph's C++
        // layer does not meet. Verified where their objects and the image
        // exist (phase 13 and after the link), not here.
        state.cxxIslands = tsd::cxx_islands(state.resolvedTargetSide, gather.requirements);
        // A WARNING, NOT A REFUSAL. The graph decides the C library either
        // way, so the segment is ignored rather than violated and the artifact
        // is the same with or without it. Refusing was tried and broke every
        // project spelling the host target `x86_64-linux-gnu` — which is what
        // `mcpp toolchain list` prints, and therefore what people write.
        // THE IDENTITY FOLLOWS THE C LIBRARY (SPEC-016 §5, I5). A C library the
        // graph or the platform supplies, under a system whose env names its C
        // library, and a row that names it: a request that wrote no env is
        // prepared again for that row; one that wrote another is refused, since
        // an identity is not replaced and cannot name what is not linked.
        if (auto conflict = cabi_identity(state); !conflict) return std::unexpected(conflict.error());
        if (auto why = tsd::check_request(state.resolvedTargetSide))
            mcpp::diag::warning("target", *why);
    return {};
}

// The refusal held since toolchain resolution, released as soon as the other
// half of its question has an answer: the target side. A payload on this
// machine does not produce this target; if the graph does not supply the
// target's system either, then nothing does and the diagnosis stands. It comes
// before every decision that presumes a system to build for -- the kernel
// headers above all, which would otherwise refuse first and name a remedy that
// cannot help (e2e 890 on a macOS host).
static std::expected<void, std::string> step9_host_cannot_serve(PrepareState& state) {
    if (!state.unservedTargetDiagnosis.empty() && !state.resolvedTargetSide.system_from_graph()) {
        refusal::record(refusal::Code::HostCannotServe);
        return std::unexpected(state.unservedTargetDiagnosis);
    }
    return {};
}

static void
step9_pin_and_linkage_diagnostics(PrepareState& state) {
        // THE TARGET AND THE COMPILER ARE NOT BOUND TOGETHER, AND THE
        // TARGET ROW'S CONVENTION IS A FALLBACK RATHER THAN A RULE.
        //
        // A row pins a toolchain because the payload that toolchain belongs to
        // is what supplies THAT TARGET'S C library. A project whose target side
        // comes from its dependency graph does not use that payload, so the
        // substitution was unnecessary — and this is the first line at which
        // that is knowable, because it is the first line at which the graph
        // exists.
        //
        // The decision itself is NOT revised here. `tc` has been read and
        // mutated at 39 sites between its resolution and this point — the
        // effective triple, the cross flag, the target sysroot, the MSVC
        // runtime contract — and re-resolving it here would redo all of them
        // out of order. Deferring the CHOICE the way the target side itself was
        // deferred is the structural fix and is its own change; until then the
        // user is told what happened and how to state the preference once.
        //
        // AND NOT FOR A ROW WHOSE PIN IS A CAPABILITY, WHERE BOTH HALVES OF
        // THIS SENTENCE ARE FALSE.
        //
        // The warning says the default "would have served" the target and then
        // tells the reader to declare it. On a capability row neither holds:
        // nothing but the pinned payload can emit the target at all, and the
        // declaration it suggests is REFUSED by the capability gate a few
        // hundred lines above -- so following the advice replaces a warning
        // with an error.
        //
        // Measured on `openkal-linux` built for `x86_64-linux-android`, whose
        // target side does come from the graph:
        //
        //   warning: ... so gcc@16.1.0 would have served x86_64-linux-android.
        //            State the preference: [target.x86_64-linux-android]
        //                                  toolchain = "gcc@16.1.0"
        //   $ (declaring exactly that)
        //   error: target 'x86_64-linux-android' cannot be emitted by
        //          'gcc@16.1.0'.
        //
        // The first claim is false on its own terms too: this gcc payload
        // cannot emit an Android object whatever the graph supplies. `graph`
        // answers "who supplies the SYSTEM", and a capability pin answers "who
        // can emit the FORMAT AND THE SYSTEM" -- two questions, and only the
        // second one decides whether a substitution was avoidable.
        const bool pinIsCapability = [&] {
            auto tt = mcpp::toolchain::triple::parse(state.resolvedTargetCanonical);
            return tt && tt->pin_is_capability();
        }();
        // AND NOT WHEN THE PIN IS THE PLATFORM'S (SPEC-013 §4.5): the platform
        // is what supplies the system here, and its toolchain is part of that
        // statement, not a row's guess made before the graph was known.
        if (!state.pinReplacedDefault.empty()
            && state.resolvedTargetSide.system_from_graph()
            && !pinIsCapability && !state.platformToolchainPin) {
            mcpp::diag::warning("toolchain", std::format(
                "this project's target side comes from its dependency graph, so "
                "{} would have served {}.\n"
                "       mcpp used the target row's convention because the graph "
                "is not known when the\n"
                "       toolchain is chosen. State the preference for this "
                "target to skip the substitution:\n"
                "           [target.{}]\n"
                "           toolchain = \"{}\"",
                state.pinReplacedDefault, state.resolvedTargetCanonical,
                state.resolvedTargetCanonical, state.pinReplacedDefault));
        }

        // A request that cannot be honoured is said so rather than dropped.
        //
        // Measured 2026-08-23: `linkage = "dynamic"` on a project whose system
        // comes from the graph produced a statically linked artifact and
        // printed nothing. The outcome is correct — the graph supplies its
        // libraries as objects compiled into this build, and there is no shared
        // object for a loader to resolve at run time — but a directive that has
        // no effect and no diagnostic is indistinguishable from one that was
        // never read.
        //
        // THE C LIBRARY IS THE LAYER THIS DEPENDS ON, NOT "THE SYSTEM".
        // `system_from_graph()` spans two layers, and the arrangement that
        // separates them is real: a backend running ON a platform takes its
        // kernel interface from the graph while the C library stays the
        // payload's. Measured 2026-08-25 on exactly that project — the
        // predicate was true, this warning printed "The artifact is static",
        // and the artifact had three DT_NEEDED entries including `libc.so.6`.
        // The reason the message gives is a property of the C library alone:
        // a payload libc has a shared object, so `dynamic` is honoured and
        // there is nothing to warn about. Same shape as the three defects this
        // release fixes — see `TargetSide::system_from_graph`'s own note.
        if (state.resolvedTargetSide.cAbi.fromGraph()
            && state.m->buildConfig.linkage == "dynamic")
            mcpp::diag::warning("build", 
                "`linkage = \"dynamic\"` has no effect when the "
                "target's system comes from the dependency graph: those "
                "packages are compiled into this build as objects, and there "
                "is no shared object to link against. The artifact is static.");
}

static std::expected<void, std::string>
step9_same_os_check_and_report(PrepareState& state) {
    namespace tsd = mcpp::targetside;
        // Reported, and reported HERE rather than recorded in a manifest field.
        //
        // A line a project writes states an intention, and it goes stale the
        // moment the packages beneath it change — a program that names its C
        // library by name is naming a transitive dependency it did not choose.
        // This states the outcome, so it cannot be stale, and it answers a
        // question that until now had no answer at all: reading every manifest
        // in the graph did not tell anyone what would end up on the link line,
        // because three places derived it separately and could disagree.
        //
        // AND IT PRINTS ONLY WHAT IS NOT ORDINARY. A zero-configuration build
        // resolves all five layers from one compiler payload, and five lines
        // reading `(payload)` answer a question nobody asked. `MCPP_VERBOSE`
        // prints them all; a diagnostic always does.
        // THE REQUESTED TARGET AND THE RESOLVED ONE MUST NAME THE SAME
        // OPERATING SYSTEM, AND UNTIL THIS LINE NOTHING CHECKED.
        //
        // Measured 2026-08-25 in CI, on a machine that had installed only a
        // native gcc — the report itself said it, and the build carried on:
        //
        //     Target x86_64-windows-gnu → x86_64-unknown-linux-gnu
        //     …
        //     src/stream.cpp:68:9: error: 'GetFileType' was not declared
        //
        // Two operating systems on one line. The cross payload was absent, so
        // resolution fell back to the host compiler, and Windows sources were
        // compiled for Linux; the failure surfaced a hundred lines later as an
        // undeclared identifier, naming a symbol rather than the decision.
        // openkal-uefi hit the same fallback at the linker
        // (`ld: unrecognized option '--subsystem'`).
        //
        // THE REPORT ALREADY HELD THE EVIDENCE — this asserts on it rather
        // than deriving the question again. A refusal here costs one line; the
        // alternative is a message about a Win32 function, in a file the reader
        // did not write, for a decision made in this one.
        //
        // Scope is deliberately the OS and not the whole triple: an ABI or
        // vendor difference between `x86_64-windows-gnu` and
        // `x86_64-w64-windows-gnu` is the normalisation this very line reports,
        // and refusing on it would reject every correct cross build.
        // THE NAME THE REPORT PRINTS, DERIVED ONCE AND USED BY BOTH.
        //
        // The first version of this guard read `resolvedTargetCanonical`
        // directly while the report below chose among three sources. They
        // agreed on the machine it was written on and disagreed in CI, where
        // the canonical string was empty and the report still named the target
        // from `targetDisplayName` — so the report showed the mismatch and the
        // guard, asking a different variable, saw nothing to refuse. One fact,
        // derived twice: the shape this whole release exists to remove.
        const std::string reportedTargetName =
            !state.targetDisplayName.empty()
                ? state.targetDisplayName
                : (state.resolvedTargetCanonical.empty()
                       ? (state.tc ? state.tc->targetTriple : std::string{})
                       : state.resolvedTargetCanonical);
        if (!state.resolvedTargetSide.llvmTriple.empty()
            && !reportedTargetName.empty()) {
            auto want = mcpp::toolchain::triple::parse(reportedTargetName);
            auto got  = mcpp::toolchain::triple::parse(
                            state.resolvedTargetSide.llvmTriple);
            // The inputs, when asked for. A guard that declines to fire and a
            // guard that was never reached read the same from outside.
            if (mcpp::log::is_verbose())
                mcpp::ui::info("Target", std::format(
                    "same-OS check: '{}'(os={}) vs '{}'(os={})",
                    reportedTargetName, want ? want->os : "<unparsed>",
                    state.resolvedTargetSide.llvmTriple, got ? got->os : "<unparsed>"));
            // A program its loader runs is compiled for no operating system
            // by design (`<arch>-unknown-none-elf`): the loader is its environment.
            const bool okImage = want && got && want->loader_supplies_os() && got->is_freestanding();
            // A row a platform defines states the triple its compiler is given
            // (SPEC-016 §2); that triple's system is the one to compare.
            const bool stated = want && got && want->defined()
                && [&] { auto c = mcpp::toolchain::triple::parse(want->llvm_triple()); return c && c->os == got->os; }();
            if (want && got && !want->os.empty() && !got->os.empty()
                && want->os != got->os && !okImage && !stated) {
                refusal::record(refusal::Code::OsMismatch);
                // A row no built-in provider serves is a platform's to serve
                // (E4): the remedy is the platform, not a toolchain.
                if (want->c_library_by_platform())
                    return std::unexpected(std::format(
                        "target '{}' is served by a platform, and none is selected for it.\n"
                        "       Its C library and C++ run-time are the system's own, which a "
                        "platform package states\n"
                        "       (a sysroot and the layers over it). Select one with\n"
                        "           [target.{}]\n"
                        "           platform = \"<package>@<version>\"   # or {{ path = \"...\" }}\n"
                        "       `mcpp why target --target {}` lists the candidates.",
                        reportedTargetName, reportedTargetName, reportedTargetName));
                return std::unexpected(std::format(
                    "target '{}' resolved to a toolchain for '{}'.\n"
                    "       Those are different operating systems, so nothing "
                    "built here would be for\n"
                    "       the target that was asked for. No payload on this "
                    "host produces '{}',\n"
                    "       and mcpp will not substitute the host's.\n"
                    "       install one with `mcpp toolchain install <family> "
                    "<version>`, or name it\n"
                    "       explicitly with `[target.{}] toolchain = \"…\"`.",
                    reportedTargetName, state.resolvedTargetSide.llvmTriple,
                    reportedTargetName, reportedTargetName));
            }
        }
        // A layer whose package the platform added is the platform's in the
        // report (SPEC-013 §9), whatever else the graph holds.
        if (state.platform.active) {
            auto injected = [&](std::string_view impl) {
                const auto name = impl.substr(0, impl.find('@'));
                for (auto const& q : state.platformInjected) {
                    const std::string_view qs = q;
                    const auto shortName = qs.substr(qs.find('.') == std::string_view::npos ? 0 : qs.find('.') + 1);
                    if (name == qs || name == shortName) return true;
                }
                return false;
            };
            for (auto* l : { &state.resolvedTargetSide.compilerRuntime, &state.resolvedTargetSide.kernelAbi,
                             &state.resolvedTargetSide.cAbi, &state.resolvedTargetSide.cxx })
                if (l->fromGraph() && injected(l->impl)) l->byPlatform = true;
        }
        // The request as written and the identity it selected; the identity is
        // the canonical name the rest of the report and the output directory use.
        const auto& choice = state.targetChoice;
        const bool selected = !choice.identity.empty();
        mcpp::ui::info("Target", tsd::format_report(
            state.resolvedTargetSide, selected ? choice.identity : reportedTargetName,
            mcpp::log::is_verbose(), selected ? choice.request : std::string_view{},
            choice.fallback ? std::string_view(choice.why) : std::string_view{}));
    return {};
}

static std::expected<void, std::string>
step9_platform_sdk_closure_visibility(PrepareState& state) {
        // CLOSURE VISIBILITY — design §6. Distinct from the five-layer
        // report above: a platform dependency is not a LAYER (no engine
        // vocabulary names it, and `mcpp.targetside` — the pure, layer-only
        // module the report above comes from — stays that way), it is an
        // ORDINARY package that happens to declare `provides =
        // ["platform-sdk"]`. That is the precise, machine-checkable
        // definition this build uses: a package brings a platform
        // dependency if and only if it says so, the same way a package
        // states any other capability (docs/22, "provides"). Nothing infers
        // this from header paths or link flags, because inference here would
        // have exactly the silent-typo failure mode the reserved `mcpp:`
        // prefix exists to avoid for the five layers — except this
        // capability is deliberately UNPREFIXED, because it names no layer
        // this engine resolves, only a fact a package states about itself.
        std::vector<std::string> platformDeps;
        for (auto& pkg : state.packages) {
            if (std::ranges::find(pkg.manifest.provides, "platform-sdk")
                == pkg.manifest.provides.end())
                continue;
            platformDeps.push_back(pkg.manifest.package.version.empty()
                ? pkg.manifest.package.name
                : std::format("{}@{}", pkg.manifest.package.name,
                              pkg.manifest.package.version));
        }
        if (!platformDeps.empty() || mcpp::log::is_verbose()) {
            std::string joined;
            for (auto& d : platformDeps) {
                if (!joined.empty()) joined += ", ";
                joined += d;
            }
            mcpp::ui::info("Target", std::format(
                "             {:<17} {}", "platform-deps",
                joined.empty() ? std::string("—") : joined));
        }
        if (!platformDeps.empty()
            && state.m->buildConfig.platformDependencies == "refuse") {
            refusal::record(refusal::Code::PlatformDependency);
            std::string joined;
            for (auto& d : platformDeps) {
                if (!joined.empty()) joined += ", ";
                joined += d;
            }
            return std::unexpected(std::format(
                "[build] platform-dependencies = \"refuse\", and the "
                "dependency graph brings {}: {}.\n"
                "       This build asked to be a closure entirely on its "
                "kernel-abi implementation and nothing else (design "
                "2026-09-18 §6).\n"
                "       Remove the dependency, remove the feature that "
                "pulled it in, or drop the refusal to allow it.",
                platformDeps.size() == 1 ? "a platform dependency"
                                         : "platform dependencies",
                joined));
        }
    return {};
}

static std::expected<void, std::string>
step9_kernel_abi_interfaces_and_requirements(PrepareState& state, TargetSideGather& gather) {
    if (auto r = step9_kernel_abi_interface_enumeration(state); !r)
        return std::unexpected(r.error());

    if (auto r = step9_layering_and_requirement_checks(state, gather); !r)
        return std::unexpected(r.error());

    step9_pin_and_linkage_diagnostics(state);

    if (auto r = step9_same_os_check_and_report(state); !r)
        return std::unexpected(r.error());

    return step9_platform_sdk_closure_visibility(state);
}

static std::expected<void, std::string> step9_layer_conditional_config(PrepareState& state) {
    // ── L1b: conditional sections whose predicate names a target-side layer ──
    //
    // The second half of the conditional axis, and it runs HERE for the same
    // reason the root build.mcpp below does: the target side is now resolved,
    // and from this point on everything that consumes build inputs — the P1689
    // scan, the `stdModuleFlags` collection, the fingerprint, `compute_flags` —
    // reads `packages[]` and `*m`, both of which are still writable.
    //
    // EVERY PACKAGE, NOT JUST THE ROOT. The build.mcpp mirror below patches
    // `packages[0]`, which is right for build.mcpp because a build program
    // speaks for its own package and the dep loop already handled the others.
    // Here the motivating case IS a dependency — a package supplying one C++
    // runtime over several C libraries — so patching only the root would leave
    // the one package this feature exists for unserved.
    //
    // `*m` as well as the snapshots: the plan reads the root's flags from
    // both, so a contribution reaching only one of them would reach some of
    // the root's commands and not others.
    // MUTATING `pkg.manifest` IS NOT ENOUGH, AND THAT IS THE WHOLE
    // DIFFICULTY OF A LATE PRODUCER. `makePackageRoot` snapshots the manifest's
    // build inputs into `privateBuild` / `linkUsage`, and the compile and link
    // edges read THOSE. The build.mcpp tail below solves the identical problem
    // with `directives::mark` + `fold_private_tail`, so this uses the same two
    // helpers rather than a second mechanism — measured first: writing only
    // `pkg.manifest.buildConfig` produced a build in which every layer
    // predicate matched and no flag reached the compiler.
    if (state.targetSideResolved) {
        auto layerCtx = state.cfgCtx();
        layerCtx.layersKnown     = true;
        layerCtx.compiler        = state.resolvedTargetSide.compiler.interfaceName;
        layerCtx.compilerRuntime = state.resolvedTargetSide.compilerRuntime.interfaceName;
        layerCtx.kernelAbi       = state.resolvedTargetSide.kernelAbi.interfaceName;
        layerCtx.cAbi            = state.resolvedTargetSide.cAbi.interfaceName;
        layerCtx.cxxAbi          = state.resolvedTargetSide.cxx.interfaceName;
        layerCtx.interfaces       = state.resolvedTargetSide.kernelAbi.interfaces;
        layerCtx.interfacesStated = state.resolvedTargetSide.kernelAbi.interfacesStated;
        // A REQUIREMENT A LAYER DECIDES IS CHECKED NOW, WHEN THE LAYERS ARE
        // KNOWN. `[target.'cfg(all(windows, compiler = "llvm"))'] requires =
        // ["mcpp:compiler-runtime=compiler-rt"]` states what one compiler needs
        // beneath it; the requirements above were gathered before any layer
        // resolved, and this table's was dropped without a word, so a graph
        // without the layer reached the link (`___chkstk_ms' undefined) rather
        // than this refusal naming the layer and its supplier.
        {
            namespace tsd = mcpp::targetside;
            std::vector<tsd::Requirement> layerRequirements;
            auto gather_from = [&](const mcpp::manifest::Manifest& pm) {
                const auto id = pm.package.version.empty()
                    ? pm.package.name
                    : std::format("{}@{}", pm.package.name, pm.package.version);
                for (auto const& entry : layer_conditional_requires(pm, layerCtx)) {
                    auto parsed = tsd::parse_capability(entry);
                    if (!parsed || !*parsed) continue;
                    tsd::Requirement r{ id, (*parsed)->layer, (*parsed)->interfaceName };
                    if (std::ranges::none_of(layerRequirements, [&](auto const& q) {
                            return q.requiredBy == r.requiredBy && q.layer == r.layer
                                && q.interfaceName == r.interfaceName; }))
                        layerRequirements.push_back(std::move(r));
                }
            };
            gather_from(*state.m);
            for (auto const& pkg : state.packages)
                if (!pkg.buildTimeOnly) gather_from(pkg.manifest);
            if (auto why = tsd::check_requirements(
                    state.resolvedTargetSide, layerRequirements,
                    tc_origin_is_user_explicit(state.tcOrigin) ? tc_origin_name(state.tcOrigin)
                                                         : std::string_view{})) {
                refusal::record(refusal::Code::LayerRequirement);
                return std::unexpected(*why);
            }
        }
        // The root manifest and its snapshots are both read by the plan, so a
        // contribution reaching the snapshots but not `*m` would reach some of
        // the root's commands and not others.
        merge_layer_conditional_config(*state.m, layerCtx);
        for (std::size_t p = 0; p < state.packages.size(); ++p) {
            auto& pkg        = state.packages[p];
            const auto mark  = state.markDirectiveTail(pkg.manifest);
            const auto ldN   = pkg.manifest.buildConfig.ldflags.size();
            const auto privN = pkg.manifest.buildConfig.privateIncludeDirs.size();
            if (!merge_layer_conditional_config(pkg.manifest, layerCtx)) continue;
            // cflags / cxxflags / include_dirs / include_dirs_after.
            state.foldDirectiveTailIntoPrivateBuild(pkg, pkg.manifest, mark);
            // ldflags: the link reads linkUsage, and the root's link line.
            const std::vector<std::string> tail(
                pkg.manifest.buildConfig.ldflags.begin() + static_cast<std::ptrdiff_t>(ldN),
                pkg.manifest.buildConfig.ldflags.end());
            pkg.linkUsage.ldflags.insert(pkg.linkUsage.ldflags.end(), tail.begin(), tail.end());
            if (p != 0 && !pkg.buildTimeOnly) add_link_flags(state, p, tail);
            // private_include_dirs: expanded at makePackageRoot and folded into
            // privateBuild.includeDirs, which is what keeps them OUT of
            // publicUsage. A conditional entry has to take the same route or a
            // vendored header overlay would reach every consumer — the blast
            // radius e2e 304 exists to hold.
            for (auto it = pkg.manifest.buildConfig.privateIncludeDirs.begin()
                            + static_cast<std::ptrdiff_t>(privN);
                 it != pkg.manifest.buildConfig.privateIncludeDirs.end(); ++it) {
                if (it->is_absolute()) {
                    auto n = *it; n.make_preferred();
                    if (std::ranges::find(pkg.privateBuild.includeDirs, n)
                        == pkg.privateBuild.includeDirs.end())
                        pkg.privateBuild.includeDirs.push_back(std::move(n));
                    continue;
                }
                for (auto& dir : mcpp::modgraph::expand_dir_glob(
                         pkg.root, it->generic_string()))
                    if (std::ranges::find(pkg.privateBuild.includeDirs, dir)
                        == pkg.privateBuild.includeDirs.end())
                        pkg.privateBuild.includeDirs.push_back(dir);
            }
        }
    }

    return {};
}

static std::expected<void, std::string> step9_dependency_link_forms(PrepareState& state) {
    // ── #519: which FORM does each dependency take in this build ────────────
    //
    // The decision itself lives in `mcpp.build.linkage_form`, which is a pure,
    // table-driven function with no filesystem and no manifest knowledge. What
    // happens here is only the two halves that need this scope: collecting the
    // facts, and MATERIALISING the answer.
    //
    // COMPUTED HERE, APPLIED AFTER THE SCAN (#642 E2). A build program that
    // generates a loader entry, or `dllimport` definitions, needs the form a
    // dependency takes, and the root's program runs next, before the scan.
    // Every input is final at this point: the requests are the root manifest's,
    // which no directive changes; the target facts are resolved; each
    // dependency's own build program has run, so its `ldflags` are complete;
    // and the layer-conditional sections above have been folded. What the scan
    // used to contribute, whether a package has sources of its own, is read
    // from the scanner's own selection (`package_source_files`), so the two
    // cannot disagree. The answers are stored in `dependencyLinkForms`; the
    // application after the scan and the root program's environment both read
    // them, and nothing resolves a second time.
    {
        namespace lf = mcpp::build::linkage_form;

        lf::Request request;
        if (auto parsed = lf::parse(state.m->buildConfig.dependencyLinkage))
            request.whole = *parsed;
        request.wholeIsExplicit = !state.m->buildConfig.dependencyLinkage.empty();
        // A LIBRARY PACKED FOR PROGRAMS OF THE SYSTEMS TOO (SPEC-014 §6.1) takes the
        // libraries it uses as images of their own, so that a process has one of
        // each; where the project states another form, that one holds.
        auto builds_shared = [](const mcpp::manifest::Manifest& mf) {
            return std::ranges::any_of(mf.targets, [](auto const& t) {
                return t.kind == mcpp::manifest::Target::SharedLibrary; });
        };
        if (!request.wholeIsExplicit && state.overrides.library_package
            && state.platform.fields.interfaceProgram.set
            && (builds_shared(*state.m) || std::ranges::any_of(state.packages, [&](auto const& pkg) {
                   return pkg.selectedMember && builds_shared(pkg.manifest); })))
            request.whole = lf::DepLinkage::Shared;
        // ONLY THE PROJECT'S EDGES. See DependencySpec::linkage — a package
        // deep in the graph imposing a whole-image layout on its consumer is a
        // supply-chain property, not a convenience. The project is the root
        // and the members of its workspace this build holds, selected or
        // reached (`PrepareState::statesLinkForms`, mcpp#1122): a member
        // reached through another member was read as a dependency, and one
        // workspace built a package in one form under `-p` and in the other
        // under `--workspace`. One configuration builds a package in one
        // form, so two members that ask for two forms of one package are
        // refused, naming both.
        //
        // Compared by the identity each declaration resolved to (its
        // namespace and name, written back after resolution), not by the key
        // spelled: `mcpplibs.foo` and `foo` are one package, and `a.foo` and
        // `b.foo` are two.
        struct Asked { lf::DepLinkage form; std::string by; };
        std::map<std::string, Asked, std::less<>> askedFor;
        auto requestEdges = [&](const mcpp::manifest::Manifest& mf, std::string_view who)
            -> std::expected<void, std::string> {
            for (auto const& [depName, spec] : mf.dependencies) {
                if (spec.linkage.empty()) continue;
                auto parsed = lf::parse(spec.linkage);
                if (!parsed) continue;
                auto shortKey = spec.shortName.empty() ? depName : spec.shortName;
                const auto identity = spec.namespace_.empty()
                    ? depName : spec.namespace_ + "." + shortKey;
                if (auto it = askedFor.find(identity);
                    it != askedFor.end() && it->second.form != *parsed)
                    return std::unexpected(std::format(
                        "dependency '{}' is to be linked as '{}' by '{}' and as "
                        "'{}' by '{}'.\n"
                        "       A configuration builds a package in one form: "
                        "state the same `linkage` in both.",
                        identity, lf::to_string(it->second.form), it->second.by,
                        lf::to_string(*parsed), who));
                askedFor.emplace(identity, Asked{*parsed, std::string(who)});
                request.perPackage[depName] = *parsed;
                request.perPackage.emplace(shortKey, *parsed);
            }
            return {};
        };
        if (auto r = requestEdges(*state.m, state.m->package.name); !r)
            return std::unexpected(r.error());
        for (std::size_t i = 1; i < state.packages.size(); ++i) {
            if (!state.statesLinkForms(i)) continue;
            if (auto r = requestEdges(state.packages[i].manifest,
                                      state.packages[i].manifest.package.name); !r)
                return std::unexpected(r.error());
        }

        lf::TargetFacts targetFacts;
        if (auto t = mcpp::toolchain::triple::parse(state.tc->targetTriple))
            targetFacts.hasLoader = !t->is_freestanding();
        // The libc axis. Spelled exactly as `compute_flags` spells it, because
        // the two must agree about what `-static` means: an image linked that
        // way has no interpreter, so no shared object can ever be loaded into
        // it. Two keys with `linkage` in the name, and they are NOT independent.
        targetFacts.fullStaticLibc =
            state.m->buildConfig.linkage == "static"
            && mcpp::toolchain::target_supports_full_static(
                   state.tc->targetTriple, mcpp::toolchain::platform::supports_full_static());

        for (std::size_t i = 1; i < state.packages.size(); ++i) {
            auto const& pkg = state.packages[i].manifest;
            const std::string fq = pkg.package.namespace_.empty()
                ? pkg.package.name
                : std::format("{}.{}", pkg.package.namespace_, pkg.package.name);

            lf::PackageFacts facts;
            facts.label = std::format("{}@{}", fq, pkg.package.version);
            facts.hasSources = !mcpp::modgraph::package_source_files(
                state.packages[i].root, pkg).empty();
            facts.carriesForeignLinkInputs =
                lf::carries_foreign_link_inputs(
                    mcpp::manifest::flag_words(pkg.buildConfig.ldflags));
            facts.isDistribution = mcpp::pack::is_distribution_package(pkg);
            for (auto const& artifact : pkg.runtimeConfig.artifacts) {
                if (artifact.role == "static-library") facts.shipsStatic = true;
                if (artifact.role == "shared-library") facts.shipsShared = true;
            }
            bool hasLibraryTarget = false;
            for (auto const& t : pkg.targets) {
                if (t.kind == mcpp::manifest::Target::SharedLibrary
                    && !facts.declaredShared) {
                    facts.declaredShared = true;
                    facts.declaredSharedBy = t.kindDeclaredBy;
                    facts.declaredSharedByRow = t.kindFromRow;
                }
                if (t.kind == mcpp::manifest::Target::Library) {
                    hasLibraryTarget = true;
                    // One package, one form: the first library target that
                    // states a default speaks for the package, as the first
                    // `kind = "shared"` does for the constraint.
                    if (!facts.defaultLinkage && !t.linkageDefault.empty()) {
                        facts.defaultLinkage = lf::parse(t.linkageDefault);
                        facts.defaultDeclaredBy = t.linkageDeclaredBy;
                    }
                }
            }

            // A consumer addresses a dependency by whatever it wrote in
            // `[dependencies]` — the fully-qualified name or the bare one —
            // while every message wants the version too. Rather than swapping
            // the label to whichever spelling matches (which drops the version
            // from every refusal), make the request answer to the descriptive
            // label as well.
            for (auto const& key : { fq, pkg.package.name }) {
                if (auto it = request.perPackage.find(key);
                    it != request.perPackage.end()) {
                    request.perPackage.emplace(facts.label, it->second);
                    break;
                }
            }
            auto allowed = lf::admissible(facts, targetFacts);
            DependencyLinkForm form;
            form.answer   = lf::resolve(facts, allowed, request);
            // Recorded for a package that has a library to link; a package of
            // programs or rules has no form to report.
            form.recorded = facts.isDistribution || facts.declaredShared
                         || hasLibraryTarget;
            form.facts    = std::move(facts);
            state.dependencyLinkForms.emplace(i, std::move(form));
        }
    }

    return {};
}

static void step9_define_graph_package_entry_closure(PrepareState& state) {
    // ── The resolved graph, one derivation for two readers (#634 X, #647 E1) ──
    //
    // `resolution.json`'s `graph` section and the document the root build
    // program reads (`mcpp::graph_file()`) describe the same packages, and they
    // are built by this one function so they cannot disagree. Each entry holds
    // the package's identity, every request that reached it (the key as
    // written and the table that declared it) and, for a library, its link
    // form with the reason. The build program's entries add what a program
    // needs to act on a package: its manifest directory, the features it is
    // built with, its targets, and its `[package.metadata]` verbatim.
    //
    // The link form is read from `dependencyLinkForms`, which is computed once,
    // before this point, for exactly this program (#642 E2).
    state.graph_package_entry = [&](std::size_t i, bool forBuildProgram,
                                    const std::vector<bool>* requesters) {
        auto const& pm = state.packages[i].manifest;
        const auto id = mcpp::manifest::package_id(pm.package);
        nlohmann::json entry = {
            {"package", {
                {"canonical", id.canonical()},
                {"namespace", id.namespace_},
                {"name", id.name},
                {"version", id.version},
                {"source", id.sourceProvenance},
            }},
            {"root", i == 0},
        };
        nlohmann::json requests = nlohmann::json::array();
        for (auto const& r : state.graphRequests) {
            if (r.dependencyPackageIndex != i) continue;
            if (requesters && (r.consumerPackageIndex >= requesters->size()
                               || !(*requesters)[r.consumerPackageIndex])) continue;
            requests.push_back({
                {"requester", mcpp::manifest::package_id(
                    state.packages[r.consumerPackageIndex].manifest.package).canonical()},
                {"key", r.key},
                {"table", r.table},
            });
        }
        entry["requested_by"] = std::move(requests);
        // Which instances the package has in this build (mcpp#797): a target
        // instance, compiled in this plan, and a build-program instance,
        // compiled in the build programs' graph.
        {
            nlohmann::json instances = nlohmann::json::array();
            if (i == 0 || !state.packages[i].buildTimeOnly) instances.push_back("target");
            if (state.packages[i].hostInstance) instances.push_back("build-program");
            entry["instances"] = std::move(instances);
        }
        if (auto form = state.dependencyLinkForms.find(i);
            form != state.dependencyLinkForms.end() && form->second.recorded)
            entry["link"] = {
                {"form", std::string(mcpp::build::linkage_form::to_string(
                             form->second.answer.linkage))},
                {"reason", form->second.answer.reason},
            };
        // D7: where this package's build program writes in this
        // configuration (`mcpp::out_dir()`), for a reader outside the build
        // -- a test script -- that needs a generated file and must not guess.
        // resolution.json only: the graph document a build program reads is
        // part of its re-run key, and must not change with when it is asked.
        if (!forBuildProgram) {
            // The features the package declares and those this build activates
            // (mcpp#992), in the shape `mcpp search` states a version's: what
            // `mcpp why features` reads. Not in the build program's document,
            // whose re-run key a description would change.
            {
                nlohmann::json active = nlohmann::json::array();
                if (i < state.activeFeaturesByPackage.size())
                    for (auto const& f : state.activeFeaturesByPackage[i]) active.push_back(f);
                entry["features"] = std::move(active);
                entry["feature_list"] = mcpp::pm::feature_list_json(mcpp::manifest::feature_catalog(pm));
            }
            // A library used by the interface of its images (SPEC-014 §4.10): which they
            // are, where, and the base package their run-time is of.
            if (auto used = state.usedImages.find(i); used != state.usedImages.end()) {
                nlohmann::json files = nlohmann::json::array();
                for (auto const& f : used->second.files) files.push_back(f.filename().generic_string());
                entry["images"] = {
                    {"target", used->second.target.str()}, {"files", std::move(files)},
                    {"placement", used->second.beside ? "beside" : "program"},
                };
                if (auto run = state.imageRunTimes.find(used->second.target.str());
                    run != state.imageRunTimes.end() && !run->second.package.empty())
                    entry["images"]["run_time"] = run->second.package;
            }
            // A dependency asked prebuilt (SPEC-004 `try-prebuilt`): what was taken, or why not.
            if (auto choice = state.prebuilt.find(i); choice != state.prebuilt.end()) {
                auto& note = entry["prebuilt"];
                note = {{"form", choice->second.taken ? choice->second.form : std::string("source")}};
                if (!choice->second.ref.empty()) note["package"] = choice->second.ref;
                if (!choice->second.reason.empty()) note["reason"] = choice->second.reason;
            }
            // The package's root as the build reads it (its patches applied):
            // the tree a patch of it is written from (docs/05).
            std::error_code ec;
            entry["manifest_dir"] = std::filesystem::absolute(state.packages[i].root, ec)
                                        .lexically_normal().generic_string();
            static const std::vector<std::string> none;
            // A member's program keeps its cache in the project (step 9).
            const bool member = state.m->package.virtualRoot && i != 0
                             && state.isWorkspaceMemberPackage(i);
            const auto home = state.programOutDirs.find(i);
            entry["outDir"] = (home != state.programOutDirs.end()
                                   ? home->second
                                   : state.programOutDir(member ? *state.root : state.workRoot, pm,
                                                         i < state.activeFeaturesByPackage.size()
                                                             ? state.activeFeaturesByPackage[i] : none))
                                  .generic_string();
            return entry;
        }

        std::error_code ec;
        auto dir = std::filesystem::absolute(state.packages[i].root, ec).lexically_normal();
        entry["manifest_dir"] = dir.string();
        nlohmann::json feats = nlohmann::json::array();
        if (i < state.activeFeaturesByPackage.size())
            for (auto const& f : state.activeFeaturesByPackage[i]) feats.push_back(f);
        entry["features"] = std::move(feats);
        nlohmann::json targets = nlohmann::json::array();
        for (auto const& t : pm.targets) {
            using K = mcpp::manifest::Target::Kind;
            const std::string_view kind =
                t.kind == K::Library       ? "lib"
              : t.kind == K::Binary        ? "bin"
              : t.kind == K::SharedLibrary ? "shared"
              : t.kind == K::TestBinary    ? "test"
              :                              "app";
            targets.push_back({{"name", t.name}, {"kind", std::string(kind)}});
        }
        entry["targets"] = std::move(targets);
        entry["metadata"] = pm.packageMetadataJson.empty()
            ? nlohmann::json::object()
            : nlohmann::json::parse(pm.packageMetadataJson, nullptr,
                                    /*allow_exceptions=*/false);
        if (entry["metadata"].is_discarded()) entry["metadata"] = nlohmann::json::object();
        return entry;
    };

}


static std::expected<void, std::string> step9_device_sources_reach_an_action(PrepareState& state) {
    // ── Every device source must reach some action ─────────────────────────
    //
    // A device-kind file is the one source the engine has no compile rule for.
    // It is handed to the package's build program (MCPP_DEVICE_SOURCES) and
    // comes back as an action, or it is not compiled at all. Nothing checked
    // that it came back. Two ways it does not, both silent until now:
    //
    //   - the package has no `build.mcpp`. The engine computed the list and
    //     dropped it. Both run sites above are guarded on that file existing,
    //     so there was not even a program to ignore it.
    //   - a program runs but no imported rule claims the extension. A project
    //     with a `.cu` and a `.comp` that imports only `mcpp.rules.spirv` is
    //     this case, and it is the ordinary case for a project with two
    //     backends: a rule takes the extensions it knows and leaves the rest.
    //
    // What they produce today is an undefined reference at the link, naming a
    // symbol and never the file that would have defined it -- and for a
    // `kind = "lib"` target not even that, because an archive is not resolved.
    // A device source that compiles nothing is never what was meant, so it is
    // refused here, where both halves of the fact are still in hand.
    //
    // THE CRITERION IS THE ACTION INPUTS, not "a build program ran": a program
    // that ran and consumed nothing is exactly the second case. It is also the
    // condition an action needs anyway -- one that compiles a file it does not
    // declare as an input does not rerun when that file changes -- so a rule
    // that satisfies it is a rule that rebuilds correctly.
    //
    // THE PREMISE OF THIS CHECK IS THE BUILD PROGRAM'S DIRECTIVES: an action
    // consuming a device source is one such directive. A package whose program
    // failed in this pass (`PrepareIntent::Describe`, above) applied none of them, so every
    // device source would read as an orphan -- not a second defect, only the
    // shape the first one takes here. Such a package already carries its one
    // diagnostic, `MCPP_BUILD_DATABASE_PROGRAM_FAILED`; this check does not run
    // for it, exactly as SPEC-005 R5.2 now states (design 2026-09-27 §4.2,
    // mcpp#724 side finding A).
    for (std::size_t i = 0; i < state.packages.size(); ++i) {
        auto const& pkg = state.packages[i];
        if (state.programFailedPackages.contains(pkg.root.string())) continue;
        auto dit = state.deviceSourcesByPackage.find(pkg.root.string());
        if (dit == state.deviceSourcesByPackage.end() || dit->second.empty()) continue;
        auto const& mm = (i == 0) ? *state.m : pkg.manifest;
        std::set<std::filesystem::path> consumed;
        for (auto const& a : mm.buildConfig.actions)
            for (auto const& in : a.inputs) {
                std::filesystem::path ip(in);
                consumed.insert((ip.is_absolute() ? ip : pkg.root / ip).lexically_normal());
            }
        std::string orphans;
        for (auto const& rel : dit->second)
            if (!consumed.contains((pkg.root / rel).lexically_normal()))
                orphans += "         " + rel + "\n";
        if (orphans.empty()) continue;
        std::error_code hasEc;
        // The `programFailedPackages` skip above means this package's program,
        // if it has one, ran and succeeded — `exists(build.mcpp)` here can no
        // longer be true of a program that merely started and failed.
        const bool hasProgram = std::filesystem::exists(pkg.root / "build.mcpp", hasEc)
                              || !pkg.manifest.buildConfig.ruleModules.empty();
        refusal::record(refusal::Code::DeviceSourceUnconsumed);
        return std::unexpected(std::format(
            "`{}`: device sources that no action compiles:\n{}"
            "       A device-kind source is compiled by this package's build program\n"
            "       and by nothing else -- the engine has no rule for these extensions\n"
            "       and never will.\n"
            "{}",
            mm.package.name, orphans,
            hasProgram
                ? "       `build.mcpp` ran but declared no action taking them as inputs.\n"
                  "       fix: import the rule package that claims these extensions and\n"
                  "       call it, or drop them from `[build] sources`. A rule that\n"
                  "       compiles a file must also declare it as an action input, or the\n"
                  "       action will not rerun when the file changes."
                : "       This package has no `build.mcpp`, so nothing was ever offered\n"
                  "       them.\n"
                  "       fix: add a `build.mcpp` importing the rule for these files (e.g.\n"
                  "       `mcpp.rules.cuda` for `.cu`, `mcpp.rules.spirv` for shaders), or\n"
                  "       drop them from `[build] sources`."));
    }

    return {};
}

static std::expected<void, std::string> step9_rerun_input_prepare_dir(PrepareState& state) {
    // ── R1.3: a re-run input inside a `prepare` directory (SPEC-007 §3) ─────
    //
    // A build program's re-run set is declared BEFORE anything is built
    // (`rerun_if_changed`/`rerun_if_changed_glob`), and a `prepare` action's
    // directory is filled AFTER a build program has already run once for
    // this build — it is a ninja edge, scheduled after `mcpp build`'s
    // configure step ends. A program that also names a file or a glob inside
    // such a directory as its own re-run input reads a CONSTRUCTION RESULT
    // while it configures: correct on the SECOND build, once a previous
    // build's `prepare` action has populated the directory, and wrong on the
    // first — the exact pattern of a plugin placing a first installation's
    // libraries on the NEXT plan (design §5.2's route on 2026.9.26.1, which
    // this directive and role exist to remove).
    //
    // WARNED, NOT REFUSED: the program still configures correctly today (its
    // FIRST run sees what the tree already held), and R1.2 already asks a
    // program to say what it could not find with `mcpp::warning`. This is the
    // engine naming an author obligation SPEC-007 states (R1.3), not a build
    // it can complete no differently.
    //
    // `declared_program_inputs` reads back what every package's build.mcpp
    // just declared (or, on a cache hit, declared on its last run) from the
    // caches under `<workRoot>/target/.build-mcpp`, so no extra plumbing is
    // needed to carry the re-run set out of `run_build_program`.
    {
        std::map<std::filesystem::path, std::string> ownerName;
        std::vector<std::pair<std::string, std::filesystem::path>> prepareDirs;
        for (std::size_t i = 0; i < state.packages.size(); ++i) {
            auto const& mm = (i == 0) ? *state.m : state.packages[i].manifest;
            ownerName.emplace(state.packages[i].root.lexically_normal(), mm.package.name);
            for (auto const& a : mm.buildConfig.actions) {
                if (a.role != mcpp::manifest::BuildAction::Role::Prepare) continue;
                if (a.outputDir.empty()) continue;
                prepareDirs.emplace_back(mm.package.name,
                    std::filesystem::path(a.outputDir).lexically_normal());
            }
        }
        if (!prepareDirs.empty()) {
            // `p` reaches strictly inside `dir`: equal paths and a sibling
            // that merely shares a prefix (`lexically_relative` starting with
            // `..`) both do not count.
            auto isUnder = [](const std::filesystem::path& p,
                              const std::filesystem::path& dir) {
                auto rel = p.lexically_relative(dir);
                if (rel.empty()) return false;
                auto s = rel.generic_string();
                return s != "." && s.compare(0, 2, "..") != 0;
            };
            for (auto const& decl : mcpp::build::declared_program_inputs(state.workRoot)) {
                std::vector<std::filesystem::path> watched(decl.files);
                for (auto const& pattern : decl.globs) {
                    // The glob's fixed prefix — everything before its first
                    // wildcard character — is enough to answer whether the
                    // PATTERN reaches into a `prepare` directory; resolving it
                    // into the file set it matches is not needed for that.
                    auto wildcard = pattern.find_first_of("*?[");
                    auto fixed = wildcard == std::string::npos
                               ? pattern : pattern.substr(0, wildcard);
                    watched.push_back((decl.root / fixed).lexically_normal());
                }
                auto ownerIt = ownerName.find(decl.root.lexically_normal());
                const std::string declName =
                    ownerIt != ownerName.end() ? ownerIt->second : decl.root.string();
                for (auto const& w : watched) {
                    for (auto const& [pkgName, dir] : prepareDirs) {
                        if (!isUnder(w, dir)) continue;
                        mcpp::diag::warning("build", std::format(
                            "{}'s build.mcpp re-runs on '{}', which is inside "
                            "'{}', the directory package '{}' declared with a "
                            "`prepare` action's output_dir. That directory is "
                            "populated at BUILD time, after build.mcpp has "
                            "already configured, so this program sees the "
                            "PREVIOUS build's contents, never the current "
                            "one's (SPEC-007 R1.3).",
                            declName, w.string(), dir.string(), pkgName));
                    }
                }
            }
        }
    }

    // [targets.*] required_features gate: a target is emitted only when ALL its
    // required features are active in this build; otherwise it is silently
    // skipped. A pure build-selection knob — it runs before the modgraph/plan
    // so gated-out targets cost nothing.
    // An entry target is kept and its inactive features recorded: a program
    // that selects it is refused naming them (design 2026-10-26 §24.4).
    for (auto& t : state.m->targets) {
        if (t.kind != mcpp::manifest::Target::Entry) continue;
        t.inactiveFeatures.clear();
        for (auto const& rf : t.requiredFeatures)
            if (!state.activeRootFeatures.contains(rf)) t.inactiveFeatures.push_back(rf);
    }
    std::erase_if(state.m->targets, [&](const mcpp::manifest::Target& t) {
        if (t.kind == mcpp::manifest::Target::Entry) return false;
        for (auto const& rf : t.requiredFeatures)
            if (!state.activeRootFeatures.contains(rf)) return true;
        return false;
    });

    // The dialect-complete standard flag: spelled per-dialect and carrying
    // the module-graph-global dialect flags (issue #210). ONE string shared
    // by the p1689 scan and the std BMI prebuild so scan-time, prebuild-time
    // and compile-time dialect provably agree. Both this and make_plan go
    // through the same cppfly merge, so the c++fly gates (and the
    // c++latest/c++fly per-toolchain std spelling) stay graph-consistent.
    state.stdFlagAndDialect = mcpp::toolchain::cppfly::std_flag(
        *state.tc, state.m->cppStandard.canonical, state.m->cppStandard.level);
    state.stdWords = {state.stdFlagAndDialect};
    if (state.m->cppStandard.experimental) {
        // c++fly is best-effort by design: say exactly what this toolchain
        // got and what it lacks (the value's contract, design §5.4).
        auto fly = mcpp::toolchain::cppfly::resolve(*state.tc);
        std::string enabled, skipped;
        for (auto& f : fly.features) {
            auto& dst = f.enabled ? enabled : skipped;
            if (!dst.empty()) dst += ", ";
            dst += f.name;
            if (f.enabled && !f.flags.empty()) dst += std::format(" ({})", f.flags);
            if (!f.enabled) dst += std::format(" ({})", f.reason);
        }
        // Narration, like every line that says what the build is doing.
        mcpp::ui::line(std::format("c++fly on {}: {}; enabled: {}; skipped: {}",
                                   state.tc->label(), state.stdFlagAndDialect,
                                   enabled.empty() ? "(none)" : enabled,
                                   skipped.empty() ? "(none)" : skipped));
    }
    for (auto& f : mcpp::toolchain::cppfly::effective_dialect_flags(
             *state.tc, state.m->cppStandard.experimental,
             mcpp::manifest::dialect_flags(state.m->buildConfig))) {
        state.stdFlagAndDialect += ' ';
        state.stdFlagAndDialect += f;
        state.stdWords.push_back(f);
    }
    // AND THE PLATFORM'S CONVENTIONS (SPEC-013 §2.5), which come before every
    // unit's own: the std module is a unit of the target side, whichever
    // library supplies it. A flag of them that clang records in a BMI decides
    // whether a unit may import it --- openkal-platform 0.23.0's
    // `-fcf-protection=full` on x86_64, and a std module compiled without it was
    // refused by every importer ("Control-Flow Branch Protection enabled was
    // disabled in precompiled file"); `-D_LIBCPP_HARDENING_MODE` selects the
    // library's own code inside the module. The words reach both of the
    // module's commands and the key its BMI is kept under.
    for (auto const& w : platform_unit_cxxflags(state)) {
        state.stdFlagAndDialect += ' ';
        state.stdFlagAndDialect += mcpp::build::command_line::quote(w);
        state.stdWords.push_back(w);
    }
    return {};
}

std::expected<void, std::string> phase9_target_side(PrepareState& state) {
    auto gather = step9_gather_target_side_candidates(state);
    if (!gather) return std::unexpected(gather.error());
    if (auto r = step9_resolve_and_realise_cabi(state, *gather); !r)
        return std::unexpected(r.error());
    if (auto r = step9_host_cannot_serve(state); !r) return std::unexpected(r.error());
    if (auto r = step9_kernel_headers(state); !r) return std::unexpected(r.error());
    step9_kernel_abi_interfaces(state);
    if (auto r = step9_target_side_include_broadcast(state, *gather); !r)
        return std::unexpected(r.error());
    if (auto r = step9_kernel_abi_interfaces_and_requirements(state, *gather); !r)
        return std::unexpected(r.error());

    if (auto r = step9_layer_conditional_config(state); !r) return std::unexpected(r.error());
    if (auto r = step9_dependency_link_forms(state); !r) return std::unexpected(r.error());
    step9_define_graph_package_entry_closure(state);
    // The root's and the members' programs (see phase 6): none where nothing is compiled.
    if (state.overrides.compiles()) {
        if (auto r = step9_root_build_program(state); !r) return std::unexpected(r.error());
        if (auto r = step9_member_build_programs(state); !r) return std::unexpected(r.error());
    }
    if (auto r = step9_device_sources_reach_an_action(state); !r) return std::unexpected(r.error());
    if (auto r = step9_rerun_input_prepare_dir(state); !r) return std::unexpected(r.error());
    // After every condition that can rewrite a macro's bounds, and before the
    // scan and the package key read the compile line.
    if (auto r = resolve_assignable_defines(state); !r) return std::unexpected(r.error());

    return {};
}

} // namespace mcpp::build
