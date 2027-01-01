// mcpp.manifest.platform -- the data a platform states (SPEC-013; design
// 2026-10-28-platforms-design.md §4).
//
// A PLATFORM is one reusable, versioned configuration of a class of targets:
// the toolchain, the default provider of each target-side layer, the tools the
// build runs on this machine, the compile and link conventions, the artifact's
// naming and sealing, and the runner. A platform package states it in its own
// manifest under `[platform]`; a project overrides it field by field under
// `[target.<selector>]` (and the host graph's under `[host]`) with the same key
// names; a build program states the parts that must be computed with
// directives of the same meaning. All three read into `Statement`, every field
// carrying the place it was stated, so the engine merges one structure and
// reports one source per value.
//
// This module is pure data. The parser is mcpp.manifest.toml's (it owns the
// TOML document and the dependency grammar); selection, merging, injection and
// reporting are the engine's (`src/platform`).

export module mcpp.manifest.platform;

import std;
import mcpp.pm.dep_spec;

export namespace mcpp::manifest::platform {

// The tier a value was stated at. Ordered by precedence where tiers compete:
// a later tier replaces an earlier one field by field (§4.5).
enum class Tier : std::uint8_t {
    BuiltIn,   // the engine's own conventions for a host target
    Index,     // the target table's platform column, answered by the index (§3.1 step 5)
    Platform,  // the platform package's `[platform]` section
    Program,   // the platform's plugin or a build program (directives)
    Config,    // config.toml: `[target.<selector>]`, `[host]`
    Manifest,  // the project's mcpp.toml: `[target.<selector>]`, `[host]`
    Env,       // MCPP_TARGET_<TRIPLE>_<KEY>, MCPP_HOST_PLATFORM
    Flag,      // --platform, --host-platform
    Graph,     // a package of the dependency graph provides it (§4.3)
};

constexpr std::string_view tier_name(Tier t) {
    switch (t) {
        case Tier::BuiltIn:  return "built-in";
        case Tier::Index:    return "index";
        case Tier::Platform: return "platform";
        case Tier::Program:  return "build-program";
        case Tier::Config:   return "config.toml";
        case Tier::Manifest: return "mcpp.toml";
        case Tier::Env:      return "env";
        case Tier::Flag:     return "flag";
        case Tier::Graph:    return "graph";
    }
    return "platform";
}

// Where one value was stated: the tier, the file and line when there is one,
// and the key as written (`[target.'cfg(platform = "openkal")'].runner`,
// `MCPP_TARGET_X86_64_OPENKAL_PLATFORM`).
struct Origin {
    Tier        tier = Tier::Platform;
    std::string file;
    int         line = 0;
    std::string key;
};

// A package a platform names: the platform itself, a layer's provider, the
// package of a tool, or the carrier.
//
// String form `"[<namespace>.]<name>@<version>"`; table form the dependency
// grammar (`version`, `path`, `git` with `rev`/`tag`/`branch`, `features`,
// `default-features`) plus `name`, which the string form carries in front of
// the `@`. A path or git source may leave `name` out: the package's own
// manifest then names it.
struct PackageRef {
    std::string               name;      // "[ns.]name"; empty: the source names it
    mcpp::pm::DependencySpec  spec;      // the source and the requests on the edge
    // `tools.<name> = { program = "<program>" }`: a program found in a
    // declared payload or on PATH, not built.
    std::string               program;
    // `tools.<name> = { ..., published = "xim:<name>@<version>" }`: the finished
    // program as an ecosystem payload, taken where the host starts images
    // itself and builds none (SPEC-013 §4.3). Read for `tools` alone.
    std::string               published;
    // `layers.<layer> = false`: the platform provides no package for the layer.
    bool                      off = false;
    // `layers.<layer> = "xim:<name>@<version>"`: an ecosystem payload, a
    // prebuilt supplier of the layer and not a package of the graph (design
    // 2026-11-22 §3.1); the reference as written, which `companions` spells
    // the same way.
    std::string               payload;

    bool empty() const {
        return name.empty() && program.empty() && !off && spec.path.empty()
            && spec.git.empty() && spec.version.empty() && payload.empty();
    }
};

// A scalar or an argv with its origin. `set` distinguishes "absent" from
// "present and empty"; the struct carries no std::optional because an
// optional of a string as a member of an exported struct instantiates its
// special members in every importer, which MSVC's standard library under
// clang refuses (see TargetEntry::sysroot in mcpp.manifest.types).
struct Text {
    std::string value;
    Origin      origin;
    bool        set = false;
};

struct Words {
    std::vector<std::string> value;
    Origin                   origin;
    bool                     set = false;
};

struct Flag {
    bool   value = false;
    Origin origin;
    bool   set = false;
};

// `runner = ["okrun", "{}"]` or `runner = { cmd = [...], host = "same-arch",
// exclusive = true }`. `host`: "" (unstated), "same-arch" (the artifact runs
// on a machine of its architecture), "any" (the runner reaches it from any
// machine, an emulator or a probe).
struct Runner {
    std::vector<std::string> cmd;
    std::string              host;
    // The `<os>-<arch>` pairs the runner program exists for (design 2026-10-29
    // §4.4): where a package that needs it can run. Unset: unknown, and a
    // package's coverage names no pair through the runner.
    std::vector<std::string> hosts;
    bool                     hostsSet = false;
    bool                     exclusive    = false;
    bool                     exclusiveSet = false;
    // The identity the runner program of a host pair is built as, where the
    // platform builds it for a system (`built-as = { "freebsd-x86_64" =
    // "x86_64-freebsd-musl" }`): a package that carries its runner reads it.
    std::map<std::string, std::string> builtAs;
    // The packages the runner is installed from on the first run.
    std::vector<std::string> requires_;
    // THE WORDS THAT TELL THE ARTIFACT THE NAME IT WAS STARTED UNDER (mcpp#1090),
    // `{}` being the name: `argv0 = ["--argv0={}"]`. A package's launcher places
    // them after the runner's program, with the name it was itself started
    // under, so a program that dispatches by its name (a multi-call program, a
    // package manager's shims) can be started through a link to the launcher.
    // Part of the command, as `requires` is: a statement that replaces `cmd`
    // states it anew.
    std::vector<std::string> argv0;
    // THE PACKAGE A MACHINE HAS THE RUNNER FROM, AND THE RELEASE OF IT AN
    // ARTIFACT NEEDS (`package = "xim:okrun"`, `floor = ["okld", "inspect",
    // "{}"]`): `floor` is a command whose program is one of `[platform.tools]`
    // and whose answer holds a line of the runner's program and `>=<version>`,
    // or another word where every release runs the artifact. A package of the
    // artifacts states both as one dependency. Part of the command, as
    // `requires` is.
    std::string              package;
    std::vector<std::string> floor;
    // WHAT `mcpp test` SETS FOR THIS RUNNER, and `mcpp run` does not: the words
    // by which the runner's program says more of a program under test (why one
    // that was asked to end has not). A variable the invocation has keeps its
    // value. Part of the command, as `requires` is.
    std::map<std::string, std::string> testEnv;
    // `not_run_exit = 77`: THE STATUS BY WHICH THE RUNNER SAYS THAT IT RAN
    // NOTHING -- no board is connected, its port belongs to another program. Any
    // other status but 0 is the artifact's failure. `mcpp test` counts such a
    // test as not run; `mcpp run` hands the status on. 0: the runner has none.
    // Part of the command, as `requires` is.
    int                      notRunExit = 0;
    // WHETHER THE RUNNER IS USED (R1, design 2026-11-15 §5.1). A runner whose
    // first use fetches a whole machine image or an emulator, or leaves state
    // outside the build tree and the package store, is stated `enabled = false`
    // by its data: `mcpp run` and `mcpp test` refuse it and say how to enable
    // it. It belongs to the command, as `requires` does: a statement that
    // replaces `cmd` states it anew (true unless written).
    bool                     enabled    = true;
    bool                     enabledSet = false;
    // THE RUNNER DOES NOT END BY ITSELF (R2): a server an operator stops. Its
    // status is not a verdict, and `mcpp test` does not use it.
    bool                     longlived    = false;
    bool                     longlivedSet = false;
    Origin                   origin;
    // `cmd` is stated. An override table may state `enabled` alone (`runner =
    // { enabled = true }`), which adjusts the runner below it.
    bool                     set = false;
};

// The four flag lists of `[platform.build]` and of each of its
// `[platform.build.'cfg(...)']` tables.
struct Flags {
    std::vector<std::string> cflags, cxxflags, asmflags, ldflags;
    bool empty() const {
        return cflags.empty() && cxxflags.empty() && asmflags.empty() && ldflags.empty();
    }
};

struct CfgFlags {
    std::string predicate;    // the selector, `cfg(arch = "aarch64")`
    Flags       flags;
    Origin      origin;
};

// One input of the link besides the objects: a file of the platform package,
// or the standard output of a program saved as `as` (assembled when it ends
// in `.S` or `.s`, linked as it is otherwise).
struct LinkInput {
    std::string              file;   // absolute, inside the package that stated it
    std::vector<std::string> from;   // argv; `from[0]` is a program name
    std::string              as;     // the file name the output is saved under
};

// `[platform.link]`: how the artifact is produced (§4).
struct Link {
    Text  driver;    // "compiler" | "lld"
    Words flags;     // given to ld.lld itself when driver = "lld"
    Text  start;     // the entry symbol
    Text  script;    // a linker script, absolute, inside the stating package
    std::vector<LinkInput> inputs;
    Origin inputsOrigin;
    bool   inputsSet = false;
    Text  exe;       // "{name}.<ext>"
    Text  shared;    // "lib{name}.<ext>"
    // Post-link steps, each an argv run on the linked file (`{}`) before it
    // is published (§4.6).
    std::vector<std::vector<std::string>> seal;
    Origin sealOrigin;
    bool   sealSet = false;
};

// `carrier = { package = "<spec>", section = "<name>", main = "<file>" }` (M3,
// §4.7): the package a self-contained program of this machine is built over,
// the section the carried artifact is placed in, and the source of the
// program's entry, a file of the stating package that runs the artifact it
// finds between `mcpp_carried_begin` and `mcpp_carried_end`.
//
// A platform may state several (an array of such tables), each for the
// `<os>-<arch>` pairs in its `hosts`; an entry without `hosts` serves every
// pair (design 2026-10-29 §4.5). `build` names how the carrier program is
// built: "row" (the default), one program per `<os>-<arch>` over the
// platform's hosted arrangement. An entry of a model this mcpp does not know
// is skipped with a warning, so a platform can add one without breaking an
// older mcpp.
struct Carrier {
    PackageRef  package;
    std::string section;
    std::string main;     // absolute
    std::vector<std::string> hosts;
    std::string build = "row";
    Origin      origin;
    bool        set = false;
};

// The `<os>-<arch>` vocabulary of `runner.hosts`, `carrier.hosts` and a
// package's coverage: a system mcpp builds programs for, and an architecture.
// `<os>-<arch>`: a system's word and an architecture's. The system is any a
// row names -- the built-in ones and those a platform defines (mcpp#911 G10);
// so the word is checked for its form here, and for being a system where a
// pair is used.
inline bool is_host_pair(std::string_view s) {
    const auto dash = s.find('-');
    if (dash == 0 || dash == std::string_view::npos || dash + 1 == s.size()) return false;
    auto word = [](std::string_view w) {
        return std::ranges::all_of(w, [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        });
    };
    return word(s.substr(0, dash)) && word(s.substr(dash + 1))
        && s.find('-', dash + 1) == std::string_view::npos;
}

// The keys of a descriptor's per-platform blocks that `descriptor_keys` may
// name (the xpkg vocabulary, `macosx` for macOS).
inline constexpr std::string_view kDescriptorKeys[] = {
    "linux", "macosx", "windows", "android", "ios", "emscripten", "openkal", "none",
};

struct LayerEntry {
    PackageRef ref;
    Origin     origin;
};

struct ToolEntry {
    PackageRef ref;
    Origin     origin;
};

// `[platform.hosted]`: the part that applies when a HOST triple selects this
// platform (§5.4).
struct Hosted {
    // The host triples the arrangement is for (`x86_64-windows-gnu` and not
    // `-msvc`: a C library of the graph needs the GNU ABI on Windows). Unset:
    // every host triple.
    Words                             targets;
    Text                              toolchain;
    std::map<std::string, LayerEntry> layers;
    bool                              set = false;
};

// Everything one source states about a platform, in the seven groups of §4.
// A ROW A PLATFORM DEFINES (`[[platform.define]]`, SPEC-016 §2): an identity the
// engine's table does not have, with the facts a build of it needs.
struct RowSpec {
    std::string triple;
    std::string tier = "preview", note, clangTriple, gccTriple, objectFormat, family, dataModel,
                exeSuffix, sharedSuffix, loader, execution, exceptions;
    std::string march, mabi, codeModel, multilib, linkEmulation;
    std::vector<std::string> flags, descriptorKeys, companions, linkWithoutMain, interfaces;
    bool standard = true, exact = false, exeSuffixFixed = false, interfacesStated = false;
    std::int64_t dlopenStaticTls = 0;   // bytes; 0: unstated
    Origin origin;
};

// A PROVIDER (`[[platform.provider]]`, SPEC-016 §3): the identities it serves and
// the part of the platform's statement that applies to them. `[platform]` is the
// provider of `targets`, and `[platform.hosted]` the hosted provider of its
// `targets`; both remain their shorthands.
struct ProviderSpec {
    std::string name;
    std::vector<std::string> serves, hosts{"*"}, pairs;
    int priority = 100;
    std::string toolchain, sysroot, linkage;
    // `platform`: the platform's own statement applies, with this provider's in
    // its place; `none`: only what the provider states, and the version group --
    // the form `[platform.hosted]` is the shorthand of.
    std::string base = "platform";
    // The C environment (G3): hosted (a C library with `main`), or freestanding;
    // unset: hosted where a C library is present.
    std::optional<bool> hosted;
    std::map<std::string, LayerEntry> layers;
    Link link;
    std::string execution;
    // The tier of this arrangement (empty: the row's), the package of the
    // system's own headers, and how its artifacts are started (SPEC-016 §3, §6).
    std::string tier, systemHeaders;
    Runner runner;
    Origin origin;
};

// A SYSTEM (`[[platform.system]]`, SPEC-016 §2.3).
struct SystemSpec {
    std::string name, uname;
    bool resources = false;
    std::vector<std::string> commandScripts;
    // What the system's rows share unless a row states its own.
    std::string objectFormat, exeSuffix, sharedSuffix;
    // The kernel headers as a package of their own (SPEC-016 §2.3): how a
    // probe measures them and a payload's layout; `header` empty: none.
    struct KernelAbi {
        std::string header;
        std::vector<std::string> version;
        std::string packed;
        std::vector<int> bits;
        std::string include, archInclude, package;
    } kernelAbi;
    // The interfaces the system provides (`cfg(interface = …)`).
    std::vector<std::string> interfaces;
    bool interfacesStated = false;
    Origin origin;
};

// A TOOLCHAIN PAYLOAD (`[[platform.payload]]`, SPEC-016 §5): the package a
// family's toolchain is for the targets it serves on the hosts it names, with
// the keys and meaning of the engine's own `[[toolchain.payload]]` table.
struct PayloadSpec {
    std::string name, family, frontendDir, buildsFor;
    std::vector<std::string> aliases, serves, hosts{"*"}, frontends;
    std::vector<std::string> tools;   // role and program under the payload root, in pairs
    bool familyVersion = true;
    Origin origin;
};

struct Statement {
    // [platform]
    Words                         targets;
    Text                          toolchain;
    Text                          sysroot;
    std::vector<std::string>      sysrootProvides;
    Runner                        runner;
    // The named runners (`runners.<name>`), each the same table as `runner`.
    std::map<std::string, Runner> runners;
    // Every carrier entry, in the order stated; `carrier_for` picks one.
    std::vector<Carrier>          carriers;
    // The descriptor blocks the platform's targets read, in order (design
    // 2026-10-29 §5.1); unset: the rows' own.
    Words                         descriptorKeys;
    Text                          plugin;
    // `plugin_phases = ["pack"]`: the preparations the program runs in
    // (`kPluginPhases`); unset: every one.
    Words                         pluginPhases;
    // `interface = ["<program>", "{request}"]`: what makes the interface by which
    // a program of a system uses a library of the platform's targets (SPEC-014 §6.1).
    Words                         interfaceProgram;
    // `universal = true`: `mcpp pack` of any of the targets packs all of them
    // into one package (SPEC-014 §3).
    Flag                          universal;
    // [platform.layers], [platform.tools]
    std::map<std::string, LayerEntry> layers;
    std::map<std::string, ToolEntry>  tools;
    // [platform.build] and its cfg tables
    Flags                         build;
    Origin                        buildOrigin;
    std::vector<CfgFlags>         buildCfg;
    // [platform.link]
    Link                          link;
    // [platform.versions]
    std::map<std::string, std::string> versions;
    Origin                        versionsOrigin;
    // [platform.hosted]
    Hosted                        hosted;

    // SPEC-016: the rows the platform defines, its providers, and the priority of
    // the provider `[platform]` itself is.
    // The C environment the provider that applies states (G3); unset: unstated.
    std::optional<bool>           cHosted;
    std::vector<RowSpec>          defines;
    std::vector<ProviderSpec>     providers;
    std::vector<SystemSpec>       systems;
    std::vector<PayloadSpec>      payloads;
    int                           priority = 100;
    bool                          prioritySet = false;

    bool empty() const {
        return !targets.set && !toolchain.set && !sysroot.set && !runner.set
            && runners.empty() && carriers.empty() && !descriptorKeys.set && !plugin.set && !universal.set && layers.empty()
            && !interfaceProgram.set
            && tools.empty() && build.empty() && buildCfg.empty()
            && !link.driver.set && !link.flags.set && !link.start.set && !link.script.set
            && !link.inputsSet && !link.exe.set && !link.shared.set && !link.sealSet
            && versions.empty() && !hosted.set && defines.empty() && providers.empty()
            && systems.empty() && payloads.empty();
    }
};

// The platform part of one `[target.<selector>]` table, or of `[host]`
// (selector empty): which platform, and the fields it overrides.
struct Override {
    std::string selector;
    PackageRef  platform;       // `platform = "<spec>"` or a table
    Origin      platformOrigin;
    bool        platformSet  = false;
    bool        platformNone = false;   // `platform = "none"`
    std::string platformBuiltin;        // `platform = "builtin:<name>"`: a built-in provider
    // `[target.<selector>.priority] <provider> = <n>` (SPEC-016 §4.3): the
    // priority of a provider for the rows the selector matches.
    std::map<std::string, int> priority;
    Origin      priorityOrigin;
    Statement   fields;
};

// The four target-side layers a platform may provide a package for (SPEC-002).
inline constexpr std::string_view kLayers[] = {
    "kernel-abi", "c-abi", "c++-abi", "compiler-runtime",
};

constexpr bool is_layer(std::string_view k) {
    for (auto l : kLayers) if (l == k) return true;
    return false;
}

// The phases `plugin_phases` names: `pack` is a preparation of `mcpp pack`,
// `build` every other one.
inline constexpr std::string_view kPluginPhases[] = { "build", "pack" };

// A PROGRAM OF THE TOOLCHAIN IN A SEAL STEP (SPEC-013 §9.3): `{tool:<role>}`.
// The roles are those `mcpp::tool()` answers and the binary utilities
// `[toolchain] tools` names; `llvm-<utility>` is that utility of an LLVM
// toolchain, and of no other.
inline constexpr std::string_view kSealToolRoles[] = {
    "cc", "cxx", "ld", "ar", "rc", "as", "mt", "ranlib", "nm", "objcopy", "strip",
    "llvm-ar", "llvm-ranlib", "llvm-nm", "llvm-objcopy", "llvm-strip",
};

// The first `{tool:<name>}` of `word` at or after `from`: where it begins, how
// long it is, and the name. An unclosed one has no name.
struct ToolWord {
    std::size_t      at = 0;
    std::size_t      size = 0;
    std::string_view name;
};
inline std::optional<ToolWord> find_tool_word(std::string_view word, std::size_t from = 0) {
    constexpr std::string_view kOpen = "{tool:";
    const auto at = word.find(kOpen, from);
    if (at == std::string_view::npos) return std::nullopt;
    const auto close = word.find('}', at + kOpen.size());
    if (close == std::string_view::npos) return ToolWord{ at, word.size() - at, {} };
    return ToolWord{ at, close + 1 - at, word.substr(at + kOpen.size(), close - at - kOpen.size()) };
}

// The keys a `[platform]` section may carry, and those of its sub-tables. One
// list per table, read by the parser's unknown-key sweep and by the tests.
inline constexpr std::string_view kPlatformKeys[] = {
    "targets", "toolchain", "sysroot", "runner", "runners", "carrier", "plugin", "plugin_phases",
    "interface", "universal", "descriptor_keys", "layers", "tools", "build", "link", "versions", "hosted",
    "define", "provider", "system", "payload", "priority",
};
inline constexpr std::string_view kDefineKeys[] = {
    "triple", "tier", "note", "standard", "exact", "clang-triple", "gcc-triple", "object-format", "family",
    "data-model", "exe-suffix", "shared-suffix", "loader", "execution", "march", "mabi",
    "code-model", "multilib", "flags", "link-emulation", "descriptor-keys", "companions", "exceptions",
    "exe-suffix-fixed", "link-without-main", "interfaces", "dlopen-static-tls",
};
inline constexpr std::string_view kProviderKeys[] = {
    "name", "serves", "priority", "hosts", "pairs", "toolchain", "sysroot", "linkage", "base",
    "hosted", "layers", "link", "execution", "tier", "system-headers", "runner",
};
inline constexpr std::string_view kSystemKeys[] = {
    "name", "uname", "resources", "command-scripts", "object-format", "exe-suffix", "shared-suffix",
    "kernel-abi", "interfaces",
};
inline constexpr std::string_view kPayloadKeys[] = {
    "name", "aliases", "family", "serves", "hosts", "frontend-dir", "frontends", "builds-for",
    "family-version", "tools",
};
inline constexpr std::string_view kSystemKernelAbiKeys[] = {
    "header", "version", "packed", "include", "arch-include", "package",
};
inline constexpr std::string_view kBuildKeys[] = { "cflags", "cxxflags", "asmflags", "ldflags" };
inline constexpr std::string_view kLinkKeys[] = {
    "driver", "flags", "start", "script", "inputs", "exe", "shared", "seal",
};
inline constexpr std::string_view kHostedKeys[] = { "targets", "toolchain", "layers" };

// The `[target.<selector>]` keys a project or config.toml uses to select and
// override a platform. `runner`, `runners`, `toolchain` and `sysroot` are the
// table's existing keys and keep their parsers.
inline constexpr std::string_view kOverrideKeys[] = {
    "platform", "priority", "layers", "tools", "carrier", "link",
};

// The carrier entry of `s` that serves `pair` (`<os>-<arch>`): the first whose
// `hosts` names it, else the first without `hosts`. Null when none does.
inline const Carrier* carrier_for(const Statement& s, std::string_view pair) {
    const Carrier* open = nullptr;
    for (auto const& c : s.carriers) {
        if (c.hosts.empty()) { if (!open) open = &c; continue; }
        if (std::ranges::find(c.hosts, pair) != c.hosts.end()) return &c;
    }
    return open;
}

// `"[<namespace>.]<name>@<version>"` -> the ref; the error names what is
// missing. `none` is not a ref; callers test for it first.
// THE STRING FORM OF A REFERENCE (SPEC-016 §8, SPEC-001 §5): `[<ns>.]<name>@<version>`,
// or `git+<url>[#tag=<t>|rev=<r>|branch=<b>]` -- no fragment is the remote's
// default branch. A path is read by the caller, which knows the directory.
inline std::expected<PackageRef, std::string> parse_ref_text(std::string_view text) {
    PackageRef r;
    if (text.starts_with("git+")) {
        auto rest = text.substr(4);
        const auto hash = rest.find('#');
        r.spec.git = std::string(rest.substr(0, hash));
        if (r.spec.git.empty())
            return std::unexpected(std::format("'{}' names no repository after `git+`", text));
        r.spec.gitRefKind = "branch";   // the default branch, resolved when it is fetched
        if (hash != std::string_view::npos) {
            const auto frag = rest.substr(hash + 1);
            const auto eq = frag.find('=');
            const auto kind = frag.substr(0, eq);
            if (eq == std::string_view::npos || eq + 1 == frag.size()
                || (kind != "tag" && kind != "rev" && kind != "branch"))
                return std::unexpected(std::format(
                    "'{}': after `#` write tag=<tag>, rev=<commit> or branch=<branch>", text));
            r.spec.gitRefKind = std::string(kind);
            r.spec.gitRev = std::string(frag.substr(eq + 1));
        }
        return r;
    }
    // A DIRECTORY (`path:<dir>`): the text a provider of a path platform names
    // its package by, read back where the selection filters providers by the
    // chosen platform. Read as a payload without its version before, the text
    // matched no platform, and the provider of every path platform was left
    // out: a row it defines took none of its keys (mcpp#1007, `linkage`).
    if (text.starts_with("path:")) {
        if (text.size() == 5) return std::unexpected(std::format("'{}' names no directory after `path:`", text));
        r.spec.path = std::string(text.substr(5));
        return r;
    }
    const auto at = text.rfind('@');
    // AN ECOSYSTEM PAYLOAD (`xim:linux-headers@6.18.64`): named by its index
    // and always with its version, the rule `companions` states.
    if (const auto colon = text.find(':'); colon != std::string_view::npos && colon < at) {
        if (colon == 0 || at == std::string_view::npos || at == colon + 1 || at + 1 == text.size())
            return std::unexpected(std::format(
                "'{}' names a payload without its version; write \"<index>:<name>@<version>\", "
                "for example \"xim:linux-headers@6.18.64\"", text));
        r.payload = std::string(text);
        return r;
    }
    if (at == std::string_view::npos || at == 0 || at + 1 == text.size())
        return std::unexpected(std::format(
            "'{}' is not a package reference; write \"<name>@<version>\", for example "
            "\"openkal-platform@0.17.1\", or a table such as {{ path = \"<dir>\" }}", text));
    r.name = std::string(text.substr(0, at));
    r.spec.version = std::string(text.substr(at + 1));
    const auto dot = r.name.find('.');
    if (dot == std::string::npos) {
        r.spec.namespace_ = std::string(mcpp::pm::kDefaultNamespace);
        r.spec.shortName = r.name;
        r.spec.namespaceOmitted = true;
    } else {
        r.spec.namespace_ = r.name.substr(0, dot);
        r.spec.shortName = r.name.substr(dot + 1);
    }
    return r;
}

// The name a reference is shown under: `openkal-platform@0.17.1`,
// `openkal-musl (path ../openkal-musl)`, `okrun (program)`.
inline std::string display(const PackageRef& r) {
    if (r.off) return "false";
    if (!r.payload.empty()) return r.payload;
    if (!r.program.empty()) return std::format("{} (program)", r.program);
    std::string n = r.spec.shortName.empty() ? r.name : r.spec.shortName;
    if (!r.spec.path.empty())
        return n.empty() ? std::format("path {}", r.spec.path)
                         : std::format("{} (path {})", n, r.spec.path);
    if (!r.spec.git.empty())
        return std::format("{}{}{} ({} {})", n, n.empty() ? "" : " ", r.spec.git,
                           r.spec.gitRefKind, r.spec.gitRev);
    return std::format("{}@{}", n, r.spec.version);
}

// What a comparison of root positions keys an override on: its selector and
// the places its entries were written. One declaration is one key, so two
// workspace members whose plans an override would tell apart do not share one.
inline std::string identity(const Override& o) {
    std::string s = o.selector;
    auto add = [&](const Origin& g) { s += std::format("|{}:{}:{}", g.file, g.line, g.key); };
    if (o.platformSet) {
        s += !o.platformBuiltin.empty() ? "|builtin:" + o.platformBuiltin
           : o.platformNone ? std::string("|none") : "|" + display(o.platform);
        add(o.platformOrigin);
    }
    auto const& f = o.fields;
    for (auto const& [k, n] : o.priority) s += std::format("|priority:{}={}", k, n);
    for (auto const& [k, e] : f.layers) add(e.origin);
    for (auto const& [k, e] : f.tools) add(e.origin);
    for (auto const& [k, w] : f.runners) add(w.origin);
    for (auto const& c : f.carriers) add(c.origin);
    if (f.descriptorKeys.set) add(f.descriptorKeys.origin);
    if (f.runner.set) add(f.runner.origin);
    for (auto const* t : { &f.link.driver, &f.link.start, &f.link.script, &f.link.exe, &f.link.shared })
        if (t->set) add(t->origin);
    if (f.link.flags.set) add(f.link.flags.origin);
    if (f.link.inputsSet) add(f.link.inputsOrigin);
    if (f.link.sealSet) add(f.link.sealOrigin);
    return s;
}

// The name `cfg(platform = "<name>")` matches: the package name with a
// trailing `-platform` removed, so `openkal-platform` is the platform
// `openkal`. A selector may also name the package in full.
inline std::string platform_name(std::string_view packageShortName) {
    constexpr std::string_view kSuffix = "-platform";
    if (packageShortName.size() > kSuffix.size() && packageShortName.ends_with(kSuffix))
        return std::string(packageShortName.substr(0, packageShortName.size() - kSuffix.size()));
    return std::string(packageShortName);
}

} // namespace mcpp::manifest::platform
