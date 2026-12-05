// mcpp.targetside — WHERE THE TARGET SIDE COMES FROM, RESOLVED ONCE.
//
// THE DEFECT THIS MODULE EXISTS TO REMOVE.
//
// A build must answer one question before it can emit a command line: where do
// the target's platform interface, C library and C++ runtime come from. Until
// this module, that question was answered in three places with three different
// criteria:
//
//   prepare  `openkalTargetSide`  the toolchain family name is "openkal-llvm"
//   flags    `graphTargetSide`    targetCxxRuntime && !crossTargetFlag.empty()
//   dist     `graphCxxRuntime`    targetCxxRuntime
//
// Measured 2026-08-23, a pure C program crossed to macOS over the openkal
// stack:
//
//   ld64.lld: error: …/xim-x-llvm/22.1.8/lib/x86_64-unknown-linux-gnu/libc++.so:
//                    unhandled file type
//
// The first criterion admitted the build; the second rejected it, because a C
// program has no C++ runtime in its graph. ⇒ The link line kept the payload's
// own libc++ and handed a Linux shared object to a Mach-O linker.
//
// The three did not disagree by accident. mcpp serves two ways of supplying
// a target side, and the moment at which each is KNOWABLE is opposite:
//
//   prebuilt  a directory (compiler payload / xpkg sysroot)  known BEFORE
//             dependency resolution
//   composed  a set of packages built from source            known AFTER it
//
// All three criteria ran at the prebuilt moment and guessed the composed
// answer. Three guesses at a fact that does not yet exist do not agree. ⇒ The
// fix is not a better guess. It is to resolve once, after the graph is known,
// and to have every consumer read that one value.
//
// WHY THIS IS A SEPARATE MODULE WITH NO DEPENDENCIES ON THE PIPELINE.
//
// `resolve` below is a pure function of plain data. It performs no I/O, reads
// no global state and knows nothing of ninja, toolchains or manifests. That is
// deliberate: the capability that preceded it (`hosted-standard-library`) drove
// seven behaviours from inside a 7000-line translation unit and had, measured,
// ZERO test coverage — there was no way to assert it short of running a whole
// build. Everything here can be asserted from a table.
export module mcpp.targetside;

import std;

export namespace mcpp::targetside {

// ── The four ways a layer can be supplied ───────────────────────────────────
//
// `Xpkg` and `Payload` are both "prebuilt", and they are still distinct: a
// payload directory is chosen by the toolchain and an xpkg by the target table
// or the manifest. A consumer that only needs "is this prebuilt" asks
// `prebuilt()`; one that needs to name the thing needs to know which.
enum class Origin { Payload, Xpkg, Graph, None };

constexpr std::string_view origin_name(Origin o) {
    switch (o) {
        case Origin::Payload: return "payload";
        case Origin::Xpkg:    return "prebuilt";
        case Origin::Graph:   return "graph";
        case Origin::None:    break;
    }
    return "none";
}
// What the env segment of a target triple names — an axis that changes with the
// OS, which is why the triple alone cannot answer "is `gnu` a C library".
//
//   linux    `gnu` / `musl`     the C LIBRARY
//   windows  `gnu` / `msvc`     the OBJECT ABI (both allow several C libraries)
//   none     `elf`              the OBJECT FORMAT
//
// The distinction is load-bearing twice over. It decides whether a mismatch
// between the segment and the resolved C library is a contradiction worth
// reporting, and — when it is NOT — it lets the report say what the segment
// does mean, so that a reader looking at `x86_64-windows-gnu` above a line
// reading `c-abi musl` is not left to work out which row `gnu` belongs to.
enum class EnvAxis { Unknown, CLibrary, ObjectAbi, ObjectFormat };

// The noun for a segment, as it appears in the report. Empty for `Unknown`,
// because a report that cannot name the axis says nothing rather than guessing.
//
// THE VALUE, NOT ONLY THE AXIS. `gnu` and `msvc` sit on the same axis and
// select opposite ABIs, so a noun fixed per axis would print "the Itanium C++
// ABI" for an MSVC build. Naming the ABI rather than the axis is deliberate:
// `Itanium` and `MSVC` appear in no row of the report, so neither can be
// mistaken for a layer the way "the C++ ABI" would be.
inline std::string_view env_axis_noun(EnvAxis a, std::string_view segment = {}) {
    switch (a) {
        case EnvAxis::CLibrary:     return "a C library";
        case EnvAxis::ObjectAbi:
            if (segment == "gnu")  return "the Itanium C++ ABI";
            if (segment == "msvc") return "the MSVC C++ ABI";
            return "the object ABI";
        case EnvAxis::ObjectFormat: return "the object format";
        case EnvAxis::Unknown:      break;
    }
    return {};
}


// ── One layer of the target side ─────────────────────────────────────────────
//
// INTERFACE AND IMPLEMENTATION ARE TWO FIELDS, AND THE DISTINCTION CARRIES
// THE POINT OF THE ECOSYSTEM.
//
// `openkal` is an interface; `openkal-macos`, `openkal-windows`,
// `openkal-opensbi` are implementations of it. Collapsing them would hide the
// fact that one source reaches four machines because four packages answer to
// one name. On a traditional stack the two are often the same object — macOS
// supplies its kernel interface and its C library as one library — and that
// sameness is itself worth showing.
// ── The C environment a `c-abi` package declares it presents ────────────────
//
// design 2026-09-18 (openkal, "C environment declared by the C library
// layer"), §3.2. A traditional stack never has to say this: the compiler
// payload's target triple already implies the environment. The moment a
// package supplies the C library (`mcpp:c-abi=<impl>`), the triple's OS field
// is a fact about the MACHINE and no longer a fact about the ENVIRONMENT the
// C library presents to source — openkal-musl on `x86_64-windows-gnu`
// generates PE/Win64 code while presenting a POSIX environment, because it is
// a musl port and every source file that branches on `_WIN32` is asking the
// wrong question of the wrong layer.
//
// THREE FACTS, KEPT SEPARATE. `presents` picks the SOURCE branch (does
// `#ifdef _WIN32` see itself); `dataModel`/`wcharBits` pick the ABI (how wide
// is `long`, how wide is `wchar_t`). POSIX does not imply LP64 — it is ILP32
// on a 32-bit architecture — and LP64 does not imply POSIX, so a declaration
// states both rather than letting one stand in for the other.
enum class CAbiPresents  { Posix, Windows, None };
enum class CAbiDataModel { ArchDefault, Lp64, Llp64, Ilp32 };
enum class CAbiBuiltins  { Iso, Platform };

constexpr std::string_view c_abi_presents_name(CAbiPresents p) {
    switch (p) {
        case CAbiPresents::Posix:   return "posix";
        case CAbiPresents::Windows: return "windows";
        case CAbiPresents::None:    return "none";
    }
    return {};
}
constexpr std::string_view c_abi_data_model_name(CAbiDataModel d) {
    switch (d) {
        case CAbiDataModel::ArchDefault: return "arch-default";
        case CAbiDataModel::Lp64:        return "lp64";
        case CAbiDataModel::Llp64:       return "llp64";
        case CAbiDataModel::Ilp32:       return "ilp32";
    }
    return {};
}
constexpr std::string_view c_abi_builtins_name(CAbiBuiltins b) {
    switch (b) {
        case CAbiBuiltins::Iso:      return "iso";
        case CAbiBuiltins::Platform: return "platform";
    }
    return {};
}

inline std::optional<CAbiPresents> parse_c_abi_presents(std::string_view v) {
    if (v == "posix")   return CAbiPresents::Posix;
    if (v == "windows") return CAbiPresents::Windows;
    if (v == "none")    return CAbiPresents::None;
    return std::nullopt;
}
inline std::optional<CAbiDataModel> parse_c_abi_data_model(std::string_view v) {
    if (v == "arch-default") return CAbiDataModel::ArchDefault;
    if (v == "lp64")         return CAbiDataModel::Lp64;
    if (v == "llp64")        return CAbiDataModel::Llp64;
    if (v == "ilp32")        return CAbiDataModel::Ilp32;
    return std::nullopt;
}
inline std::optional<CAbiBuiltins> parse_c_abi_builtins(std::string_view v) {
    if (v == "iso")      return CAbiBuiltins::Iso;
    if (v == "platform") return CAbiBuiltins::Platform;
    return std::nullopt;
}

// `presents`, `data-model` and `wchar` carry no default — a declaration that
// omits one has said nothing about it, and "nothing" is not the same value as
// any of the three closed sets could name; `builtins` alone defaults to
// `platform` (today's behaviour), per §3.2.1.
// HOW A FACILITY THIS C LIBRARY DOES NOT SUPPLY REACHES THE PROGRAM THAT
// ASKS FOR IT (design 2026-09-20 §5.7.5).
//
// The set of POSIX names is not enumerable in a manifest — there are about
// twelve hundred — and enumerating it is the mistake openkal SPEC 0.14 §3.3
// records withdrawing. The EXCEPTIONS are enumerable: openkal-musl's own
// README lists six. Stating them is what turns a paragraph of prose into
// something a CI run can contradict.
//
// `link` is the shape openkal's own capability model requires of an
// implementation (§6.1: "a conforming implementation shall not provide an
// interface whose operations report a lack of support at run time; the
// specification treats run-time refusal as a defect"). The other two are
// departures from it, and naming them is the point: a departure that has a
// name is a departure somebody can count.
enum class CAbiAbsentForm {
    Link,             // the definition is absent; the program fails to link
    Enosys,           // the definition exists and reports that it cannot act
    AcceptedNoEffect, // the call succeeds and part of what it asked for is not done
};

inline std::string_view c_abi_absent_form_name(CAbiAbsentForm f) {
    switch (f) {
        case CAbiAbsentForm::Link:             return "link";
        case CAbiAbsentForm::Enosys:           return "enosys";
        case CAbiAbsentForm::AcceptedNoEffect: return "accepted-no-effect";
    }
    return "link";
}

inline std::optional<CAbiAbsentForm> parse_c_abi_absent_form(std::string_view v) {
    if (v == "link")               return CAbiAbsentForm::Link;
    if (v == "enosys")             return CAbiAbsentForm::Enosys;
    if (v == "accepted-no-effect") return CAbiAbsentForm::AcceptedNoEffect;
    return std::nullopt;
}

struct CAbiAbsentEntry {
    std::string    name;   // the facility, spelled as the program spells it
    CAbiAbsentForm form = CAbiAbsentForm::Link;
    std::string    note;  // why, in one sentence; carried into the diagnostic
};

struct CAbiDecl {
    bool          declared   = false;   // was `[c-abi]` present at all
    bool          hasPresents = false;
    bool          hasDataModel = false;
    bool          hasWchar   = false;
    CAbiPresents  presents   = CAbiPresents::None;
    CAbiDataModel dataModel  = CAbiDataModel::ArchDefault;
    int           wcharBits  = 0;       // 16 or 32
    CAbiBuiltins  builtins   = CAbiBuiltins::Platform;
    // `[c-abi-absent]` — the facilities this C library does not supply, and
    // the shape in which each absence reaches a program. Empty is the
    // ordinary case and says nothing: a library that lists none has not
    // claimed to supply everything, it has declined to enumerate.
    std::vector<CAbiAbsentEntry> absent;
};


struct Layer {
    Origin      origin = Origin::None;
    std::string interfaceName;   // openkal / linux / win32 / darwin / musl / glibc / libc++
    std::string impl;            // package@version, or an xpkg reference
    bool        subset = false;  // C++ layer: a freestanding subset, not the whole library
    // The package was added to the graph by the target's platform (SPEC-013
    // §4.3): still a graph package, reported as the platform's.
    bool        byPlatform = false;
    // Supplied by a toolchain named by path, not by a payload of the
    // ecosystem: reported as `custom` (design 2026-11-27 §3.1.2).
    bool        custom = false;
    // The kernel-abi layer's measured version, where its headers are a
    // package of the system's (design 2026-11-22 §3.4, §3.8): "6.18.64".
    std::string version;
    // The kernel-abi layer's interfaces (`cfg(interface = …)`, §3.17): its
    // provider's statement, or the system's; unstated, every interface.
    std::vector<std::string> interfaces;
    bool        interfacesStated = false;

    bool absent()   const { return origin == Origin::None; }
    bool prebuilt() const { return origin == Origin::Payload || origin == Origin::Xpkg; }
    bool fromGraph() const { return origin == Origin::Graph; }
};

// ── The resolved target side ─────────────────────────────────────────────────
//
// FIVE LAYERS. A layer is a seam at which one implementation can be exchanged
// for another; a thing is a layer when three conditions hold at once — at least
// two interchangeable implementations exist, it can be replaced independently of
// its neighbours, and it stands in a definite "was configured for" relation to
// the layer beneath it.
//
//   compiler         who compiles              llvm / gcc / msvc
//   compilerRuntime  the compiler's own        compiler-rt+libunwind / libgcc
//                    runtime: builtins, the
//                    unwinder
//   kernelAbi        the platform interface    linux / windows / darwin / openkal
//   cAbi             the C library             glibc / musl / picolibc
//   cxx              the C++ library and its   libc++ / libstdc++ / MSVC STL
//                    ABI runtime
//
// `compilerRuntime` IS NOT PART OF `cxx`, AND THE DISTINCTION WAS MEASURED
// BEFORE IT WAS NAMED. The builtins (`__udivti3` and its relatives) are what a
// PURE C PROGRAM needs. Counting them as part of the C++ runtime is the same
// error as the one recorded at the head of this file: a C program crossed to
// macOS was asked "is there a C++ runtime" and answered "no", after which the
// link line kept the payload's own libc++ and handed a Linux shared object to a
// Mach-O linker. A layer that only some programs need is still a layer.
//
// `kernelAbi` HAS NO NAME ON A TRADITIONAL STACK. A C library issues system
// calls or calls the platform's own entry points directly, and nothing names the
// seam. Naming it is what lets one C library sit above four platforms, which is
// why this field reads `—` for a picolibc bare-metal build and `openkal` for an
// openkal one ON THE SAME TARGET.
//
// The correspondence to the triple is partial and that is the point:
//
//   kernelAbi  ← the triple's OS field
//   cAbi       ← the triple's ENV field, AS A REQUEST rather than as the answer
//   the rest   ← no field of the triple
struct TargetSide {
    // The triple the driver is actually given, which is NOT the one the user
    // wrote. Measured: `--target=aarch64-macos` produces a Mach-O whose
    // MinVersion load command carries no platform and version 10.4, while
    // `arm64-apple-macos14.0` carries `macos 14.0`. Right format, right
    // architecture, wrong platform metadata — so the translation is load
    // bearing and belongs in the report.
    std::string llvmTriple;


    Layer compiler;
    Layer compilerRuntime;
    Layer kernelAbi;
    Layer cAbi;
    Layer cxx;

    // The resolved `c-abi` provider's own `[c-abi]` block, carried through
    // unchanged from `Inputs::cAbi->cAbiDecl` — `resolve` does not interpret
    // it, only threads it to callers that turn a declaration into compiler
    // configuration (`mcpp.toolchain.cenv`).
    std::optional<CAbiDecl> cAbiDecl;

    // THE PAYLOAD'S C++ RUNTIME OVER A PREBUILT BASE, MEASURED TO FIT (design
    // 2026-10-23 D8). Rule two holds for a base that supplies the C library
    // the payload's C++ runtime was configured for (glibc under libstdc++) at
    // a version no lower than that runtime requires -- a fact the base
    // resolution measured, not one assumed.
    bool cxxOverBaseMeasured = false;

    // What the triple asked the C library to be, empty when it did not ask.
    // Kept beside the resolved value rather than replacing it: the report
    // states the outcome, and this exists so a mismatch can be named.
    std::string requestedCAbi;
    // The same target with that segment removed — the spelling to suggest when
    // the request turns out to describe nothing. Built by the caller, which is
    // the only place that still holds mcpp's own triple.
    std::string requestFreeTarget;
    // What the env segment names on this platform. See the member of the same
    // name on `Inputs`.
    EnvAxis envAxis = EnvAxis::Unknown;

    // The single question the five former derivation sites actually asked.
    //
    // It is about the SYSTEM, not about the C++ runtime. A C program over
    // openkal has no C++ runtime and its target side still comes from the
    // graph — that case is exactly the measured defect above.
    bool system_from_graph() const {
        return kernelAbi.fromGraph() || cAbi.fromGraph();
    }

    // AND THE C LIBRARY IS A SEPARATE QUESTION, WHICH THE ONE ABOVE WAS
    // ANSWERING FOR IT AND GETTING WRONG.
    //
    // `system_from_graph` is an OR over two layers, and the link line's
    // decision about the payload's C-library flags depends on ONE of them.
    // The two coincide in the arrangement it was written for — an openkal
    // target takes both its kernel interface and its C library from the graph
    // — and come apart in one that is just as ordinary:
    //
    //     [dependencies]
    //     openkal-linux = "0.5.4"
    //
    // A backend that implements openkal ON TOP OF Linux, linked by a program
    // that still uses the payload's glibc. `kernelAbi.fromGraph()` is true,
    // `cAbi.origin` is `Payload`, and the link side replaced `f.ld` — dropping
    // the `-B` that lets the driver find startup files for a C library it was
    // still going to link:
    //
    //     error: hermetic link check failed
    //              crt1.o (bare name — the linker cannot resolve it)
    //
    // THIS SHIPPED, in 2026.8.24.1, and reached every backend in the
    // ecosystem — that shape is how a backend is tested. Their CI was pinned
    // to an older mcpp and kept passing.
    //
    // THERE IS NO PREDICATE HERE, BECAUSE `Layer::prebuilt()` ALREADY IS
    // ONE. The question the link line asks is whether the C library came from
    // a DIRECTORY that existed before resolution (a payload, an xpkg sysroot)
    // or from packages that had to be resolved first — which is the very
    // distinction the head of this file draws, and the one `prebuilt()` was
    // named for. `cAbi.prebuilt()` says it; anything spelled out case by case
    // answers three of the four origins and goes quiet about the fourth.
};

// ── Capability grammar: mcpp:<layer>[=<interface>] ───────────────────────────
//
// mcpp HARDCODES LAYER NAMES AND NEVER HARDCODES IMPLEMENTATIONS.
//
// The five layer names below are a closed set compiled into the engine. The
// implementations that fill them — openkal, musl, picolibc, and whatever comes
// next — appear nowhere in this file or any other. That line is what separates
// this design from the string comparison it replaces (`fam == "openkal-llvm"`
// in prepare), which put a product name inside the engine.
//
// Layer names may be hardcoded because the layers are fixed by the C and C++
// build model and do not grow. Implementations may not, because growing is
// precisely what they do: the ecosystem's combinations are 2×N×M while its
// packages are 2+N+M.
enum class CapLayer { Compiler, CompilerRuntime, KernelAbi, CAbi, CxxAbi };

constexpr std::string_view cap_layer_name(CapLayer l) {
    switch (l) {
        case CapLayer::Compiler:        return "compiler";
        case CapLayer::CompilerRuntime: return "compiler-runtime";
        case CapLayer::KernelAbi:       return "kernel-abi";
        case CapLayer::CAbi:            return "c-abi";
        case CapLayer::CxxAbi:          return "c++-abi";
    }
    return {};
}

// The layers a PACKAGE may supply. `compiler` is not among them: a compiler is
// a payload this engine installs and drives, and the differences between
// families — flag spellings, the module model, the BMI format, the driver
// config file — are things the engine must know rather than data a package can
// describe. It remains a layer, and it remains one a package may REQUIRE.
constexpr bool layer_is_suppliable_by_package(CapLayer l) {
    return l != CapLayer::Compiler;
}

struct CapDecl {
    CapLayer    layer;
    std::string interfaceName;   // the `=<interface>` part; empty when omitted
};

// Parse one entry of a package's `provides` array.
//
// Returns:
//   * an error          — the name is in mcpp's reserved namespace and is not a
//                         layer this engine knows;
//   * an empty optional — the name is not in mcpp's namespace at all, and
//                         belongs to the feature system (`freestanding-allocator`);
//   * a declaration     — a layer this engine acts on.
//
// THE MIDDLE CASE IS WHY THE PREFIX EXISTS. `provides` serves two
// populations: layer names the engine consumes, and capabilities packages match
// among themselves. Making the whole array a closed set would reject the
// second; leaving it entirely open means a typo in the first silently disables
// behaviour and the build still reports success. The reserved prefix keeps a
// closed set where one is needed and an open one everywhere else.
inline std::expected<std::optional<CapDecl>, std::string>
parse_capability(std::string_view entry) {
    constexpr std::string_view kPrefix = "mcpp:";
    if (!entry.starts_with(kPrefix)) return std::optional<CapDecl>{};

    auto body = entry.substr(kPrefix.size());
    std::string_view layer = body, iface;
    if (auto eq = body.find('='); eq != std::string_view::npos) {
        layer = body.substr(0, eq);
        iface = body.substr(eq + 1);
    }

    CapDecl d{};
    if      (layer == "compiler")         d.layer = CapLayer::Compiler;
    else if (layer == "compiler-runtime") d.layer = CapLayer::CompilerRuntime;
    else if (layer == "kernel-abi")       d.layer = CapLayer::KernelAbi;
    else if (layer == "c-abi")            d.layer = CapLayer::CAbi;
    else if (layer == "c++-abi")          d.layer = CapLayer::CxxAbi;
    else
        return std::unexpected(std::format(
            "`{}` names no capability mcpp knows.\n"
            "       The `mcpp:` prefix is reserved for the target-side layers "
            "this engine resolves, and there are five:\n"
            "         mcpp:compiler[=<name>]          who compiles\n"
            "         mcpp:compiler-runtime[=<name>]  the compiler's own runtime "
            "(builtins, unwinder)\n"
            "         mcpp:kernel-abi[=<name>]        the platform interface a C "
            "library sits on\n"
            "         mcpp:c-abi[=<name>]             the C library\n"
            "         mcpp:c++-abi[=<name>]           the C++ runtime\n"
            "       A capability of your own needs no prefix; those are passed "
            "through untouched.", entry));

    if (!iface.empty()) d.interfaceName = std::string(iface);
    return std::optional<CapDecl>{d};
}

// ── Requirements: `requires = ["mcpp:<layer>=<implementation>"]` ─────────────
//
// THE SYMMETRIC HALF OF `provides`, AND THE ONLY WAY THE LAYERING RULE CAN BE
// ENFORCED WITHOUT PUTTING A PRODUCT NAME IN THE ENGINE.
//
// A C++ runtime built from libc++'s sources is compiled, and its module, by
// clang; gcc cannot consume it. That fact belongs to the package, not to mcpp —
// writing `if (stdlib == "libc++" && compiler == gcc)` here would hardcode two
// implementation names, which rule four forbids. The package states it:
//
//     requires = ["mcpp:compiler=llvm"]
//
// and this engine checks a relation it can state generically: the layer named
// must resolve to the interface named.
//
// It is also how `compiler-runtime` stays honest. libgcc is configured for
// gcc and compiler-rt for clang; a build whose compiler is one and whose
// runtime is the other resolves `__udivti3` differently from every other link in
// the same program. mcpp does not know which runtime belongs to which family —
// the runtime package says so.
struct Requirement {
    std::string requiredBy;      // package id that stated it, for the diagnostic
    CapLayer    layer;
    std::string interfaceName;   // what that layer must resolve to
    // `visibility = "private"` (design 2026-10-26 §6.3): the requirement
    // holds for the package's own code and stops at its boundary, so a graph
    // that resolves the layer otherwise does not refuse it -- the package is
    // then an island (`cxx_islands`), verified separately.
    bool        privateScope = false;
};

// A package whose private C++ requirement the graph's C++ layer does not
// meet: its code runs on another C++ runtime, behind its C interface.
struct Island {
    std::string requiredBy;
    std::string interfaceName;
};

// ── Interface enumeration: the resolution-time half of the capability model ──
//
// openkal SPEC 0.14 §3.3 withdrew the one name it had given to a SET of
// interfaces (`hosted`) and recorded why: "a name that describes a class of
// environment is falsified by an environment nobody had in mind", and that one
// was falsified inside its own ecosystem within a release. What replaced it is
// enumeration — "a consumer that needs five names five ... in its own package,
// which is where a convention among consumers belongs".
//
// This function is the whole of the engine's participation in that: a set
// difference over opaque strings. The names belong to whichever specification
// owns the layer; adding one to that specification requires no release of this
// engine, and misspelling one here produces a refusal naming the string rather
// than a silently disabled check, because a name that is not provided is
// missing whether or not it exists.
//
// WHY A REFUSAL AND NOT A WARNING. §6.2 places this question at dependency
// resolution because that is the earliest time it can be answered. A build
// allowed to proceed would reach the same answer at the link, in a diagnostic
// naming an undefined symbol rather than the interface and the package that
// asked for it — later, and in a vocabulary the package author did not write.
inline std::vector<std::string> interfaces_not_provided(
    const std::vector<std::string>& required,
    const std::vector<std::string>& provided) {
    std::vector<std::string> missing;
    for (auto const& r : required)
        if (std::ranges::find(provided, r) == provided.end())
            missing.push_back(r);
    return missing;
}


// ── Resolver input ───────────────────────────────────────────────────────────
//
// Plain data, assembled by the caller after dependency resolution. Keeping the
// pipeline out of this module is what makes the table in the unit tests a
// complete specification of the behaviour.
struct Provider {
    std::string name;
    std::string version;
    std::string interfaceName;   // from `mcpp:<layer>=<interface>`; may be empty
    // Whether this package declares `[package] std-module`, which is what
    // distinguishes a whole standard library from a freestanding subset. The
    // distinction needs no second capability name: the capability says a layer
    // has a supplier, and this key says how far the supply goes.
    bool        hasStdModule = false;
    // The `[c-abi]` block, read only from a `mcpp:c-abi=<impl>` provider
    // (design 2026-09-18 §3.2). `std::nullopt` here means the package supplies
    // no such block and today's behaviour applies unchanged.
    std::optional<CAbiDecl> cAbiDecl;

    std::string id() const {
        return version.empty() ? name : std::format("{}@{}", name, version);
    }
    std::string display_interface() const {
        return interfaceName.empty() ? name : interfaceName;
    }
};

struct Inputs {
    std::string llvmTriple;
    std::string targetOs;              // mcpp's own OS field, for the payload interface name
    std::string targetEnv;             // mcpp's own ENV field ("musl", "gnu", …)
    bool        freestandingTarget = false;
    // A target whose loader supplies the system (an ok image, `<arch>-openkal`):
    // its kernel interface is the one the triple names (`targetOs`), held by
    // the loader that runs it rather than by a package or a payload, and
    // every layer above it is the graph's or absent.
    bool        loaderTarget = false;

    // The compiler, which is always a payload and never a package (see
    // `layer_is_suppliable_by_package`). Present here so that the layering rule
    // has something to check requirements against, and so that the report can
    // show the whole stack rather than the part of it packages happen to fill.
    std::string compilerFamily;        // "llvm" / "gcc" / "msvc"
    std::string compilerVersion;
    // The compiler is a tree named by path: what it supplies itself (the
    // compiler, its runtime, its C++ library) is reported as `custom`.
    bool        compilerFromTree = false;

    // THE C LIBRARY THE TRIPLE ASKED FOR, WHICH IS NOT THE SAME QUESTION AS
    // WHICH ONE RESOLVED.
    //
    // `x86_64-linux-musl` states a request; `x86_64-linux` declines to. The
    // parser fills the second one in as `gnu` so that the identity stays
    // canonical, so `targetEnv` alone cannot tell the two apart — see
    // `Triple::envExplicit`. Empty here means the project said nothing, and a
    // build that says nothing cannot be contradicted.
    std::string requestedCAbi;
    // The same target spelled without that segment, for the suggestion.
    std::string requestFreeTarget;
    // WHAT THE ENV SEGMENT NAMES ON THIS PLATFORM. It is a different axis
    // per OS, and a boolean here was a lossy encoding of that.
    //
    // On Linux the segment names the C library — `gnu` is glibc, `musl` is musl
    // — which is the case the request check was written for. On Windows it
    // names the OBJECT ABI: `gnu` is PE with the GNU ABI and `msvc` is PE with
    // Microsoft's, and both are compatible with more than one C library. On a
    // target with no operating system it names the object FORMAT.
    //
    // Reporting a Windows build as "asking for the `gnu` C ABI" describes an
    // axis the name never addressed, and the correction it suggested named a
    // target that does not exist. Knowing which axis it IS lets the report say
    // so instead of merely staying silent.
    EnvAxis envAxis = EnvAxis::Unknown;

    std::optional<Provider> compilerRuntime;
    // THE PAYLOAD SHIPS NO COMPILER RUNTIME FOR THIS TARGET. Set by the caller
    // when it has looked: clang's official macOS payload carries
    // `libclang_rt.osx.a` and no `ios`/`iossim` archive (measured, 22.1.8),
    // and the Darwin driver links nothing rather than failing when the file
    // is absent. With no graph provider the layer is then genuinely absent,
    // and saying so is what lets the report and a diagnostic name it.
    bool payloadCompilerRuntimeAbsent = false;
    std::optional<Provider> kernelAbi;
    std::optional<Provider> cAbi;
    std::optional<Provider> cxxAbi;

    // The C library the prebuilt systems would supply, already resolved by the
    // caller from `[target.X].sysroot` over the target table's column.
    bool        sysrootDeclaredEmpty = false;   // `sysroot = ""` — the zero-libc tier
    std::string sysrootXpkg;                    // an xpkg reference, or empty
    // The C library a base named by path or by a locator was measured to
    // supply ("glibc"): what the report names it, since there is no package
    // name to derive it from. Empty for a package.
    std::string sysrootLibc;
    // That base supplies the C library the payload's C++ runtime was
    // configured for, at a version its runtime accepts (measured by the base
    // resolution's floor check).
    bool        sysrootFitsPayloadCxx = false;
    // A BASE PACKAGE (design 2026-11-10 E5): the base states the C++ run-time
    // and the compiler run-time it holds, beside its C library.
    std::string baseRef;                  // `freebsd-sysroot@14.5`
    std::string baseCxx;                  // `libc++`; empty: the base holds none
    std::string baseCompilerRuntime;      // `libgcc`; empty: none
    bool        baseHasStdModule = false;

    // What the payload would contribute, for display only.
    std::string payloadSystemRef;
    std::string payloadLibcRef;
    std::string payloadCxxRef;
    std::string payloadCxxInterface;            // "libc++" / "libstdc++" / "MSVC STL"
};

// The name of the C library a compiler payload carries for a target.
//
// THE TRIPLE'S ENV FIELD ANSWERS THIS ONLY WHERE THE TRIPLE HAS ONE, AND
// FALLING BACK TO `glibc` NAMED A LIBRARY THAT DOES NOT EXIST ON THE PLATFORM.
// Measured on macOS, where the canonical triple carries no env segment:
//
//   c-abi             glibc          (payload)
//
// The value was invisible while the report printed only three layers on a
// build that had something to say; showing the whole stack made a wrong label
// into a wrong statement.
//
// These names are PAYLOAD facts, which is why they may be written here at
// all: mcpp ships those payloads and knows what is inside them. What must never
// be written here is what a PACKAGE supplies — that is the difference the
// reserved-capability grammar exists to keep.
// THE TRIPLE'S ENV SEGMENT IS A TRIPLE SPELLING, NOT A C LIBRARY'S NAME, AND
// THE TWO COINCIDE ONLY SOMETIMES. `musl` is both. `gnu` is neither: on Linux it
// means glibc, and on Windows it names the MinGW flavour of the toolchain, whose
// C runtime is the same UCRT the MSVC flavour links.
//
// Returning the segment verbatim reported `c-abi gnu (payload)` for an ordinary
// Linux build while docs/14 has always named the implementations `glibc`,
// `musl`, `picolibc` — and e2e 296's own header describes the report it expects
// as `c-abi glibc (payload)`. That was a cosmetic disagreement for as long as
// the value was only printed. It stopped being cosmetic when
// `[target.'cfg(c-abi = "glibc")'.build]` became a predicate a user writes: the
// documented spelling would have matched nothing, silently, which is the exact
// defect class this release exists to remove.
//
// The REQUEST keeps the segment's spelling — `requestedCAbi` is the triple's
// env verbatim by definition (docs/specs/target-side.md §3.4) — so the two are
// compared through `c_abi_request_satisfied` rather than by equality.
inline std::string payload_libc_name(std::string_view os, std::string_view env) {
    if (env == "gnu") return os == "windows" ? "ucrt" : "glibc";
    // `-msvc` names the toolset, as `-gnu` does on Windows: the C library of
    // both is the Universal CRT, the name a base package states for it.
    if (env == "msvc" && os == "windows") return "ucrt";
    if (!env.empty()) return std::string(env);
    if (os == "macos")   return "libSystem";
    if (os == "windows") return "ucrt";
    return "glibc";
}

// Does the resolved C library answer what the triple's env segment asked for?
// Equality plus the one alias the segment carries, so that renaming the ANSWER
// above does not turn every `-gnu` build into a reported request mismatch.
inline bool c_abi_request_satisfied(std::string_view requested,
                                    std::string_view resolved) {
    if (requested == resolved) return true;
    if (requested == "gnu")   return resolved == "glibc" || resolved == "ucrt";
    if (requested == "msvc")  return resolved == "ucrt";
    if (requested == "glibc") return resolved == "gnu";
    return false;
}

// An xpkg reference is `<namespace>:<name>[@<version>]`; the interface a reader
// wants to see is the name, not the whole address.
inline std::string xpkg_interface(std::string_view ref) {
    auto colon = ref.find(':');
    auto body  = colon == std::string_view::npos ? ref : ref.substr(colon + 1);
    auto at    = body.find('@');
    return std::string(at == std::string_view::npos ? body : body.substr(0, at));
}

// ── The resolution ───────────────────────────────────────────────────────────
inline TargetSide resolve(const Inputs& in) {
    TargetSide ts;
    ts.llvmTriple    = in.llvmTriple;
    ts.requestedCAbi     = in.requestedCAbi;
    ts.requestFreeTarget = in.requestFreeTarget;
    ts.envAxis           = in.envAxis;

    // compiler — always a payload, never a package.
    if (!in.compilerFamily.empty())
        ts.compiler = { Origin::Payload, in.compilerFamily,
                        in.compilerVersion, false };

    // compiler-runtime — the builtins and the unwinder.
    //
    // ABSENT FROM THE GRAPH DOES NOT MEAN ABSENT. Every compiler payload
    // ships one; a package supplies it only when the payload's own is the wrong
    // one for this target, which is the same shape as every other layer here.
    // The payload's is reported under the compiler's own name because that is
    // what it is — a family's runtime, not a separately chosen implementation.
    if (in.compilerRuntime)
        ts.compilerRuntime = { Origin::Graph,
                               in.compilerRuntime->display_interface(),
                               in.compilerRuntime->id(), false };
    else if (!in.baseCompilerRuntime.empty())
        ts.compilerRuntime = { Origin::Xpkg, in.baseCompilerRuntime, in.baseRef, false };
    else if (in.payloadCompilerRuntimeAbsent || in.loaderTarget)
        // The runtime routines of a program its loader runs are its own (a
        // C++ run-time package, or the program): the payload's are built for
        // an operating system the program does not have.
        ts.compilerRuntime = { Origin::None, {}, {}, false };
    else if (!in.compilerFamily.empty())
        ts.compilerRuntime = { Origin::Payload, in.compilerFamily, {}, false };

    // kernel-abi ← the triple's OS field.
    if (in.kernelAbi)
        ts.kernelAbi = { Origin::Graph, in.kernelAbi->display_interface(),
                         in.kernelAbi->id(), false };
    else if (in.loaderTarget)
        // Fixed by the target: an ok image calls `kal_*` and nothing else,
        // and the loader binds them to its implementation (openkal SPEC 12.3).
        ts.kernelAbi = { Origin::Payload, in.targetOs, "the loader", false };
    else if (in.freestandingTarget)
        // Not a gap. A bare machine has no kernel, and saying so is the
        // information: the same target reads `openkal` when an implementation
        // of a kernel interface is in the graph, which is why one source can
        // reach it at all.
        ts.kernelAbi = { Origin::None, {}, {}, false };
    else
        ts.kernelAbi = { Origin::Payload, in.targetOs, in.payloadSystemRef, false };

    // c-abi ← the triple's ENV field.
    if (in.cAbi) {
        ts.cAbi = { Origin::Graph, in.cAbi->display_interface(), in.cAbi->id(), false };
        ts.cAbiDecl = in.cAbi->cAbiDecl;
    }
    else if (in.sysrootDeclaredEmpty)
        ts.cAbi = { Origin::None, {}, {}, false };
    else if (!in.sysrootXpkg.empty())
        ts.cAbi = { Origin::Xpkg,
                    in.sysrootLibc.empty() ? xpkg_interface(in.sysrootXpkg) : in.sysrootLibc,
                    in.sysrootXpkg, false };
    else if (in.freestandingTarget || in.loaderTarget)
        ts.cAbi = { Origin::None, {}, {}, false };
    else
        ts.cAbi = { Origin::Payload, payload_libc_name(in.targetOs, in.targetEnv),
                    in.payloadLibcRef, false };

    // c++ — no field of the triple, because it sits above the ABI.
    if (in.cxxAbi)
        ts.cxx = { Origin::Graph, in.cxxAbi->display_interface(), in.cxxAbi->id(),
                   !in.cxxAbi->hasStdModule };
    else if (!in.baseCxx.empty())
        // The base's own C++ run-time, configured for the C library beside it.
        ts.cxx = { Origin::Xpkg, in.baseCxx, in.baseRef, !in.baseHasStdModule };
    else if (ts.cAbi.origin == Origin::Payload
             || (ts.cAbi.origin == Origin::Xpkg && in.sysrootFitsPayloadCxx))
        // THE LAYERING RULE, AS STRUCTURE RATHER THAN AS A LATER CHECK.
        //
        // An implementation must have been configured for the layer beneath it.
        // The payload's libc++ was configured against the payload's C library —
        // its `__config_site` records that configuration — so it is eligible
        // only when the C library is also the payload's. Writing the rule here
        // means the default path CANNOT construct the combination that produced
        // the measured `unhandled file type`; a diagnostic is then needed only
        // where an author overrides the contract explicitly.
        ts.cxx = { Origin::Payload, in.payloadCxxInterface, in.payloadCxxRef, false };
    else
        ts.cxx = { Origin::None, {}, {}, false };
    ts.cxxOverBaseMeasured = ts.cAbi.origin == Origin::Xpkg && in.sysrootFitsPayloadCxx;
    if (in.compilerFromTree)
        for (Layer* l : {&ts.compiler, &ts.compilerRuntime, &ts.cxx})
            if (l->origin == Origin::Payload) l->custom = true;

    return ts;
}

// The layer a capability name refers to, so a check can be written once for all
// five rather than once per layer.
inline const Layer& layer_of(const TargetSide& ts, CapLayer l) {
    switch (l) {
        case CapLayer::Compiler:        return ts.compiler;
        case CapLayer::CompilerRuntime: return ts.compilerRuntime;
        case CapLayer::KernelAbi:       return ts.kernelAbi;
        case CapLayer::CAbi:            return ts.cAbi;
        case CapLayer::CxxAbi:          return ts.cxx;
    }
    return ts.cxx;
}

// ── Rule two, part one: what the resolver's structure cannot guarantee ───────
//
// The default path cannot construct the payload-C++-over-foreign-C-library
// combination, because `resolve` only reaches the payload's C++ runtime when the
// C library is also the payload's. An explicit `[target.X]` override can, so the
// rule is stated again here for that path.
inline std::optional<std::string> check_layering(const TargetSide& ts) {
    if (ts.cxx.origin == Origin::Payload && ts.cAbi.origin != Origin::Payload
        && ts.cAbi.origin != Origin::None && !ts.cxxOverBaseMeasured)
        return std::format(
            "the toolchain payload's C++ runtime cannot be used with a C "
            "library that does not come from the payload.\n"
            "         c-abi  {} ({}, {})\n"
            "         c++    {} ({}, payload)\n"
            "       The payload's C++ runtime was configured against the "
            "payload's C library, and its configuration is recorded in the "
            "headers it ships. It was never configured for this one.\n"
            "       Supply a C++ runtime from the dependency graph, or take "
            "both from the payload.",
            ts.cAbi.interfaceName, ts.cAbi.impl, origin_name(ts.cAbi.origin),
            ts.cxx.interfaceName, ts.cxx.impl);
    return std::nullopt;
}

// ── Rule two, part two: declared requirements ────────────────────────────────
//
// A REQUIREMENT IS CHECKED AGAINST THE RESOLVED LAYER, NOT AGAINST THE
// REQUEST. `requires = ["mcpp:compiler=llvm"]` is satisfied by whatever the
// compiler layer actually resolved to, which is the only value that will be on
// the command line.
//
// Nothing here knows what `llvm` or `compiler-rt` mean. The comparison is
// between two strings a package chose and a supplier declared, and a mismatch is
// reported by naming both — which is what a reader needs and what an engine
// hardcoding a table of families could not produce for a family it had not
// heard of.
// `compilerStatedBy` NAMES WHERE THE COMPILER CAME FROM, AND THE ADVICE IS
// WRONG WITHOUT IT.
//
// Until 2026.8.26.2 a compiler requirement mcpp could satisfy by itself still
// refused, and the first remedy it offered was `mcpp toolchain default <fam>` —
// a GLOBAL change, made because ONE project's dependency asked. Now the graph's
// requirement is applied wherever mcpp's own answer was revisable, so the only
// way to reach this branch is a compiler the project stated itself. In that
// situation the global default is not what is being used and changing it fixes
// nothing: the advice has to point at the statement that actually decided.
//
// Empty = the caller does not know (unit tests, and any future caller); the
// generic wording then applies.
inline std::optional<std::string>
check_requirements(const TargetSide& ts, std::span<const Requirement> reqs,
                   std::string_view compilerStatedBy = {}) {
    constexpr std::string_view kPad = "         ";
    for (auto const& r : reqs) {
        // A private requirement does not bind the graph (see `cxx_islands`).
        if (r.privateScope) continue;
        // An entry with no `=<implementation>` asks only that the layer be
        // supplied by someone, which the absence check below still answers.
        auto const& have = layer_of(ts, r.layer);
        if (!r.interfaceName.empty() && have.interfaceName == r.interfaceName)
            continue;
        if (r.interfaceName.empty() && !have.absent()) continue;

        auto name = cap_layer_name(r.layer);
        // What to do about it depends on which layer disagreed, and there are
        // only two answers: the compiler is chosen by the toolchain axis, and
        // every other layer by the dependency graph.
        std::string advice =
            r.layer == CapLayer::Compiler
                ? (compilerStatedBy.empty()
                    ? std::format(
                          "  help: select that compiler for this project:\n"
                          "           [toolchain]\n"
                          "           default = \"{}\"\n"
                          "       or, for one target only:\n"
                          "           [target.<triple>]\n"
                          "           toolchain = \"{}\"",
                          r.interfaceName, r.interfaceName)
                    : std::format(
                          "       This build's compiler is stated in {}, and a "
                          "compiler the project states\n"
                          "       outranks one its dependencies ask for.\n"
                          "       Change it to `{}`, or remove it — with nothing "
                          "stated, mcpp takes the\n"
                          "       compiler the graph requires and changes no "
                          "configuration to do it.",
                          compilerStatedBy, r.interfaceName))
                : std::format(
                      "  help: depend on a package that declares `provides = "
                      "[\"mcpp:{}={}\"]`\n"
                      "  help: or remove the package that requires it",
                      name, r.interfaceName);

        if (have.absent())
            return std::format(
                "`{}` requires the {} to be `{}`, and nothing supplies that "
                "layer.\n"
                "{}{:<17} {}\n{}",
                r.requiredBy, name,
                r.interfaceName.empty() ? "supplied" : r.interfaceName,
                kPad, name, "—", advice);

        std::string resolved = have.impl.empty()
            ? std::format("{:<14} ({})", have.interfaceName,
                          origin_name(have.origin))
            : std::format("{:<14} ({}, {})", have.interfaceName, have.impl,
                          origin_name(have.origin));
        return std::format(
            "`{}` requires the {} to be `{}`.\n"
            "{}{:<17} {}\n"
            "{}{:<17} {:<14} (required by {})\n"
            "       An implementation is configured for the layer beneath it, "
            "and this one\n"
            "       was never configured for the one that resolved.\n{}",
            r.requiredBy, name, r.interfaceName,
            kPad, name, resolved,
            kPad, "required", r.interfaceName, r.requiredBy,
            advice);
    }
    return std::nullopt;
}

// ── The triple is a request; the target side is the fact ────────────────────
//
// REPORTED RATHER THAN REFUSED, AND THE SEVERITY WAS DECIDED BY A
// MEASUREMENT RATHER THAN BY THE PRINCIPLE.
//
// The first version refused. It is the semantically clean answer — the name
// says one C library, the artifact contains another, and only one of the two
// can be true. It also broke every project and every CI configuration that
// spells the host target `x86_64-linux-gnu`, which is what `mcpp toolchain
// list` prints and therefore what people write. mcpp's own openkal matrix was
// the first casualty.
//
// What decides the severity is that the request changes NOTHING. The graph
// supplies the C library either way; the segment is ignored, not violated. A
// build that would be identical without the segment is not a build to refuse —
// it is a build whose name misdescribes it, and saying so is the whole
// remedy.
//
// The remedy has to be actionable, which is why `x86_64-linux` had to work
// first. Telling someone their target name is wrong is only useful once there
// is a right one to give them.
inline std::optional<std::string> check_request(const TargetSide& ts) {
    // TWO AXES REACH HERE, AND EXEMPTING THE SECOND WAS THE DEFECT.
    //
    // `CLibrary` is the obvious one: on Linux the segment names the C library
    // outright. `ObjectAbi` was exempted on the grounds that `gnu` on Windows
    // names the Itanium C++ ABI rather than a C library — true, and incomplete.
    // The segment there bundles TWO things: the object ABI, which is honoured,
    // and MinGW's C runtime, which a graph-supplied C library replaces. The
    // second half is a name/fact disagreement of exactly the shape this
    // function exists to report, and it went unreported.
    //
    // Measured, one project, two spellings, same graph:
    //
    //     --target x86_64-linux-gnu     c-abi musl (graph)   warned
    //     --target x86_64-windows-gnu   c-abi musl (graph)   silent   ← the defect
    //
    // `ObjectFormat` STAYS EXEMPT, and not for symmetry. `elf` never names a
    // C library on any platform, so "the target name asks for the `elf` C ABI"
    // would be nonsense rather than merely noisy. That axis is glossed in the
    // report instead.
    if (ts.envAxis != EnvAxis::CLibrary && ts.envAxis != EnvAxis::ObjectAbi)
        return std::nullopt;
    if (ts.requestedCAbi.empty()) return std::nullopt;
    if (ts.cAbi.absent()) return std::nullopt;
    // Through the alias helper, not by equality: the request keeps the triple's
    // `gnu` spelling and the answer now names the library (`glibc`/`ucrt`), so
    // plain equality would report a mismatch on every ordinary `-gnu` build.
    if (c_abi_request_satisfied(ts.requestedCAbi, ts.cAbi.interfaceName))
        return std::nullopt;
    // A prebuilt or payload C library IS what the request selected — the
    // request is how it was selected. Only a supplier chosen by something else
    // can disagree with it.
    if (!ts.cAbi.fromGraph()) return std::nullopt;

    // On the object-ABI axis the name is half honoured, and saying only that it
    // is "inaccurate" would suggest the ABI changed too. It did not.
    std::string aside;
    if (ts.envAxis == EnvAxis::ObjectAbi)
        aside = std::format(
            "\n       The object ABI `{}` selects is unaffected; what it does "
            "not select here is the\n       C library.",
            ts.requestedCAbi);

    return std::format(
        "the target name asks for the `{}` C ABI and the dependency graph "
        "supplies `{}`.\n"
        "       The graph decides, so the build below uses `{}` — the name is "
        "what is inaccurate,\n"
        "       not the artifact.{}\n"
        "       Drop the segment to say what is actually meant:\n"
        "           --target {}",
        ts.requestedCAbi, ts.cAbi.interfaceName, ts.cAbi.interfaceName, aside,
        ts.requestFreeTarget.empty() ? std::string("<arch>-<os>")
                                     : ts.requestFreeTarget);
}

// ── Rule one: one supplier per layer ─────────────────────────────────────────
//
// A C library, a kernel interface and a C++ runtime are MUTUALLY EXCLUSIVE
// CHOICES, not additive contributions. Two suppliers is an error, and it must be
// an error rather than a silent pick: the failure mode of choosing wrong is not
// a link error but a program that runs and occasionally does not.
struct Conflict {
    CapLayer    layer;
    std::string first;        // package id
    std::string firstVia;     // empty when a direct dependency
    std::string second;
    std::string secondVia;
};

inline std::string format_conflict(const Conflict& c) {
    auto via = [](std::string_view v) {
        return v.empty() ? std::string("a direct dependency")
                         : std::format("via {}", v);
    };
    return std::format(
        "two packages supply the {}, and it is a choice rather than a "
        "contribution.\n"
        "         {}  ({})\n"
        "         {}  ({})\n"
        "       A build has exactly one {}. Remove one of them, or depend on a "
        "package that reexports the one you want.",
        cap_layer_name(c.layer),
        c.first, via(c.firstVia), c.second, via(c.secondVia),
        cap_layer_name(c.layer));
}

// ── Report ───────────────────────────────────────────────────────────────────
//
// The build prints what it RESOLVED, and that is why this design adds no
// manifest field for the same information. A line in a manifest states an
// intention that goes stale when the packages beneath it change; this states
// the outcome and cannot.
//
// BY DEFAULT IT PRINTS ONLY THE LAYERS THE COMPILER PAYLOAD DID NOT SUPPLY.
// A zero-configuration build resolves all five from one payload, and five lines
// reading `(payload)` carry no information — they are the answer to a question
// nobody asked. What earns a line is a layer that came from somewhere else.
//
// `verbose` prints all five, and DIAGNOSTICS ALWAYS DO: an error must show the
// evidence it rests on, including the parts that are ordinary.
inline std::string format_layers(const TargetSide& ts, bool verbose) {
    // Thirteen spaces so the layer names sit under the triple rather than under
    // the status verb: the caller's status line right-aligns a verb in twelve
    // columns and follows it with one space.
    constexpr std::string_view kIndent = "             ";
    const std::pair<std::string_view, const Layer&> rows[] = {
        { "compiler",         ts.compiler         },
        { "compiler-runtime", ts.compilerRuntime  },
        { "kernel-abi",       ts.kernelAbi        },
        { "c-abi",            ts.cAbi             },
        { "c++-abi",          ts.cxx              },
    };

    // WHETHER THE STACK IS SHOWN AT ALL IS DECIDED BEFORE ANY ROW IS
    // WRITTEN, AND THE FIRST VERSION DECIDED IT PER ROW.
    //
    // An absent layer is a statement rather than a gap, so it belongs in a
    // report that is showing the stack and nowhere else. Asking "has anything
    // been printed yet" made that depend on ORDER: a bare-metal build has an
    // absent `kernel-abi` above a prebuilt `c-abi`, so the statement was
    // swallowed while the line below it printed. Two passes, and the question
    // is asked once.
    const bool showing = verbose || std::any_of(
        std::begin(rows), std::end(rows), [](auto const& r) {
            return !r.second.absent() && r.second.origin != Origin::Payload;
        });
    if (!showing) return {};

    std::string out;
    for (auto const& [label, l] : rows) {
        if (!verbose && l.origin == Origin::Payload) continue;
        if (l.absent()) {
            out += std::format("{}{:<17} —\n", kIndent, label);
            continue;
        }
        std::string suffix = l.subset ? ", subset" : "";
        // One column layout whether or not an implementation is named, so the
        // rows read as a table rather than as a list of sentences.
        const std::string_view from = l.byPlatform ? std::string_view("platform")
                                    : l.custom     ? std::string_view("custom")
                                                   : origin_name(l.origin);
        const auto shown = l.version.empty() ? l.interfaceName
                                             : std::format("{} {}", l.interfaceName, l.version);
        if (l.impl.empty())
            out += std::format("{}{:<17} {:<14} ({}{})\n", kIndent, label,
                               shown, from, suffix);
        else
            out += std::format("{}{:<17} {:<14} ({}, {}{})\n", kIndent, label,
                               shown, l.impl, from, suffix);
    }
    return out;
}

inline std::string format_report(const TargetSide& ts, std::string_view targetName,
                                 bool verbose = false, std::string_view request = {},
                                 std::string_view fallback = {}) {
    // The head carries no verb of its own: the caller supplies one through the
    // status line's own padding, and the layer lines below are indented to sit
    // under it. A request that is a pattern reads `<request> → <identity>`
    // (SPEC-016 §4.5), with the compiler's triple beside it; a selection that
    // passed over its first candidate says why, on the same line.
    std::string head;
    if (!request.empty() && request != targetName) {
        head = std::format("{} → {}", request, targetName);
        if (!ts.llvmTriple.empty() && ts.llvmTriple != targetName) head += std::format(" ({})", ts.llvmTriple);
    } else {
        head = (ts.llvmTriple.empty() || ts.llvmTriple == targetName)
            ? std::format("{}", targetName)
            : std::format("{} → {}", targetName, ts.llvmTriple);
    }
    if (!fallback.empty()) head += std::format("; {}", fallback);

    // WHEN THE SEGMENT IS NOT A C LIBRARY, SAY WHAT IT IS — HERE, WHERE THE
    // READER IS LOOKING AT IT.
    //
    // `x86_64-windows-gnu` above a line reading `c-abi musl` is not a
    // contradiction. Measured on the artefact of exactly that build:
    //
    //     imports        ntdll, KERNEL32, SHELL32 — no msvcrt, no ucrtbase
    //     `_Z…` symbols  4507
    //     `?…`  symbols  0
    //
    // The first line is why `c-abi musl` is honest: none of MinGW's C runtime
    // is linked. The other two are what `gnu` actually selected — the Itanium
    // C++ ABI rather than Microsoft's.
    //
    // AND IT CORRESPONDS TO NO ROW OF THIS REPORT, WHICH IS THE POINT. The
    // five layers record who SUPPLIES each layer; `gnu` names a convention the
    // OBJECTS FOLLOW, and several layers must agree on it. Pointing the reader
    // at `c++-abi libc++` would be a second wrong answer: libc++ is one
    // implementation of the standard library, libstdc++ is another, and both
    // sit on the Itanium ABI. The gloss therefore names the ABI itself, whose
    // name appears in no row and so cannot be mistaken for one.
    //
    // A warning would be wrong — it would fire on every legitimate MinGW build
    // and would say something false. A noun on the head line is not a
    // diagnostic; it is the missing half of a name the report was already
    // showing.
    //
    // Scoped to the case that actually reads as a contradiction: the segment is
    // present, it does not name a C library here, and the C library came from
    // somewhere the segment did not choose. A payload C library IS selected by
    // the triple, so `gnu → ucrt` follows visibly and needs no gloss.
    // `ObjectFormat` ONLY. The object-ABI axis used to be glossed here and is
    // now WARNED about instead — see `check_request`. Leaving both in place
    // would say the same thing twice, once as an aside and once as a warning,
    // which reads as two different findings.
    if (ts.envAxis == EnvAxis::ObjectFormat
        && !ts.requestedCAbi.empty()
        && !ts.cAbi.absent() && ts.cAbi.fromGraph()
        && !c_abi_request_satisfied(ts.requestedCAbi, ts.cAbi.interfaceName)) {
        head += std::format("   ({} selects {}, not a C library)",
                            ts.requestedCAbi,
                            env_axis_noun(ts.envAxis, ts.requestedCAbi));
    }
    head += '\n';

    auto body = format_layers(ts, verbose);
    if (!body.empty() && body.back() == '\n') body.pop_back();
    if (body.empty()) { head.pop_back(); return head; }
    return head + body;
}

// The islands of a resolved target side: each private C++ requirement the
// graph's C++ layer does not meet. One it meets is no island -- the graph
// unifies where it can (U before I, design 2026-10-26 §6.3).
// ── Rule two, made checkable: the layers stand on one another ──────────────────
//
// Each layer is configured for the one beneath it (SPEC-002 §3.2). A supplier
// states what it stands on with `requires`: openkal-musl requires the
// kernel-abi, an implementation of openkal written above a C library requires
// the c-abi. When the suppliers of the graph's layers require one another in a
// circle, no layer is beneath the other: the composition builds and the
// program calls itself at run time (measured 2026-11-10: openkal-posix beneath
// openkal-musl recursed between `kal_time_wall` and `clock_gettime`). The
// circle is refused here, naming each supplier and what it requires.
//
// Only layers the graph supplies take part: a payload or a prebuilt base has
// no requirements, and the compiler is not supplied by a package.
inline std::optional<std::string>
check_layer_cycle(const TargetSide& ts, std::span<const Requirement> reqs) {
    constexpr CapLayer kLayers[] = {CapLayer::CompilerRuntime, CapLayer::KernelAbi,
                                    CapLayer::CAbi, CapLayer::CxxAbi};
    auto package_of = [](std::string_view id) {
        const auto at = id.find('@');
        return at == std::string_view::npos ? id : id.substr(0, at);
    };
    // The layer a requiring package supplies, if it supplies one of the graph's.
    auto supplied_by = [&](std::string_view requiredBy) -> std::optional<CapLayer> {
        for (auto l : kLayers) {
            auto const& have = layer_of(ts, l);
            if (have.fromGraph() && !have.impl.empty()
                && package_of(have.impl) == package_of(requiredBy))
                return l;
        }
        return std::nullopt;
    };
    // edges[a][b]: the supplier of layer a requires layer b, which the graph supplies.
    bool edges[5][5] = {};
    for (auto const& r : reqs) {
        if (r.privateScope || r.layer == CapLayer::Compiler) continue;
        auto from = supplied_by(r.requiredBy);
        if (!from || *from == r.layer || !layer_of(ts, r.layer).fromGraph()) continue;
        edges[static_cast<int>(*from)][static_cast<int>(r.layer)] = true;
    }
    // At most four nodes: a depth-first walk from each, recording the path.
    for (auto start : kLayers) {
        std::vector<CapLayer> path{start};
        std::function<bool(CapLayer)> walk = [&](CapLayer at) -> bool {
            for (auto next : kLayers) {
                if (!edges[static_cast<int>(at)][static_cast<int>(next)]) continue;
                if (next == start) return true;
                if (std::ranges::find(path, next) != path.end()) continue;
                path.push_back(next);
                if (walk(next)) return true;
                path.pop_back();
            }
            return false;
        };
        if (!walk(start)) continue;
        std::string chain;
        for (std::size_t i = 0; i < path.size(); ++i) {
            const auto next = path[(i + 1) % path.size()];
            chain += std::format("\n         `{}` supplies the {} and requires the {}",
                                 layer_of(ts, path[i]).impl, cap_layer_name(path[i]),
                                 cap_layer_name(next));
        }
        return std::format(
            "the suppliers of the target side require one another in a circle [layer-cycle]:{}\n"
            "       Each layer is built for the one beneath it (SPEC-002 §3.2); here no layer is "
            "beneath the other,\n"
            "       and the program would call itself. Supply one of these layers from a package "
            "that does not require the other\n"
            "       (an implementation written above a C library runs over the system's own "
            "C library, not over one built on it).",
            chain);
    }
    return std::nullopt;
}

inline std::vector<Island> cxx_islands(const TargetSide& ts, std::span<const Requirement> reqs) {
    std::vector<Island> out;
    for (auto const& r : reqs) {
        if (!r.privateScope || r.layer != CapLayer::CxxAbi) continue;
        if (!r.interfaceName.empty() && ts.cxx.interfaceName == r.interfaceName) continue;
        out.push_back({r.requiredBy, r.interfaceName});
    }
    return out;
}

} // namespace mcpp::targetside
