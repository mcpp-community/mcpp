// mcpp.build.prepare_inputs — the inputs a build plan is derived FROM, split out
// of mcpp.build.prepare.
//
// WHY. `prepare.cppm` was 6521 lines and 16.4s to compile — 22% of this
// repository's critical build path and its only real outlier. A module that
// large is worth splitting on architecture grounds alone; the build-time effect
// is a bonus and, since the split schedule landed, a smaller one (an interface
// now blocks importers for ~22% of its compile rather than all of it).
//
// WHAT A SPLIT HAS TO BE TO HELP THE CRITICAL PATH. Extracting a piece that
// `prepare` then imports makes the chain LONGER, not shorter: `... -> this ->
// prepare -> ...` is still serial, and prepare only sheds the cost this module
// now pays. It shortens the path only for consumers that can import THIS
// instead of prepare — which is why the pieces chosen here are the ones with no
// dependency on the rest of prepare: cfg() predicate evaluation and the
// fingerprint canonicalisers.
//
// They are re-exported from `mcpp.build.prepare`, so no caller had to change.
export module mcpp.build.prepare_inputs;

import std;
import mcpp.manifest;
import mcpp.toolchain.model;
import mcpp.toolchain.fingerprint;
import mcpp.toolchain.triple;

export namespace mcpp::build {

// THE ROOT'S ABI, ONE RECORD (design 2026-11-27 §3.2.2, mcpp#1029): the three
// `[target.<selector>.abi]` members as the graph is built with them, resolved
// once -- the long-jump model follows the exception model when unstated,
// whether that model came from the target row or from the project. Each field
// is the flag the member renders, empty when it renders none.
struct AbiRecord {
    std::string threads;      // `-pthread`
    std::string exceptions;   // `-fwasm-exceptions` | `-fexceptions`
    std::string longjmp;      // `-sSUPPORT_LONGJMP=<model>`
};
// Where a record is rendered: the root package (the graph's dialect flag set,
// its C flags, the link) or a dependency (its C flags: its C++ units read the
// dialect set, and the link is the root's).
enum class AbiPlace { Root, Dependency };
// The one renderer. A member that changes the code a C compiler emits
// (`threads`, `longjmp`) reaches every package's C units; `exceptions` has no
// C meaning and reaches the C++ units and the link.
void render_abi(const AbiRecord& abi, mcpp::manifest::BuildConfig& bc, AbiPlace place);

// ── L1 platform-conditional config: cfg() predicate evaluation ──────────────
// Context = the RESOLVED target's coordinates. A `[target.'cfg(...)'.build]`
// predicate is evaluated against this (target triple for a cross build, host
// for a native build), so conditional flags follow what the binary will run on
// — not the build host. See the manifest design doc.
namespace cfgpred {

// `triple` is the RESOLVED target — the host's for a native build, the
// --target one for a cross build. It is a member rather than a parameter of
// `matches()` because a bare-triple predicate and a `cfg(...)` predicate are
// two spellings of ONE question, and they must be answered from one value.
//
// They were not. `matches()` used to take the raw `--target` string alongside
// this context and short-circuit on `if (triple.empty()) return false;`, while
// `context_for()` below fell back to the host. So `cfg(linux)` matched a native
// build and `[target.'x86_64-linux-gnu'.build]` — the same statement about the
// same machine — did not, silently. That shape is the worst kind: CI passes
// `--target` and is green, the developer's plain `mcpp build` drops the flags,
// and the failure surfaces at link time naming a symbol instead of a predicate.
// manifest/types.cppm's ConditionalConfig has documented the fallback since it
// was written; this makes the bare-triple branch honour it.
// The five target-side layers (docs/14) join the triple coordinates here, but
// they arrive LATER and from a different place: the triple is known before
// dependency resolution, a layer only after it, because a package in the graph
// may supply the C library. `layersKnown` is the difference, and it is a member
// rather than an inference from emptiness because "no layer resolved" and "not
// resolved yet" are different answers and only one of them may be reported.
//
// `compiler` carries the FAMILY (`llvm`), never the driver (`clang`) — #494
// settled that, on the grounds that every place a user writes the name they
// write the family, and reporting the driver would make
// `requires = ["mcpp:compiler=llvm"]` permanently unsatisfiable.
struct Ctx {
    std::string os, arch, family, env, triple;
    std::string objectFormat;   // the row's container, `cfg(object-format = ...)`
    // The selected platform (SPEC-013 §3): the platform's name (`openkal`)
    // and its package's (`openkal-platform`); `cfg(platform = ...)` matches
    // either. Empty when the target uses none.
    std::string platform, platformPackage;
    bool        layersKnown = false;
    std::string compiler, compilerRuntime, kernelAbi, cAbi, cxxAbi;
    // The first MULTI-VALUED layer. One build can enable several accelerator
    // backends at once, which is what an inference framework shipping CUDA and
    // ROCm device code in one artifact requires, so this layer holds a set
    // rather than the single answer the other five hold.
    std::vector<std::string> accelerators;
    // THE INTERFACES OF THE KERNEL-ABI LAYER (`cfg(interface = "<name>")`): the
    // resolved provider's `[kernel-abi] provides-interfaces`, compared by
    // membership as `accelerator` is. A provider that states none provides
    // every one; a graph without the layer provides none. A package selects
    // its sources by what the implementation beneath it provides, and names
    // no implementation.
    std::vector<std::string> interfaces;
    bool interfacesStated = false;

    std::string_view layer_value(std::string_view k) const {
        if (k == "compiler")         return compiler;
        if (k == "compiler-runtime") return compilerRuntime;
        if (k == "kernel-abi")       return kernelAbi;
        if (k == "c-abi")            return cAbi;
        if (k == "c++-abi")          return cxxAbi;
        return {};
    }

    // THE SINGLE PLACE THE MULTI-VALUED CASE DIFFERS.
    //
    // A multi-valued layer compares by MEMBERSHIP, and it does so everywhere —
    // not only inside `any(...)`. The alternative, letting `any(...)` mean
    // membership while a bare key meant set equality, would make a combinator
    // change the meaning of its operand: `all(accelerator = "cuda",
    // accelerator = "rocm")` would then be unsatisfiable rather than "both
    // backends are enabled". Membership everywhere keeps `any`/`all`/`not`
    // pure boolean combinators, and a single-backend build still answers
    // `accelerator = "cuda"` true and `accelerator = "rocm"` false.
    // `none` IS THE EMPTY SET, AND AN OPEN VOCABULARY CANNOT SAY THAT BY
    // ENUMERATION.
    //
    // A CPU fallback used to be written `not(any(accelerator = "cuda",
    // accelerator = "vulkan"))`. `accelerator`'s vocabulary is OPEN by design
    // -- docs/20 states that a fifth backend is a package rather than an
    // engine change -- so that predicate's meaning changes the day a fifth one
    // exists: every fallback already written silently starts matching a build
    // that named the new backend. The failure is that the CPU implementation
    // and the device implementation compile together, or that neither does.
    //
    // The spelling is the one this manifest already uses for the same idea:
    // `os = "none"` is bare metal (docs/05 section 2.7.2). One word, one
    // meaning, no new vocabulary.
    //
    // NOT `cpu`. That would put a second question on this axis -- the axis
    // answers "which device compiler, which architecture", and the CPU needs
    // neither -- and it would leave `cfg(accelerator = "cpu")` undecided under
    // `accel = "cuda"`: true makes the fallback compile alongside the device
    // path and destroys the mutual exclusion the seam exists for; false forces
    // every existing manifest to write `accel = "cuda, cpu"`.
    //
    // A build where BOTH a CPU path and a device path are wanted needs none of
    // this: the CPU sources go in the unconditional `[build] sources` and the
    // device sources under `cfg(accelerator = "x")`. `not(...)` was only ever
    // needed for a mutually exclusive seam, which is the case this repairs.
    bool layer_matches(std::string_view k, std::string_view v) const {
        if (k == "accelerator") {
            if (v == "none") return accelerators.empty();
            return std::ranges::find(accelerators, v) != accelerators.end();
        }
        if (k == "interface") {
            if (kernelAbi.empty()) return false;
            return !interfacesStated || std::ranges::find(interfaces, v) != interfaces.end();
        }
        return layer_value(k) == v;
    }
};

// Derive the cfg context from the resolved --target triple, falling back to
// the host for a native build. Parsing goes through triple.cppm — the single
// triple parser — so the cfg vocabulary IS the canonical triple vocabulary
// (os: linux|macos|windows, arch: GNU spellings, env: gnu|musl|msvc), and
// alias spellings ("x86_64-w64-mingw32") evaluate identically to canonical.
Ctx context_for(std::string_view targetTriple,
                       std::string_view platformPackage = {});

// ── The cfg() vocabulary ────────────────────────────────────────────────────
//
// ONE LIST PER CATEGORY, AND EVERY READER READS IT. #540 found four
// hand-written copies of other vocabularies in this repository, all drifted;
// the diagnostic added below would have been the fifth if it had transcribed
// these names instead of sharing them.
//
// TRIPLE keys are answerable from the target triple alone, which is what the
// conditional merge has before dependency resolution. LAYER keys name a
// target-side layer (docs/14) and are answerable only after the graph is
// resolved — see `merge_layer_conditional_config` in prepare.cppm for the
// second pass that evaluates them.
// The four lists are stated once, in mcpp.manifest.cfg_selector, which also
// ranks a selector's specificity by them (the order conditional tables apply
// in, SPEC-004 §3.1.1): a key known to one reader and unknown to the other is
// the drift this file's header warns about.
using mcpp::manifest::cfg::kCfgTripleKeys;
// THE LAYER KEYS SPLIT BY SCHEDULE, not by subject matter.
//
// The five in `kCfgLayerKeys` are answered BY dependency resolution: which C
// library, which compiler, which compiler runtime the graph settled on. A
// predicate naming one cannot be evaluated before the graph exists, which is
// why the second merge pass owns them and why a dependency conditioned on one
// is refused -- it would decide the answer it is asking for.
//
// `accelerator` is not like them. It is an INPUT: `--accel`, or `[build]
// accel`, read near the top of prepare() and known before the first package is
// resolved. Grouping it with the five made three things wrong at once. A
// payload could not be gated on the device it is for, so a CPU-only build of a
// project that also has a CUDA island downloaded the whole vendor toolkit. A
// dependency under `cfg(accelerator = ...)` was warned about and dropped,
// though nothing about it is circular. And the section was carried to the late
// pass for no reason at all.
//
// Both sets are the cfg VOCABULARY, so `is_cfg_layer_key` still answers for
// either; only the schedule question (`uses_layer`) distinguishes them.
using mcpp::manifest::cfg::kCfgEarlyLayerKeys;
using mcpp::manifest::cfg::kCfgLayerKeys;
using mcpp::manifest::cfg::kCfgFamilyBareword;

// Answerable before resolution. Its value comes from the build's own accel.
bool is_cfg_early_layer_key(std::string_view k);
// Answerable only after resolution -- what the second merge pass owns.
bool is_cfg_late_layer_key(std::string_view k);
// The vocabulary question: is this a layer key at all. Both sets, because an
// unknown token must stay unknown and `accelerator` is not one.
bool is_cfg_layer_key(std::string_view k);

// Recursive-descent evaluator over the inside of `cfg(...)`:
//   expr := all(list) | any(list) | not(expr) | key="value" | bareword
//   key  ∈ kCfgTripleKeys ∪ kCfgLayerKeys   bareword ∈ kCfgBarewords
//
// THE EVALUATOR IS ALSO THE VALIDATOR. `seenKeys`/`seenWords` let one
// traversal answer three questions — does it match, does it name a layer, does
// it name anything at all — because a separate validator would be a SECOND
// parser of the same grammar, and this repository has already paid for one of
// those (`[hooks]` re-parsing mcpp.toml and reporting every TOML error as an
// invalid hook configuration).
struct Parser {
    std::string_view s; std::size_t i = 0; const Ctx& c;
    std::vector<std::string>* seenKeys  = nullptr;  // every `key=` key, in order
    std::vector<std::string>* seenWords = nullptr;  // every bareword
    // Two more optional taps, used only by `os_only_platforms` below and left
    // null for `scan_predicate`'s callers so this is additive, not a rewrite.
    // `seenKV` carries the VALUE a `seenKeys` entry does not, and `combinator`
    // records whether `all`/`any`/`not` fired anywhere in the traversal — an
    // OS-only predicate is a single term, and a combinator, even one built
    // entirely from OS terms, is not the platform it happens to reduce to on
    // this one evaluation.
    std::vector<std::pair<std::string, std::string>>* seenKV = nullptr;
    bool* combinator = nullptr;
    void ws() { while (i < s.size() && std::isspace((unsigned char)s[i])) ++i; }
    bool eat(char ch) { ws(); if (i < s.size() && s[i] == ch) { ++i; return true; } return false; }
    std::string ident() {
        ws(); std::size_t b = i;
        // `-` and `+` ARE IDENTIFIER CHARACTERS, because the layer names are
        // `c-abi`, `c++-abi`, `compiler-runtime` and `kernel-abi`. Without them
        // `cfg(c-abi = "musl")` scanned as the bareword `c` followed by
        // garbage, so the one thing a diagnostic could report was the letter
        // `c`. No valid pre-existing predicate contains either character
        // outside a quoted value, so widening the scanner changes nothing that
        // used to parse.
        while (i < s.size() && (std::isalnum((unsigned char)s[i])
                                || s[i] == '_' || s[i] == '-' || s[i] == '+')) ++i;
        return std::string(s.substr(b, i - b));
    }
    std::string str() {
        ws(); if (i >= s.size() || s[i] != '"') return {};
        ++i; std::size_t b = i; while (i < s.size() && s[i] != '"') ++i;
        auto v = std::string(s.substr(b, i - b)); if (i < s.size()) ++i; return v;
    }
    bool match_alias(const std::string& a) {
        if (seenWords) seenWords->push_back(a);
        if (a == kCfgFamilyBareword) return c.family == a;
        // Any other word names a system: `os = "<word>"`. A word no row names
        // matches nothing, and `seenWords` reports it.
        return mcpp::manifest::cfg::is_bareword(a) && c.os == a;
    }
    bool match_kv(const std::string& k, const std::string& v) {
        if (seenKeys) seenKeys->push_back(k);
        if (seenKV) seenKV->emplace_back(k, v);
        if (k == "os")     return c.os == v;
        if (k == "arch")   return c.arch == v;
        if (k == "family") return c.family == v;
        if (k == "env")    return c.env == v;
        if (k == "object-format") return c.objectFormat == v;
        if (k == "platform")
            return !c.platform.empty() && (c.platform == v || c.platformPackage == v);
        // `accelerator` is answerable whenever the context carries the build's
        // accel, which is from the first pass onward -- see kCfgEarlyLayerKeys.
        if (is_cfg_early_layer_key(k)) return c.layer_matches(k, v);
        // The other layer keys are not answerable until the target side is
        // resolved. In the first (triple-only) pass this returns false and the
        // section is skipped — which is correct, because the second pass owns
        // it and would otherwise append the same inputs twice through
        // `append()`.
        if (is_cfg_late_layer_key(k))
            return c.layersKnown && c.layer_matches(k, v);
        return false;
    }
    bool expr() {
        std::string id = ident();
        if (id == "all" || id == "any") {
            if (combinator) *combinator = true;
            eat('(');
            bool acc = (id == "all");
            ws();
            if (!(i < s.size() && s[i] == ')')) {
                do { bool r = expr(); acc = (id == "all") ? (acc && r) : (acc || r); }
                while (eat(','));
            }
            eat(')');
            return acc;
        }
        if (id == "not") {
            if (combinator) *combinator = true;
            eat('('); bool r = expr(); eat(')'); return !r;
        }
        ws();
        if (i < s.size() && s[i] == '=') { ++i; return match_kv(id, str()); }
        return match_alias(id);
    }
};

// Evaluate a `[target.<predicate>]` key. Returns the cfg() result, or — for a
// non-cfg key (a bare triple) — an exact match against the resolved triple.
//
// The resolved triple comes from `c`, never from a second parameter: see the
// note on Ctx for what having two of them cost.
bool matches(const std::string& predicate, const Ctx& c);

// ── One traversal, three answers ────────────────────────────────────────────
//
// `scan_predicate` runs the REAL evaluator with a throwaway context purely to
// record which tokens the predicate names. Everything below derives from it, so
// the grammar has exactly one implementation and a predicate that the evaluator
// cannot answer is, by construction, a predicate the diagnostic reports.
struct PredicateScan {
    std::vector<std::string> keys;       // every `key=` key, in order
    std::vector<std::string> barewords;  // every bareword
};

PredicateScan scan_predicate(const std::string& predicate);

// ── #630 item 7: an OS-only selector is a platform ──────────────────────────
//
// `mcpp emit xpkg`'s descriptor has exactly three blocks — `linux`, `macosx`,
// `windows` (`mcpp::pm::emit_xpkg`) — and a `[target.<selector>]` predicate is,
// in general, a question about more axes than the descriptor has (arch, env, a
// target-side layer, a feature gate via a combinator). But a predicate that
// asks about NOTHING but the operating system answers a question the
// descriptor already has a block for, so it can be folded into that block
// instead of only producing the `publish/target-axis-tools` advisory.
//
// Built on the SAME `Parser` the evaluator (`matches`) and the diagnostic scan
// (`scan_predicate`) use, not a second reading of the predicate text: it runs
// the one grammar with two more optional taps (`seenKV`, `combinator`) and
// then asks a structural question of the result, rather than pattern-matching
// the source string. A hand-rolled string check here would be a second parser
// of `cfg(...)`, which is the shape this repository has already paid for once
// (`[hooks]` re-parsing mcpp.toml; see the comment on `Parser` above).
//
// Deliberately conservative: a combinator disqualifies the predicate even when
// every operand it combines is itself an OS term. `cfg(any(linux, macos))` is
// true on a broader set of machines than "linux" or "macosx" alone, but the
// descriptor's blocks are per platform, and folding a compound predicate into
// two of them would silently say "installed on this platform" for a predicate
// whose truth also depends on how it combines — `cfg(not(windows))` is the
// case that makes this concrete: it is exactly as OS-only as `cfg(windows)`
// syntactically, and answers a different, unbounded set of platforms (every
// platform this vocabulary does not yet name, not just "macosx and linux").
// Keeping the warning for every combinator, `not` included, means a predicate
// this function accepts is always a single OS term with no combinator wrapped
// around it — the same seven forms design record 2026-09-13-630 §8.2 lists.
//
// Returns the descriptor block names (`"linux"`, `"macosx"`, `"windows"`) an
// OS-only predicate maps onto, in the same spelling `emit_xpkg` and
// `XlingsConfig::workspaceByPlatform` use; empty for anything else, including
// a predicate this function cannot classify as OS-only at all.
std::vector<std::string> os_only_platforms(const std::string& predicate);

// True when the predicate names a target-side layer and therefore cannot be
// answered before dependency resolution. This is the classifier that keeps the
// two merge passes disjoint: `append()` is additive, so a section evaluated by
// both would contribute its inputs twice.
bool uses_layer(const std::string& predicate);

// The systems the rows name (built-in and defined), and the family word. Not inline: GCC 16.1
// emitted the std::set<std::string> members it instantiates in no object once no other module of
// the binary instantiated them, and an importer then failed to link.
std::vector<std::string> system_barewords();
bool known_bareword(std::string_view w);

// Tokens outside the vocabulary. A predicate naming one of these used to
// evaluate to false in silence, which is indistinguishable from a predicate
// that correctly did not apply — so `[target.'cfg(c-abi = "musl")'.build]` was
// dropped without a word for the entire time docs/14 documented it.
std::vector<std::string> unknown_tokens(const std::string& predicate);

// The message body, built FROM the vocabulary rather than beside it.
std::string vocabulary_sentence();

}  // namespace cfgpred

// The `[target.<triple>]` section of `t`, whichever spelling either uses: a
// section keyed `x86_64-w64-mingw32` is the `x86_64-windows-gnu` row, and one
// keyed `x86-windows-msvc` the `i686-windows-msvc` row. Every reader of a row
// asks here. Readers that compared the key exactly gave a section that applied
// to `toolchain` and not to `runner`, which is a defect nobody would think to
// look for -- measured for the `x86` spelling (2026.10.5.3). A key the parser
// does not know compares exactly: the escape hatch for a custom triple.
const mcpp::manifest::TargetEntry*
find_target_entry(const mcpp::manifest::Manifest& m,
                  const mcpp::toolchain::triple::Triple& t);

// The section a `--target` request matches: the key written as the request,
// else the section of the row the request parses to (`parsed`, which the
// selection may have completed). One lookup for the refusal of an unknown or
// `planned` row and for the refresh of the platform column (mcpp#996), so
// the two cannot disagree about whether a section answers the request.
const mcpp::manifest::TargetEntry*
find_request_entry(const mcpp::manifest::Manifest& m, std::string_view request,
                   const std::optional<mcpp::toolchain::triple::Triple>& parsed);

// The directory a configuration builds in (`exact`: named by the whole
// fingerprint, `[build] reproducibility = "strict"`), and where its products
// are placed, relative to the project's root.
std::filesystem::path target_dir(const mcpp::toolchain::Fingerprint& fp,
                                 const std::filesystem::path& root, bool exact);
std::filesystem::path product_root(const mcpp::toolchain::Toolchain& tc, std::string_view profile);

// The configuration's part of the build directory's name (workspace design
// 2026-09-29 §3). A build directory is one configuration: the inputs every
// node of one graph shares because objects compiled under two values of them
// cannot be linked or imported together. They are the C++ standard, the
// macOS deployment target, the dialect flags, the profile knobs and the
// dependency linkage, read from the root, which is the virtual root of a
// workspace plan; the toolchain, the target, the standard library, the runtime
// contract and the mcpp version enter the fingerprint beside this string.
//
// A package's own flags, sources, include directories, per-glob flags,
// C standard, module extensions and runtime needs are ATTRIBUTES of its node,
// not inputs of the configuration. They reach that package's command lines,
// and ninja, which records every edge's command, rebuilds exactly the edges
// whose commands changed. Hashing them into the directory's name instead moved
// every package of the graph to a new directory, and rebuilt all of them,
// when one package's `cxxflags` changed.
std::string canonical_configuration_flags(const mcpp::manifest::Manifest& root,
                                          bool targetIsMacos = false);

} // namespace mcpp::build

module :private;

import mcpp.build.target_layout;
import mcpp.diag;
import mcpp.modgraph.graph;
import mcpp.modgraph.scanner;
import mcpp.toolchain.apple_sdk;
import mcpp.toolchain.target_rows;
import mcpp.ui;

namespace mcpp::build {

void render_abi(const AbiRecord& abi, mcpp::manifest::BuildConfig& bc, AbiPlace place) {
    auto add = [](std::vector<std::string>& v, const std::string& flag) {
        if (!flag.empty() && std::ranges::find(v, flag) == v.end()) v.push_back(flag);
    };
    for (auto const* flag : {&abi.threads, &abi.longjmp}) add(bc.cflags, *flag);
    if (place == AbiPlace::Dependency) return;
    for (auto const* flag : {&abi.threads, &abi.exceptions, &abi.longjmp}) {
        add(bc.dialectCxxflags, *flag);
        add(bc.ldflags, *flag);
        add(bc.graphLdflags, *flag);
    }
}

} // namespace mcpp::build

namespace mcpp::build::cfgpred {

Ctx context_for(std::string_view targetTriple,
                       std::string_view platformPackage) {
    namespace triple = mcpp::toolchain::triple;
    Ctx c;
    if (!platformPackage.empty()) {
        c.platformPackage = std::string(platformPackage);
        c.platform = mcpp::manifest::platform::platform_name(platformPackage);
    }
    auto t = targetTriple.empty()
        ? std::optional<triple::Triple>(triple::host_triple())
        : triple::parse(targetTriple);
    if (t) {
        c.os     = t->os;
        c.arch   = t->arch;
        c.env    = t->env;
        c.family = t->family();
        c.objectFormat = std::string(triple::object_format_word(t->object_format()));
        // Canonical spelling on BOTH sides of the later comparison, so an
        // `x86_64-w64-mingw32` key and an `x86_64-windows-gnu` build agree.
        c.triple = t->str();
    } else {
        // Escape-hatch triple outside the language: only the leading arch
        // segment is derivable; other dimensions stay empty (never match).
        auto dash = targetTriple.find('-');
        c.arch = std::string(dash == std::string_view::npos ? targetTriple
                                                            : targetTriple.substr(0, dash));
        // Unparseable: keep it verbatim so the exact-string fallback in
        // `matches()` can still hit an explicit escape-hatch section.
        c.triple = std::string(targetTriple);
    }
    return c;
}

bool is_cfg_early_layer_key(std::string_view k) {
    return std::ranges::find(kCfgEarlyLayerKeys, k) != std::end(kCfgEarlyLayerKeys);
}

bool is_cfg_late_layer_key(std::string_view k) {
    return std::ranges::find(kCfgLayerKeys, k) != std::end(kCfgLayerKeys);
}

bool is_cfg_layer_key(std::string_view k) {
    return is_cfg_early_layer_key(k) || is_cfg_late_layer_key(k);
}

bool matches(const std::string& predicate, const Ctx& c) {
    const std::string_view triple = c.triple;
    std::string_view k = predicate;
    if (k.starts_with("cfg(") && k.ends_with(")")) {
        Parser p{ k.substr(4, k.size() - 5), 0, c };
        return p.expr();
    }
    // Bare OS/family alias sugar: `[target.linux]` ≡ `[target.'cfg(linux)']`.
    // A bareword is never a valid triple (no dash), so there is no ambiguity
    // with the exact-triple namespace. Evaluated as the cfg bareword.
    if (mcpp::manifest::cfg::is_bareword(predicate)) {
        Parser p{ predicate, 0, c };
        return p.expr();
    }
    // Bare-triple match, spelling-independent: a `[target.x86_64-w64-mingw32]`
    // key matches a resolved `x86_64-windows-gnu` build (and vice versa) —
    // both normalize through triple::parse. Unparseable keys (the explicit-
    // section escape hatch) fall back to exact string comparison.
    //
    // `c.triple` is populated for every build, native included, so this is a
    // guard and no longer a behaviour: it used to be the line that made a
    // bare-triple section silently inert without `--target`.
    if (triple.empty()) return false;
    if (auto p = mcpp::toolchain::triple::parse(predicate)) {
        if (auto rt = mcpp::toolchain::triple::parse(triple))
            return p->str() == rt->str();
    }
    return predicate == triple;
}

PredicateScan scan_predicate(const std::string& predicate) {
    PredicateScan out;
    std::string_view k = predicate;
    // Only the `cfg(...)` namespace. A bare alias or a bare triple is the
    // documented escape hatch — `matches()` falls back to an exact string
    // comparison for keys it cannot parse — and validating it would reject the
    // explicit-section spelling that hatch exists to allow.
    if (k.starts_with("cfg(") && k.ends_with(")")) {
        Ctx scratch;
        Parser p{ k.substr(4, k.size() - 5), 0, scratch, &out.keys, &out.barewords };
        (void)p.expr();
    }
    return out;
}

std::vector<std::string> os_only_platforms(const std::string& predicate) {
    std::string_view text = predicate;
    const bool wrapped = text.starts_with("cfg(") && text.ends_with(")");
    // The bare-alias sugar (`[target.windows]` ≡ `[target.'cfg(windows)']`,
    // docs/22) shares the grammar with `cfg(...)` — both are read by the same
    // `Parser::expr()` in `matches()` — so both are eligible here. Anything
    // else (an exact triple, or the unparsed escape hatch) names neither an
    // OS nor a platform on its own.
    if (!wrapped && !mcpp::manifest::cfg::is_bareword(predicate))
        return {};
    std::string_view inner = wrapped ? text.substr(4, text.size() - 5) : text;

    Ctx scratch;
    std::vector<std::pair<std::string, std::string>> kv;
    std::vector<std::string> words;
    bool combinator = false;
    Parser p{ inner, 0, scratch, nullptr, &words, &kv, &combinator };
    (void)p.expr();

    // A combinator, or more than one term, disqualifies the predicate — see
    // the comment above for why even an all-OS combinator does.
    if (combinator || kv.size() + words.size() != 1) return {};

    if (words.size() == 1) {
        // `unix` is the one bareword naming TWO platforms (docs/22: it means
        // `c.family == "unix"`, which macOS and Linux both satisfy and Windows
        // does not) — matching `matches()`'s own `match_alias`.
        if (words[0] == "unix")    return { "linux", "macosx" };
        if (words[0] == "linux")   return { "linux" };
        if (words[0] == "windows") return { "windows" };
        if (words[0] == "macos")   return { "macosx" };
        return {};   // an unrecognised bareword names no platform
    }
    // kv.size() == 1: only `os = "<value>"` answers a platform; any other key
    // (arch, env, a layer, an unrecognised one) is not an OS question.
    auto const& [key, value] = kv.front();
    if (key != "os") return {};
    if (value == "linux")   return { "linux" };
    if (value == "windows") return { "windows" };
    if (value == "macos")   return { "macosx" };
    return {};   // `os = "<something this vocabulary does not name>"`
}

bool uses_layer(const std::string& predicate) {
    auto scan = scan_predicate(predicate);
    // The LATE keys only. A predicate naming `accelerator` is answered in the
    // first pass, so claiming it here would move it to a pass that adds
    // nothing and takes away the ability to gate a payload or a dependency on
    // the device it is for.
    return std::ranges::any_of(scan.keys,
                               [](auto const& k) { return is_cfg_late_layer_key(k); });
}

std::vector<std::string> system_barewords() {
    std::set<std::string> systems;
    for (auto const* r : mcpp::toolchain::target::rows())
        if (!r->os.empty()) systems.emplace(r->os);
    std::vector<std::string> out{ std::string(kCfgFamilyBareword) };
    out.insert(out.end(), systems.begin(), systems.end());
    return out;
}

bool known_bareword(std::string_view w) {
    if (w == kCfgFamilyBareword) return true;
    return std::ranges::any_of(mcpp::toolchain::target::rows(), [&](auto const* r) { return r->os == w; });
}

std::vector<std::string> unknown_tokens(const std::string& predicate) {
    auto scan = scan_predicate(predicate);
    std::vector<std::string> out;
    auto add = [&](const std::string& t) {
        if (t.empty()) return;
        if (std::ranges::find(out, t) == out.end()) out.push_back(t);
    };
    for (auto const& k : scan.keys)
        if (std::ranges::find(kCfgTripleKeys, k) == std::end(kCfgTripleKeys)
            && !is_cfg_layer_key(k))
            add(k);
    for (auto const& w : scan.barewords)
        if (!known_bareword(w))
            add(w);
    return out;
}

std::string vocabulary_sentence() {
    std::string keys, words;
    for (auto k : kCfgTripleKeys) { if (!keys.empty()) keys += ", "; keys += k; }
    for (auto k : kCfgLayerKeys)  { if (!keys.empty()) keys += ", "; keys += k; }
    for (auto const& w : system_barewords()) { if (!words.empty()) words += ", "; words += w; }
    return std::format("Supported keys: {}. Supported barewords: {}, and the system of a row a platform "
                       "defines.", keys, words);
}

} // namespace mcpp::build::cfgpred

namespace mcpp::build {

const mcpp::manifest::TargetEntry*
find_target_entry(const mcpp::manifest::Manifest& m,
                  const mcpp::toolchain::triple::Triple& t) {
    if (auto it = m.targetOverrides.find(t.str()); it != m.targetOverrides.end())
        return &it->second;
    for (auto const& [key, entry] : m.targetOverrides) {
        if (auto k = mcpp::toolchain::triple::parse(key); k && k->str() == t.str())
            return &entry;
    }
    return nullptr;
}

const mcpp::manifest::TargetEntry*
find_request_entry(const mcpp::manifest::Manifest& m, std::string_view request,
                   const std::optional<mcpp::toolchain::triple::Triple>& parsed) {
    if (auto it = m.targetOverrides.find(std::string(request)); it != m.targetOverrides.end())
        return &it->second;
    return parsed ? find_target_entry(m, *parsed) : nullptr;
}

std::filesystem::path target_dir(const mcpp::toolchain::Fingerprint& fp,
                                 const std::filesystem::path& root, bool exact)
{
    // Named by the configuration's lineage, which the commands compiled there
    // name (2026-11-12 §17, W1) and which states the target; the evolving rest
    // is recorded inside. Under the strict level, by the whole fingerprint: a
    // directory then holds what one exact set of inputs made (design
    // 2026-12-28 §2.6).
    return mcpp::build::target_layout::configuration(root / "target", exact ? fp.hex : fp.lineage);
}

std::filesystem::path product_root(const mcpp::toolchain::Toolchain& tc, std::string_view profile) {
    // The canonical triple names the products' directory (D1: `target/
    // x86_64-windows-gnu/`, not the GNU spelling the compiler reports via
    // -dumpmachine) — alias inputs land in the same directory. Triples
    // outside the language keep their raw spelling.
    auto triple = tc.targetTriple.empty() ? std::string{"unknown"} : tc.targetTriple;
    if (auto t = mcpp::toolchain::triple::parse(triple)) triple = t->str();
    return mcpp::build::target_layout::products(triple, profile);
}

std::string canonical_configuration_flags(const mcpp::manifest::Manifest& root,
                                          bool targetIsMacos) {
    std::string s;
    s += "-std="; s += root.package.standard;
    s += " -fmodules";
    if (auto dtv = mcpp::toolchain::apple::deployment_target(
            targetIsMacos, root.buildConfig.macosDeploymentTarget);
        !dtv.empty()) {
        s += " macos_deployment_target=";
        s += dtv;
    }
    for (auto const& flag : root.buildConfig.dialectCxxflags) {
        s += " dialect:";
        s += flag;
    }
    s += " opt=";   s += root.buildConfig.optLevel;
    s += " debug="; s += root.buildConfig.debug ? (root.buildConfig.debugLines ? "lines" : "1") : "0";
    s += " lto=";   s += root.buildConfig.lto   ? "1" : "0";
    s += " strip="; s += root.buildConfig.strip ? "1" : "0";
    // Only when on: a profile that has neither keeps the identity it had.
    if (root.buildConfig.ndebug)    s += " ndebug=1";
    if (root.buildConfig.trimPaths) s += " trim_paths=1";
    if (root.buildConfig.splitDebuginfo) s += " split_debuginfo=1";
    if (!root.buildConfig.dependencyDebug.empty()) s += " dependency_debug=" + root.buildConfig.dependencyDebug;
    if (!root.buildConfig.dependencyLinkage.empty()) {
        s += " deplinkage=";
        s += root.buildConfig.dependencyLinkage;
    }
    return s;
}

} // namespace mcpp::build

