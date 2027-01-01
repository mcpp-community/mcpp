// mcpp.manifest:types — shared manifest data model.
//
// Everything both descriptor formats (mcpp.toml, xpkg .lua) synthesize
// into, plus format-agnostic helpers. No parsing lives here.

export module mcpp.manifest.types;

import std;
import mcpp.pm.dep_spec;     // M5.x pm/ subsystem refactor: DependencySpec lives here
import mcpp.pm.compat;       // Legacy dependency-key compatibility helpers
import mcpp.pm.index_spec;   // IndexSpec for [indices] section
import mcpp.manifest.flag_words;
import mcpp.targetside;
import mcpp.manifest.platform;  // SPEC-013: [platform], the platform keys of [target.<sel>], [host]
import mcpp.manifest.distribution;  // SPEC-014 §4.9: [distribution]

export namespace mcpp::manifest {


// PR-R1 transitional: the dependency data model has moved into
// `mcpp.pm.dep_spec`. The aliases below keep `mcpp::manifest::DependencySpec`
// and `mcpp::manifest::kDefaultNamespace` available as before so existing
// callers (`cli.cppm`, `fetcher.cppm`, ...) compile unchanged. A later
// refactor PR will migrate call sites to reference `mcpp::pm::` directly
// and these aliases can disappear.
using DependencySpec = mcpp::pm::DependencySpec;
using DefineValue = mcpp::pm::DefineValue;
inline constexpr auto kDefaultNamespace = mcpp::pm::kDefaultNamespace;
inline constexpr auto kCompatNamespace  = mcpp::pm::kCompatNamespace;

struct CppStandardConfig {
    std::string                 canonical = "c++23";
    std::string                 flag = "-std=c++23";
    int                         level = 23;
    bool                        gnuDialect = false;
    // standard = "c++fly": latest level + all experimental gates the
    // resolved toolchain supports (toolchain/cppfly.cppm owns the mapping).
    bool                        experimental = false;
};
// What a package says of itself to a person, each word where it is stated: in its manifest, in the library package made
// of it, in the descriptions for other build systems, and in its index entry.
struct PackageAbout {
    std::string description, license, repo;
    bool operator==(const PackageAbout&) const = default;
};

// What a package states of its place in a graph: `[package] provides`, `exclusive`, `requires`.
struct PackageStatements {
    std::vector<std::string> provides, exclusive, requires_;
};

struct Package {
    std::string                 name;
    std::string                 namespace_;    // xpkg V1 namespace field (0.0.6+); empty = infer from name
    std::string                 version;
    // The packaging revision of the payload this description was read with, 0 for one as first packaged and for no
    // payload. With the version it names what the payload's files are: a newer revision replaces them under the same
    // path (mcpp#1140). Set where the payload is located, never read from a manifest's text.
    int                         payloadRevision = 0;
    std::string                 standard   = "c++23";   // C++ standard (M5.0: moved from [language])
    // DID THE AUTHOR WRITE `standard`, or is this the default?
    //
    // The two are the same bytes in `standard` and they need opposite
    // treatment. `[workspace.package] standard` means "use the workspace value
    // where the member did not say", which is unanswerable without this bit:
    // inheriting over a member that deliberately pinned c++23 and inheriting
    // into one that said nothing are the same operation otherwise.
    //
    // The cpp20 design doc's §9-Q3 recorded this as the precondition for a
    // dependency floor check and declined to add it while nothing consumed it.
    // Workspace inheritance is that consumer, and the floor check is now its
    // second one.
    //
    // MUST BE SET BY BOTH PARSE PATHS. `toml.cppm` reads an author's
    // `mcpp.toml`; `xpkg.cppm` synthesises a manifest from an index descriptor
    // and writes `"c++23"` unconditionally before reading `language`. Setting it
    // in one place only would be the same decision derived twice, which is what
    // §9-Q3 warned about.
    //
    // NOTE FOR THE FLOOR CHECK: an index descriptor declaring `language` sets
    // this too, and measured over the local registry every descriptor with an
    // mcpp segment does (782 of 782, 756 of them C libraries carrying a
    // boilerplate "c++23"). Declaredness alone therefore does NOT mean "the
    // author asked for it" outside author-owned manifests — see the scope gate
    // in prepare.cppm.
    bool                        standardDeclared = false;
    // What the `standard` key states: the level of this package's own units, those that neither
    // provide nor import a module (SPEC-004 §20). `standard` above and `Manifest::cppStandard` are
    // the level of its module units when it is the root, which is c++20 or later: a statement below
    // that leaves them at the default. An empty canonical: the package states none. The spelling
    // that came before the key, `[language] standard` and a descriptor's `language`, does not fill
    // it: descriptor generators wrote that one for every package.
    CppStandardConfig           ownStandard{ .canonical = {} };
    // The root of a workspace plan (workspace design 2026-09-29 §15): a
    // manifest the engine synthesises, never parsed, that holds the values
    // one plan shares and depends on the selected members. It has no sources,
    // targets, hooks or build program of its own.
    bool                        virtualRoot = false;
    std::string                 description;
    std::string                 license;
    // `license_files` (design 2026-11-16 §4.3): the package's license and
    // notice files, globs relative to its root, staged by every pack under
    // `share/licenses/<package>/`. Unset: `default_license_files()`.
    std::optional<std::vector<std::string>> licenseFiles;
    // `agent_skill_doc` (design 2026-12-06 §4.6.1): the file `mcpp info <package>
    // --agent-skill-doc` prints, relative to the package's root, and how many of its lines.
    // Unset: the root's `README.md`, its first 100 lines -- a README is not written for an agent,
    // and its first lines are where its usage is. A stated file is written for one, so it is
    // printed whole unless `lines` states a number.
    std::string                 agentSkillDoc;
    std::optional<std::size_t>  agentSkillDocLines;
    std::vector<std::string>    authors;
    std::string                 repo;
    PackageAbout about() const { return {description, license, repo}; }
    // `mcpp = ">=V"`: the oldest mcpp release this package supports, stored as
    // the version after `>=`. Empty when the package states none. A floor, not
    // a pin: the pin a project installs is `.xlings.json`'s. The parser accepts
    // only the `>=` form, because a bare version means "exactly" everywhere
    // else in mcpp.
    std::string                 mcppFloor;
    std::vector<std::string>    platforms;     // declared supported platforms (CI matrix hint)
    // Accelerator backends this package supports, declared in the same spirit
    // as `platforms`: a statement of intent and a CI-matrix hint, not a gate.
    //
    // The pair is deliberate and the two must not be confused. `accelerators`
    // is what a SOURCE package says it can be built for; `accel` on a built
    // artifact is what that binary actually carries. A declaration is written
    // by hand and can be aspirational; the artifact field is measured from the
    // build and is what a consumer is refused against.
    std::vector<std::string>    accelerators;
    // Resolution source carried into machine-readable runtime provenance.
    // Version dependencies use `index+<name>@<snapshot>`; path/git packages
    // use their corresponding immutable-or-local source spelling.  Parsing a
    // standalone manifest leaves this empty; prepare_build fills it once the
    // resolver knows which index/source actually answered.
    std::string                 sourceProvenance;
};

struct Language {
    std::string                 standard   = "c++23";
    bool                        modules    = true;
    bool                        importStd = true;
};

// Author-asserted scan result for one source glob (scan_overrides).
// Files matched by the glob bypass the M1 text scan entirely; the declared
// (provides, imports) enter the module graph directly. Sound because the
// declaration is verified against the compiler's own P1689 (.ddi) output
// at build time — assertion + verification instead of computation.
// Design: .agents/docs/2026-07-08-scanner-backend-abstraction-design.md §3-pre.
struct ScanOverride {
    std::vector<std::string> provides;   // module logical names the file exports
    std::vector<std::string> imports;    // module logical names the file imports
    // An action's generated unit: the authored source it is a transformed
    // copy of (mcpp#1004); empty otherwise.
    std::string              origin;
};

struct Modules {
    std::vector<std::string>    sources;        // glob patterns
    std::vector<std::string>    exports_;       // declared module names (optional)
    bool                        strict = false;
    // glob → declared scan result; every glob must match ≥1 source file.
    std::map<std::string, ScanOverride> scanOverrides;
    // The translation units a source action of this package generates, by
    // absolute path, with what the action declares they provide and import
    // (D6). They enter the scan as declared, never read: the action is the
    // only writer of its output, and before the build it may not exist.
    std::map<std::string, ScanOverride> declaredUnits;
};

// The accepted values of `windows_subsystem` (`subsystem = true`) and
// `windows_entry` (#618), stated once and read by the manifest parser and by the
// build-program directive that sets the same fields, so the two cannot accept
// different sets. Returns an empty string when `value` is accepted, and
// otherwise the accepted values, quoted and comma-separated, for the refusal.
inline std::string windows_choice_problem(bool subsystem, std::string_view value) {
    static constexpr std::string_view kSubsystems[] = {"console", "windows"};
    static constexpr std::string_view kEntries[] = {"main", "wmain", "WinMain", "wWinMain"};
    std::string list;
    bool accepted = false;
    auto consider = [&](std::string_view choice) {
        if (choice == value) accepted = true;
        list += (list.empty() ? "" : ", ") + std::format("\"{}\"", choice);
    };
    if (subsystem) { for (auto choice : kSubsystems) consider(choice); }
    else           { for (auto choice : kEntries)    consider(choice); }
    return accepted ? std::string{} : list;
}

// `main = { from = "<dependency>/<entry>" }` and `start = "<symbol>"` (design
// 2026-10-26 §24.3), checked once for `[targets.<n>]`, its rows and `[test]`.
// Each returns an empty string when the value is accepted, and otherwise the
// reason, which the caller prefixes with the statement.
inline std::string main_from_problem(std::string_view value) {
    const auto slash = value.rfind('/');
    if (slash == std::string_view::npos || slash == 0 || slash + 1 == value.size())
        return std::format("`from = \"{}\"` names an entry as \"<dependency>/<entry>\": "
                           "a key of this manifest's dependency tables (or this package's "
                           "own name), a slash, and the name of a `kind = \"entry\"` target "
                           "of that package", value);
    return {};
}
inline std::string start_symbol_problem(std::string_view value) {
    auto symbolChar = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
            || c == '_' || c == '.' || c == '$';
    };
    if (value.empty() || (value[0] >= '0' && value[0] <= '9')
        || !std::ranges::all_of(value, symbolChar))
        return std::format("`start = \"{}\"` is not a symbol name: letters, digits, `_`, "
                           "`.` and `$`, not beginning with a digit", value);
    return {};
}

// The accepted values of `windows_code_page` (#693), which are the vocabulary of
// the `activeCodePage` element of a Windows application manifest. `utf-8` embeds
// a manifest that makes the process ANSI code page UTF-8 on Windows 10 1903 and
// later, so the narrow C and Win32 APIs take and return UTF-8; `legacy` embeds
// none. Returns an empty string when `value` is accepted, and otherwise the
// accepted values, quoted and comma-separated, for the refusal.
inline std::string windows_code_page_problem(std::string_view value) {
    if (value == "utf-8" || value == "legacy") return {};
    return "\"utf-8\", \"legacy\"";
}

// The path `agent_skill_doc` states (design 2026-12-06 §4.6.1), in a manifest
// and in an inline descriptor alike: relative to the package's root and inside
// it. Returns an empty string when it is, and otherwise why not.
inline std::string agent_skill_doc_problem(std::string_view path) {
    if (path.empty()) return "the path is empty";
    const std::filesystem::path p(path);
    if (p.is_absolute() || p.has_root_name() || path.starts_with('/') || path.starts_with('\\'))
        return std::format("'{}' is absolute; write it relative to the package's root", path);
    for (auto const& part : p)
        if (part == "..") return std::format("'{}' leaves the package; the file is inside the package", path);
    return {};
}

struct Target {
    std::string                 name;
    // Where `[targets.<name>]` was written; 0 when the target was inferred.
    int                         line = 0;
    // `Application` (#622 A3, `kind = "app"`) is "the thing a user launches",
    // and its link form is a property of the ROW, not of this enum: on every
    // row but Android it links exactly as `Binary` does; on `*-linux-android`
    // it links as `SharedLibrary` does, because that is the only form an
    // Android application has. See `toolchain::triple::application_form`,
    // which is the one function that answers this — the manifest carries no
    // predicate for it.
    // `Entry` (`kind = "entry"`, design 2026-10-26 §24): a translation unit
    // that is only ever the beginning of ANOTHER program -- a dependency's,
    // selected with `main = { from = "<package>/<entry>" }`. It is in no
    // product of its own package: its `main` is excluded from every image the
    // way every other target's entry is, and linked only into a program that
    // selects it.
    enum Kind { Library, Binary, SharedLibrary, TestBinary, Application, Entry } kind;
    // The translation unit the program's code begins in (§24.3): the file
    // that defines `main` under a C runtime, or the symbol `start` names in an
    // image with none. Empty when `mainFrom` supplies it.
    std::string                 main;           // for binary / test / app / entry
    // `main = { from = "<dependency>/<entry>" }`: the beginning is the
    // `kind = "entry"` target `<entry>` of `<dependency>` (a key of this
    // manifest's dependency tables, or this package's own name), compiled in
    // that package's context and linked into this program.
    std::string                 mainFrom;
    // `main = false` (mcpp#981, SPEC-004 §14 item 6): the image has no program
    // start. Its starter enters it only through the names it exports: the
    // Java process an Android application's library is loaded into, the page
    // that calls a Web module's exported functions. Admitted on a row where
    // the program's form has no start (a shared object) or where the row's data
    // states how a program without one is linked (`link-without-main`); `main`
    // and `mainFrom` are empty when it is set.
    bool                        mainNone = false;
    // `start = "<symbol>"` (§24.4 item 7): the symbol the image is entered at
    // (ELF `e_entry`), stated only for an image with no C runtime -- a
    // freestanding target. Empty = the linker script's `ENTRY()` or the
    // linker's default. `startDeclaredBy` is the statement, for the refusal
    // that names two statements which disagree.
    std::string                 start;
    std::string                 startDeclaredBy;
    // Where `main` was stated, for diagnostics: `[targets.app] main`, or a
    // row's header.
    std::string                 mainDeclaredBy;
    // Of a test program of several files (`[test] programs = "directory"`):
    // its translation units besides `main`, relative to the package root.
    std::vector<std::string>    testSources;
    // The files this target names as `main` on OTHER rows (and the one a
    // matching row replaced). Each is a beginning, never an ordinary source
    // of an image, whichever row is built (design 2026-10-26 §24.3).
    std::vector<std::string>    otherMains;
    // Of an entry target: the `required_features` that are not active in
    // this build, set by the feature pass. An entry is not removed for them
    // as an artifact target is: a program that selects it is refused, naming
    // the features (design 2026-10-26 §24.4 item 3).
    std::vector<std::string>    inactiveFeatures;
    // Of an entry target: `test-protocol = 1`, the version of the mtest test
    // protocol a test program that begins here implements (mtest
    // spec/protocol.md P2.3, docs/08); 0 when the entry states none.
    int                         testProtocol = 0;
    // Of an entry target: `test-main = true`, the beginning of a test program
    // of a package that depends on this one and whose file defines no `main`
    // (docs/08), without `[test] main`.
    bool                        testMain = false;
    // Of an entry target: `test-guide = "<file>"`, the package's guide to
    // writing its tests, relative to the package root (`mcpp test --guide`).
    std::string                 testGuide;
    // Of an entry target: `test-capabilities = [...]`, the optional
    // capabilities of the mcpp test spec its framework implements
    // (docs/specs/test.md, B6), and `test-session = [...]`, the command of the
    // framework's session (O9); both empty when the entry states none.
    std::vector<std::string>    testCapabilities;
    std::vector<std::string>    testSession;

    // Whether this target is a PROGRAM -- something `mcpp run` can be asked
    // for and `mcpp pack` treats as the application pipeline's subject --
    // as opposed to a library. True for `Binary` and `Application`.
    //
    // Every call site that used to ask `kind == Binary` to mean "is this the
    // program" now asks this instead; a site that means "is this literally an
    // executable link" (a PE subsystem, a host build tool that must be exec'd
    // directly) keeps comparing against `Binary` and, where an `app` can
    // stand in for it, adds `Application` guarded by the row's actual form.
    bool is_program() const { return kind == Binary || kind == Application; }
    // Of a shared library: the word of its file's name (`lib<word>.so`) and of
    // the `-l` that finds it. Empty: `name`. Set where the package is linked by
    // others, whose rule the word is (`mcpp.build.plan`, `library_word`); no
    // manifest states it.
    std::string                 libraryWord;
    const std::string& library_word() const { return libraryWord.empty() ? name : libraryWord; }
    std::string                 soname;         // ABI name for shared libraries, e.g. libfoo.so.1
    // PE / MSVC ABI only: discover exports when the objects do not declare
    // any. False leaves export control entirely to the native linker inputs.
    // Whether the manifest states it is kept beside the value, because an
    // omitted key yields to cl.exe's `/GL` and a stated one does not
    // (2026.10.5.2). Two members, for the reason `Profile` records.
    bool                        windowsAutoExport = true;
    bool                        windowsAutoExportDeclared = false;
    bool windows_auto_export() const { return windowsAutoExport; }
    // WHICH SYMBOLS THIS ARTIFACT PUBLISHES. Empty = every symbol, which is
    // what both platforms do today (ELF default visibility; PE gets an
    // auto-generated .def listing everything, mcpp.build.coff_exports).
    //
    // ONE NEUTRAL STATEMENT, THREE RENDERINGS -- the shape `[runtime]` already
    // established, and the reason this is a manifest key rather than three
    // platform-specific flag lists. ELF gets a version script, Mach-O an
    // `-exported_symbols_list`, PE a `.def` that REPLACES the all-exports one.
    //
    // The entries are symbol patterns, one per line in the named file or one
    // per element inline. `*` is the only wildcard, because it is the only one
    // all three renderings share.
    std::vector<std::string>    exportPatterns;
    // Where they came from, for diagnostics and for the re-read that a changed
    // file must trigger. Empty when `exports` was written inline.
    std::string                 exportsFile;
    // Per-target compile flags. SCOPE: applied ONLY to this target's exclusive
    // entry source (its `main`) — never to shared module/impl objects, which are
    // compiled once and linked into every target (the build's compile-once model;
    // see src/build/plan.cppm). `defines` are sugar desugared to `-D<x>` at plan
    // time and applied to both the C and C++ entry compile. Use these for flags
    // that are private to a binary's own entry (e.g. `-DBUILD_SERVER=1`,
    // `-Wno-deprecated`); for divergence that must reach shared code, use a
    // workspace member or a [features] knob instead.
    std::vector<std::string>    cflags;
    std::vector<std::string>    cxxflags;
    std::vector<std::string>    defines;
    // `[targets.<name>.build]` (mcpp#911 G9): flags and defines of every
    // translation unit of this package the artifact links -- its entry and the
    // shared implementation sources -- compiled as the artifact's own variant
    // where they differ from the package's. A module interface stays one per
    // package and is not varied.
    std::vector<std::string>    buildCflags;
    std::vector<std::string>    buildCxxflags;
    std::vector<std::string>    buildDefines;
    bool has_build_variant() const {
        return !buildCflags.empty() || !buildCxxflags.empty() || !buildDefines.empty();
    }
    // Build gate: this target is emitted ONLY when every listed feature is
    // active in the current build (otherwise it is silently skipped). Gate
    // only — it does not activate features (use --features / [features].default).
    std::vector<std::string>    requiredFeatures;
    // `windows_subsystem` and `windows_entry` (#618): a PE executable's
    // subsystem ("console" | "windows") and the entry FUNCTION it defines
    // ("main" | "wmain" | "WinMain" | "wWinMain"). Empty = the linker's default.
    // Rendered per ABI onto this target's own link unit and nowhere else, and
    // inert on every object format that is not PE.
    std::string                 windowsSubsystem;
    std::string                 windowsEntry;
    // `windows_code_page` (#693): "utf-8" embeds an application manifest that
    // makes this PE executable's process ANSI code page UTF-8; "legacy" embeds
    // none. Empty = the default of the build role: `legacy` for an ordinary
    // target, `utf-8` for a target built as a host tool (the tool receives
    // mcpp's UTF-8 paths on its command line). Inert on every object format
    // that is not PE.
    std::string                 windowsCodePage;
    // `windows_long_paths` (design 2026-10-16 §11): true embeds
    // `longPathAware` in this PE executable's application manifest, so the
    // process may use paths past MAX_PATH where the system allows it
    // (LongPathsEnabled); false embeds none. Unset = the default of the build
    // role: true for a target built as a host tool, nothing for an ordinary
    // one (whether a program handles long paths is its author's statement).
    // Inert on every object format that is not PE.
    std::optional<bool>         windowsLongPaths;
    // Where `kind` was stated, as the manifest line that states it:
    // `[targets.fw] kind = "shared"`, or, when a row states it,
    // `[target.'cfg(env = "android")'.targets.fw] kind = "shared"`. Read by
    // the link-form resolution, whose refusal names the statement that
    // constrains a package instead of saying that a form "is not available".
    std::string                 kindDeclaredBy;
    bool                        kindFromRow = false;
    // `linkage = "static" | "shared"` (#642 E1): the form a library target
    // takes when the consumer says nothing, stated by `[targets.<n>]` or by a
    // row. A DEFAULT, not a constraint: `kind = "shared"` removes the static
    // form from what a consumer may choose, while this only answers the
    // question the consumer's own `linkage` answers when the consumer does
    // not. Empty when not stated. The statement is kept for the information
    // line that names it when a consumer overrides the default.
    //
    // OF A PROGRAM, `static` is a statement about its own link and not a
    // default: the program holds its C library, whatever the rest of the build
    // links (`LinkUnit::holdsCLibrary`).
    std::string                 linkageDefault;
    std::string                 linkageDeclaredBy;
};

// The first key of `t` that describes a program start, or an empty string
// (mcpp#981): the entry symbol, the PE entry function, and the flags scoped to
// the target's own entry translation unit (design 2026-10-26 §24.4 item 4).
// `main = false` refuses each, since with no program start it would apply to
// nothing.
inline std::string_view beginning_key_of(const Target& t) {
    if (!t.start.empty()) return "start";
    if (!t.windowsEntry.empty()) return "windows_entry";
    if (!t.cflags.empty()) return "cflags";
    if (!t.cxxflags.empty()) return "cxxflags";
    if (!t.defines.empty()) return "defines";
    return {};
}

// One `[target.<sel>.targets.<name>]` statement: the form a row gives a
// library target, and the manifest line that gives it, which the link-form
// resolution names when it has to refuse a request against it. A row states
// either `kind` (a constraint) or `linkage` (a default); `linkage` is empty
// when the row states `kind`. Of a program a row states `linkage` and its
// beginning, either or both.
struct RowTargetKind {
    Target::Kind kind = Target::Library;
    std::string  linkage;
    std::string  statement;
    // Whether the row states the library's form (`kind` or `linkage`) at all.
    // A row may instead, or also, state a program's or an entry's beginning
    // (design 2026-10-26 §24.3): `main` (a file or `{ from }`) and `start`.
    bool         statesForm = false;
    std::optional<std::string> main;
    std::optional<std::string> mainFrom;
    // `main = false` on this row: the image has no program start (mcpp#981).
    bool         mainNone = false;
    std::optional<std::string> start;
    std::string  beginningStatement;   // the row's header, for diagnostics

    bool statesBeginning() const { return main || mainFrom || mainNone || start; }
};

// Why a `linkage` statement cannot stand, or an empty string when it can.
// `statementHead` is the table that states it (`[targets.fw]`). One wording for
// `[targets.<n>]` and its row form, which both parse the key.
//
// The key has one meaning for each side of a link. Of a library it is the form
// a consumer gets when it states none. Of a program it is what its own link
// does with the C library: `static` puts it into the program, which then needs
// nothing of the system to start; without the key the program links as the
// build does.
inline std::string linkage_problem(std::string_view statementHead,
                                   std::string_view value,
                                   Target::Kind kind) {
    if (kind == Target::Binary || kind == Target::Application) {
        if (value == "static") return {};
        return std::format(
            "{} linkage = \"{}\": a program states `static`, by which its own link holds "
            "the C library; without the key it links as the build does", statementHead, value);
    }
    if (value != "static" && value != "shared")
        return std::format(
            "{} linkage = \"{}\": the default form of a library is `static` or "
            "`shared`", statementHead, value);
    if (kind == Target::SharedLibrary)
        return std::format(
            "{} states both `kind = \"shared\"` and `linkage = \"{}\"`. "
            "`kind = \"shared\"` constrains the package to the shared form and "
            "leaves no default to state; write `kind = \"lib\"` with "
            "`linkage = \"shared\"` to make the shared form a default that a "
            "consumer's `linkage` may override", statementHead, value);
    if (kind != Target::Library)
        return std::format(
            "{} linkage = \"{}\": an entry is a translation unit of the programs that "
            "begin with it, and `linkage` applies to a library or a program",
            statementHead, value);
    return {};
}

// `DependencySpec` and `kDefaultNamespace` have moved to mcpp.pm.dep_spec.
// Aliases at the top of this file keep `mcpp::manifest::DependencySpec`
// resolvable for unchanged call sites.

// `[toolchain]` section per docs/20-toolchains.md
//   linux   = "gcc@15.1.0"
//   macos   = "llvm@20"
//   windows = "msvc@system"
//   default = "gcc@15.1.0"   (used when current platform isn't listed)
// A toolchain the project names by PATH, or leaves to its build program
// (`[toolchain] <key> = { ... }`, mcpp#755). The managed spelling is a string;
// this is the table form, kept beside the string map so every reader of a spec
// still reads one string: the table is recorded there as `path:<dir>` or
// `configure:build.mcpp`, and this record carries the rest.
//
// THE SAME FIELDS A BUILD PROGRAM STATES in its toolchain phase
// (`mcpp:toolchain=<key>=<value>`), so the two entry points share one
// description and the engine reads it in one place.
struct LocalToolchain {
    std::string path;       // the toolchain's root: `<path>/bin/<driver>`
    std::string prefix;     // a driver and tool prefix (`aarch64-none-linux-gnu-`)
    std::string sysroot;    // `--sysroot` for the compiler and the linker
    std::string family;     // "gcc" | "llvm"; empty = decided by the drivers present
    std::string launcher;   // a compile-command prefix (`ccache`)
    std::vector<std::pair<std::string, std::string>> tools;   // role -> program
    bool        configure = false;   // `configure = "build.mcpp"`
    int         line = 0;            // where the table was written, 0 = unknown
};

struct Toolchain {
    std::map<std::string, std::string> byPlatform;   // platform -> "pkg@ver"
    // The table form of an entry, by the same key (mcpp#755).
    std::map<std::string, LocalToolchain> localByPlatform;
    // `[toolchain] bootstrap`: the toolchain that compiles and runs build
    // programs when it should differ from the one that builds the project.
    std::string bootstrap;
    int         bootstrapLine = 0;
    // Where each string entry was written, for the source a build reports.
    std::map<std::string, int> lineByPlatform;
    // The manifest that wrote an entry, by the same key, when it is not the
    // manifest that holds this table: an entry a member took from its
    // workspace (`[workspace.toolchain]`, or the root position) names the
    // workspace root's mcpp.toml.
    std::map<std::string, std::filesystem::path> fileByPlatform;
    // A managed toolchain's companions stated beside it (`default = { package =
    // "gcc@16.2.0", companions = { binutils = "xim:binutils@2.47" } }`), by the
    // same key. Empty: the versions its payload declares. A vector of a named
    // struct rather than a nested map, for the GCC 16 hazard recorded at
    // `workspaceByPlatform` (the nested map truncated this module's BMI again).
    struct Companion {
        std::string name;      // `binutils`
        std::string package;   // `xim:binutils@2.47`
    };
    std::map<std::string, std::vector<Companion>> companionsByPlatform;

    const std::vector<Companion>* companions_for(std::string_view platform) const {
        std::string key(platform);
        if (!byPlatform.contains(key)) key = "default";
        auto it = companionsByPlatform.find(key);
        return it == companionsByPlatform.end() ? nullptr : &it->second;
    }

    // The table behind the entry `for_platform` answers with, by the same key.
    const LocalToolchain* local_for(std::string_view platform) const {
        std::string key(platform);
        if (!byPlatform.contains(key)) key = "default";
        auto it = localByPlatform.find(key);
        return it == localByPlatform.end() ? nullptr : &it->second;
    }
    int line_for(std::string_view platform) const {
        std::string key(platform);
        if (!byPlatform.contains(key)) key = "default";
        if (auto it = localByPlatform.find(key); it != localByPlatform.end())
            return it->second.line;
        if (auto it = lineByPlatform.find(key); it != lineByPlatform.end())
            return it->second;
        return 0;
    }

    // Returns the toolchain spec for a platform, falling back to "default".
    std::optional<std::string> for_platform(std::string_view platform) const {
        if (auto it = byPlatform.find(std::string(platform)); it != byPlatform.end()) {
            return it->second;
        }
        if (auto it = byPlatform.find("default"); it != byPlatform.end()) {
            return it->second;
        }
        return std::nullopt;
    }
};

// `[build] flags = [{ glob = "...", ... }]` — per-glob compile flags (G4).
// A VECTOR, not a map: declaration order is application order (a later
// entry's flags land later on the command line, so GNU "last flag wins"
// gives it precedence over an earlier, broader glob). Private build flags —
// they never enter usage requirements / never propagate to consumers.
struct GlobFlags {
    std::string              glob;      // matched against package-root-relative paths
    std::vector<std::string> cflags;    // C units (.c/.m)
    std::vector<std::string> cxxflags;  // C++ units (.cpp/.cc/.cxx/.cppm)
    std::vector<std::string> asmflags;  // assembly units (.S/.s via cc, .asm via nasm)
    std::vector<std::string> defines;   // desugars to -D on every matched unit kind
    // #253: non-empty when this entry came from `features.<name>.flags` and was
    // folded in at feature activation (prepare_build). Diagnostic context only
    // (names the owning feature in the zero-hit warning); deliberately NOT part
    // of the fingerprint — the active feature set is already fingerprinted via
    // the -DMCPP_FEATURE_* cflags.
    std::string              featureOrigin;
    // Set on the entry `embed' gives an embedded dependency's files (design
    // 2026-11-02 §14.1), and on one a build program states for one file
    // (`mcpp:source-cxxflag=`). The entry is the engine's, not the author's, so a plan
    // that compiles none of those files (the package's build program) has no
    // typo to report. Not part of the fingerprint: the flags are.
    bool                     embedded = false;
};

// The additive build inputs — the ONLY things any conditional axis may
// contribute (#258).
//
// mcpp has two conditional axes: `[target.'cfg(...)']` (platform) and
// `[features.<name>]`. Each used to hand-pick which build fields it could
// carry, and they picked DIFFERENT subsets — cfg took cflags/cxxflags/
// ldflags/sources, features took sources/defines/flags. "Which build inputs
// may be contributed conditionally" was being decided twice, differently,
// which is exactly the architectural debt the batch ledger warns about.
//
// Membership here is the answer, and it is a type rather than a hand-kept
// list, so it cannot drift from the struct it describes. Two properties
// qualify a field:
//
//   1. APPENDING is its merge semantics. Scalars (linkage, cStandard, the
//      profile knobs) would need last-wins override semantics — a different
//      operation, and a separate design.
//   2. It is consumed AFTER the conditional merge point. `target` and
//      `linkage` are consumed BEFORE it — indeed `target` SELECTS the triple
//      the cfg predicate is evaluated against, so conditioning it is
//      circular by construction.
//
// Two deliberate non-members worth naming, because their exclusion is about
// category rather than mechanics:
//   • generatedFiles is a side-effecting materialization ACTION, not an
//     input (and root/dep materialize on opposite sides of the merge — see
//     the design doc; that ordering bug is tracked separately).
//   • featureDefines are INTERFACE contributions that propagate along Public
//     edges, not private build inputs. Per-glob `defines` (GlobFlags::defines
//     below) are private and per-TU, so those DO belong here.
struct BuildInputs {
    std::vector<std::string>           sources;        // glob patterns
    std::vector<std::string>           cflags;
    std::vector<std::string>           cxxflags;
    std::vector<std::string>           ldflags;
    // #296: package-level preprocessor macros. Unlike per-target `defines`
    // (which only reach the binary's own entry TU), these reach EVERY TU in
    // the package — module interface units included — so they participate in
    // the P1689 module scan, which is what makes a macro-guarded `import`
    // resolvable. Desugared to `-D<x>` on both the C and C++ channels
    // (fold_build_defines_into_flags in prepare.cppm) after the conditional
    // merge and before the manifest is snapshotted into packages[] /
    // fingerprinted. A member HERE rather than on BuildConfig so the cfg axis
    // can carry it: `[target.'cfg(windows)'.build] defines = [...]` must work,
    // and membership of this type is what guarantees it (see above).
    std::vector<std::string>           defines;
    std::vector<GlobFlags>             globFlags;      // flags = [...] (ordered)
    std::vector<std::filesystem::path> includeDirs;    // relative to package root
    // #249: emitted as -idirafter (searched after the toolchain's system dirs)
    std::vector<std::filesystem::path> includeDirsAfter;
    // WHICH OF `includeDirs` A CONSUMER MUST NOT RECEIVE.
    //
    // `publicUsage` has always taken `privateBuild`'s include directories
    // ENTIRE, so a package is built from exactly the set it publishes. For
    // almost every package those are the same set. For one that vendors a
    // library with an internal header overlay they are not, and the difference
    // reaches every consumer.
    //
    // `mcpplibs/openkal-musl` states the case in its own source
    // (`port/include/features.h`), having found it three times:
    //
    //   ⓘ THIS IS THE SECOND-BEST REMEDY. The first would be for a package to
    //   distinguish the directories it is BUILT FROM from the directories it
    //   PUBLISHES. Measured 2026-08-22: mcpp cannot express it.
    //
    // musl's build reaches its own declarations through `src/include`, whose
    // headers define `hidden`, `weak` and `weak_alias` — names that mean
    // something only to musl's own sources. Publishing that directory hands
    // those macros to every consumer, and which consumer breaks on which name
    // was discovered one at a time: a C++ one on `restrict`, then on linkage;
    // a C one (compiler-rt) on `weak`, which it writes itself.
    //
    // A SUBSET OF `includeDirs`, NOT A SECOND LIST, AND THE REASON IS ORDER.
    // The relative order of the two kinds is load-bearing: moving musl's
    // internal directories after the public ones makes musl's OWN build find
    // the public `<features.h>` first and fail with `unknown type name hidden`
    // (measured, same file). Two arrays in TOML cannot express one order, so
    // `includeDirs` stays the single ordered list and this one says which of
    // its entries stop at the package boundary. An entry here that is not in
    // `includeDirs` withholds nothing, and is reported as such rather than
    // passing in silence.
    std::vector<std::filesystem::path> privateIncludeDirs;
    // What the `std` module source of a package that IS a standard library
    // needs on its command line.
    //
    // A MEMBER OF THIS TYPE AND NOT OF THE MANIFEST, for the same reason
    // `defines` is: membership here is what makes the cfg axis carry it. A
    // package supplying one C++ runtime over SEVERAL C libraries needs
    // different flags per C library — `-D_GNU_SOURCE` is right for musl and
    // glibc and wrong for picolibc — and while this lived beside the package's
    // identity there was no spelling for that difference.
    std::vector<std::string>           stdModuleFlags;
};

// The single additive merge. Every conditional axis folds through this, so
// "how does a contribution combine with the base" has one answer: append, in
// declaration order, which gives later entries GNU last-wins precedence.
inline void append(BuildInputs& dst, const BuildInputs& src) {
    dst.sources.insert(dst.sources.end(), src.sources.begin(), src.sources.end());
    dst.cflags.insert(dst.cflags.end(), src.cflags.begin(), src.cflags.end());
    dst.cxxflags.insert(dst.cxxflags.end(), src.cxxflags.begin(), src.cxxflags.end());
    dst.ldflags.insert(dst.ldflags.end(), src.ldflags.begin(), src.ldflags.end());
    dst.defines.insert(dst.defines.end(), src.defines.begin(), src.defines.end());
    dst.globFlags.insert(dst.globFlags.end(),
                         src.globFlags.begin(), src.globFlags.end());
    dst.includeDirs.insert(dst.includeDirs.end(),
                           src.includeDirs.begin(), src.includeDirs.end());
    dst.includeDirsAfter.insert(dst.includeDirsAfter.end(),
                                src.includeDirsAfter.begin(),
                                src.includeDirsAfter.end());
    dst.privateIncludeDirs.insert(dst.privateIncludeDirs.end(),
                                  src.privateIncludeDirs.begin(),
                                  src.privateIncludeDirs.end());
    dst.stdModuleFlags.insert(dst.stdModuleFlags.end(),
                              src.stdModuleFlags.begin(),
                              src.stdModuleFlags.end());
}

// Does this carry anything? The sibling of `append` above: that function is the
// one place a contribution is combined, and this is the one place it is weighed.
// Both enumerate every field, and they sit together so that a field added to
// BuildInputs is a field the reader meets twice.
//
// A FREE FUNCTION, NOT A MEMBER, AND THAT IS NOT STYLE. Adding an inline member
// to a struct exported from this module changes what importers materialise from
// its BMI, and `Profile`'s `std::optional<std::string>` member is already known
// to break under clang with the MSVC standard library — see the note on that
// member for the measurement. The first version of this was a member, and it
// failed exactly there: `test_modgraph.cpp` stopped compiling with
// `no matching constructor for _SMF_control<_Optional_construct_base<...>>`,
// reported against a struct the change never touched. `append` has been a free
// function since it was written; this one matches it.
inline bool is_empty(const BuildInputs& b) {
    return b.sources.empty() && b.cflags.empty() && b.cxxflags.empty()
        && b.ldflags.empty() && b.defines.empty() && b.globFlags.empty()
        && b.includeDirs.empty() && b.includeDirsAfter.empty()
        && b.privateIncludeDirs.empty() && b.stdModuleFlags.empty();
}

// A build-graph node declared by a build program (`mcpp:action=`).
//
// The architectural point (see
// .agents/docs/2026-08-30-build-mcpp-extensibility-architecture.md §3.1):
// build.mcpp answers "what does this build look like" — CONFIGURATION — and is
// a bad place to do WORK. Generating sources, linting, signing and packaging
// are work: they want to be incremental, parallel and attributable, which a
// once-per-prepare program can never be. So instead of DOING the work, the
// program DECLARES it, and it becomes an edge in the build graph.
//
// One primitive, four wirings. `role` is not four mechanisms — it is where
// the same edge's outputs attach:
//
//   Source   — outputs join the compile set (protoc, a transpiler)
//   Check    — outputs are a stamp; nothing consumes them (clang-tidy, a
//              format or ABI check). Runs alongside compilation by default,
//              because serialising every compile behind a linter is a cost
//              nobody accepts and "the build still fails" is just as true.
//   Object   — outputs join the LINK set (a resource compiler, objcopy
//              embedding a blob, a generated .def, a pre-built .o)
//   Artifact — inputs are link outputs (codesign, packaging, size budgets)
//
// `Object` completes the table (mcpp#365). The other three attach to the
// compile inputs, to nothing, and to the link OUTPUTS — leaving the link
// INPUTS, the one attachment point a build graph obviously has, inexpressible.
// The consequence was not theoretical: a Windows resource could only reach the
// linker by naming a pre-built `.res` in `[build].ldflags`, where it is a flat
// string in the link command rather than a file in the graph — so editing the
// icon produced "ninja: no work to do". A missing attachment point does not
// stop people; it makes them route around the graph.
//
// INV-D, the constraint that makes this expressible at all: the declaration
// must name its OUTPUT FILES, not merely promise some. mcpp fixes the source
// set, the fingerprint, compile_commands.json and the module topo order during
// prepare, and all of them need to know which files exist. Content may arrive
// later; names may not.
struct BuildAction {
    // `Prepare` (mcpp#702): construction whose file names are not known when
    // the build program runs -- installing a vcpkg manifest or a CMake
    // subproject into a prefix, unpacking an SDK. Its outputs are stamps (the
    // engine writes them exactly as for `Check`) and one declared directory,
    // `outputDir` below, which the command populates and which the build
    // reads BY DIRECTORY through `include_dir`/`link_search`/
    // `runtime_search_dir` rather than by naming files. A role of its own,
    // not `Check` with `blocking = true`: a role is read by engine decisions
    // (the ordering below, and any future one) that must not also catch every
    // verification action just because it blocks compilation.
    enum class Role { Source, Check, Object, Artifact, Prepare };

    std::string                        id;        // diagnostics + edge naming
    // Which package's `build.mcpp` declared this. Filled by the engine when
    // actions are collected into the plan, NOT by the build program — the
    // program does not know, and the engine already does.
    //
    // Load-bearing, not bookkeeping: the ordering edge an action needs is
    // scoped to the declaring package, because `include_dir` colours only that
    // package's own translation units. A build-wide ordering would express a
    // dependency that does not exist and put it on the critical path of a
    // build whose wall clock is dominated by one. Spelled the same way
    // `CompileUnit::packageName` is (`qualified_package_name`), because the
    // two are matched against each other.
    std::string                        packageName;
    Role                               role = Role::Source;
    // Set by the engine, never by the build program: this action's command or
    // inputs named `${mcpp.stage_dir}`.
    //
    // ITS ONE JOB IS THE IMPLICIT DEPENDENCY. An action that names the staged
    // tree gains an edge to that tree's manifest, so it is dirty when the
    // staged SET changes and not only when a link output does. The dependency
    // is implied by the use, so a member author cannot forget it.
    //
    // IT IS NOT HOW `mcpp pack --format <name>` DECIDES WHICH ACTION IS THE
    // DISTRIBUTABLE, and briefly was. Not every format consumes the closure: an
    // `.msi` built from ONE NAMED PROGRAM takes `${mcpp.target_file:<name>}`
    // and never looks at the tree -- which is the shape the guidance
    // recommends, after a bind path that resolved to nothing produced a valid,
    // empty, 52 KB installer. So the member that followed the guidance was the
    // member that check refused. The dispatch asks instead which artifact
    // actions the REQUEST INTRODUCED; see mcpp.pack.pipeline.
    bool                               consumesStageDir = false;
    // Set by the engine (design 2026-11-19 §8.2): the build-dir-relative
    // outputs of the link units whose object lists this action's command or
    // inputs name through `${mcpp.objects:<name>}` or
    // `${mcpp.objects_rsp:<name>}`. The backend writes each list and makes it,
    // and every object in it, an implicit input of the action.
    std::vector<std::string>           objectsOf;
    std::vector<std::string>           inputs;    // absolute or package-relative
    std::vector<std::string>           outputs;   // ditto; declared, see INV-D
    // Object only: which link units receive the outputs. Empty = every LINKED
    // IMAGE of the declaring package — binary, shared library AND test binary.
    // Test binaries are in the default set because they link the same library
    // code: leaving them out made `mcpp build` pass and `mcpp test` fail with
    // `undefined symbol` on the very symbol the action exists to provide. It is
    // also the only workable default, because test link units are DISCOVERED
    // from tests/*.cpp — their names are not in mcpp.toml, and a build.mcpp that
    // spells one stops building under plain `mcpp build`, where it does not
    // exist. (`[resources]` deliberately excludes them: an icon belongs to what
    // the project ships, not to a test runner.)
    //
    // Artifact infers its target from `${mcpp.target_file:NAME}` appearing in
    // its inputs; Object cannot, because it runs BEFORE the link and so has no
    // link output to name. Naming the targets is the only honest option, and
    // EVERY unknown name is an error — including one alongside a name that did
    // match, which is the shape a typo actually takes.
    std::vector<std::string>           targets;
    std::vector<std::string>           command;   // argv; NOT a shell string
    // Serialised module facts for a generated OUTPUT, when it is a module
    // interface. Same "declare instead of discover" trade `[modules].scan_overrides`
    // already makes — and the reason a generated `.cppm` does not need its
    // content to exist during prepare.
    std::vector<std::string>           provides;
    std::vector<std::string>           imports;
    // Check only: make compilation wait for this to pass. Off by default.
    bool                               blocking = false;
    bool                               progress = false; // optional runtime telemetry
    // Prepare only: the directory the command populates (mcpp#702). Absolute
    // once `prepare_actions` has run, exactly as `outputs`/`depfile` are.
    // Empty for every other role. The post-condition it carries -- the
    // directory must exist after the command succeeds, whether or not the
    // command created it -- is checked by the engine's stamp wrapper
    // (`__action-stamp`, src/cli.cppm), the same one `Check`'s stamp goes
    // through, not by anything in this struct.
    std::string                        outputDir;
    // A Make-style dependency file the action's COMMAND writes as a side
    // effect — ninja reads it once the command exits and folds it into its
    // own dependency log, the same `deps = gcc` mechanism a `cxx_object` edge
    // uses for a compiler's own `#include` graph (mcpp#235/#257).
    //
    // `inputs` cannot express what this covers, because it is FIXED AT
    // SUBMISSION — build.mcpp declares it before anything has been compiled.
    // A device-shader compiler discovers its own `#include` graph only by
    // parsing the shader (glslangValidator `--depfile`, glslc `-MD -MF`,
    // slangc `-depfile`, nvcc/clang `-MD -MF`), which is not knowable until
    // the action's command actually runs. Without this field a build stayed
    // green over a stale artifact: editing an included `.glsl`/`.cuh` changed
    // nothing the action had declared as an input, so nothing reran.
    //
    // Empty (the default) means the rule emits no depfile, and the action's
    // re-run set is exactly its declared `inputs` — unchanged from before this
    // field existed.
    //
    // MUST NOT also appear in `outputs`. `deps = gcc` makes ninja consume and
    // DELETE the depfile once it has read it (see the `rule mcpp_action_{i}`
    // emission in src/build/ninja_backend.cppm); a path that is simultaneously
    // a declared ninja OUTPUT of the same edge would be a file ninja expects
    // to still exist after a successful build and has itself just removed.
    std::string                        depfile;
    std::string                        description;
    // Environment variables set for the COMMAND, each `NAME=value`, in the
    // order declared (mcpp#708). Added to the environment the build already
    // passes on, never replacing it: `PATH`, `MCPP_OFFLINE` and the rest reach
    // the command as they reach every other edge (SPEC-007 R3.7). No name has
    // a meaning of its own here, `PATH` included.
    std::vector<std::string>           env;
    // The directory the command runs in (mcpp#708). Empty means the build
    // directory, which is where every action ran before this field. Absolute
    // once `prepare_actions` has run; a relative spelling names a directory
    // of the declaring package (SPEC-007 R2.2).
    std::string                        cwd;
    // The authored source the outputs are a transformed copy of (mcpp#1004),
    // one of `inputs`; Source role only. Empty: unstated, and nothing is
    // inferred from the inputs.
    std::string                        origin;
};

// `[resources]` — metadata and assets compiled INTO the produced artifact
// (mcpp#365).
//
// SCOPE. Today only PE targets consume this: `icon` becomes RT_GROUP_ICON and
// the version fields become an RT_VERSION resource. On ELF/Mach-O the whole
// section is INAPPLICABLE — not degraded, not skipped-with-a-warning: there is
// no consumer, the build is byte-identical, and nothing is said. That is why
// the section is spelled `[resources]` and not `[windows]`, and why it does not
// need (or accept) a `cfg(windows)` predicate: an icon is a cross-platform
// CONCEPT — only the file format and the embedding mechanism are per-OS — so a
// future macOS `.icns` / Linux `.desktop` consumer extends THIS section instead
// of splitting the axis three ways. It also could not live in the conditional
// channel: `[target.'cfg(...)'.build]` carries BuildInputs and nothing else.
//
// A DECLARED FILE THAT DOES NOT EXIST IS AN ERROR, deliberately, and this is a
// documented deviation from what #365 asked for. Every other declared input in
// mcpp behaves this way (`main = "..."` must match exactly one file,
// scan_overrides globs must match ≥1, a missing nasm is fatal), and "missing →
// silently skip" would institutionalise the very failure this feature exists to
// fix: a release binary shipping with no icon and no version metadata, with
// nothing in the build output saying so. Not wanting an icon is already
// expressible — delete the line.
struct ResourceVersionInfo {
    std::string company;            // default: [package].authors[0]
    std::string product;            // default: [package].name
    std::string description;        // default: [package].description
    std::string copyright;          // default: synthesised from authors/license
    std::string originalFilename;   // default: the produced file name
    std::string internalName;       // default: [package].name

    bool empty() const {
        return company.empty() && product.empty() && description.empty()
            && copyright.empty() && originalFilename.empty() && internalName.empty();
    }
};

struct Resources {
    std::filesystem::path              icon;         // e.g. "assets/app.ico"
    std::vector<std::filesystem::path> files;        // author-written .rc sources
    // Escape hatch for the .rc input scanner: a file name reached through a
    // macro (`1 ICON APP_ICON`) is invisible to it. mcpp names what it could not
    // resolve and points here — same "declare when discovery is not enough"
    // trade as [modules].scan_overrides.
    std::vector<std::filesystem::path> extraInputs;
    // Unset = the default rule: synthesise a version resource unless the author
    // supplied their own .rc (in which case they own the resource ID space).
    std::optional<bool>                versionInfo;
    ResourceVersionInfo                info;

    bool declared() const {
        return !icon.empty() || !files.empty() || versionInfo.has_value()
            || !info.empty() || !extraInputs.empty();
    }
    // The 3-row rule from the design doc, in one place.
    bool synthesize_version_info() const {
        if (versionInfo.has_value()) return *versionInfo;
        return files.empty();
    }
};

// `[build]` section — tunables for the build backend.
//
// M5.0: now also carries `sources` (moved from [modules]) and `include_dirs`
// (new). Defaults are injected by load() after parse if these are empty.
//
// Inherits the additive inputs rather than nesting them: `buildConfig.cflags`
// is read in ~150 places, and a BuildConfig genuinely IS a set of build
// inputs plus the selection axis and resolved policy scalars.
// One named way of reaching the artefact.
//
// `longLived` IS DECLARED, NOT DERIVED FROM THE NAME. Whether the process
// ends is the one thing the engine must act on and no argv can express:
// `openocd -c "program … exit"` terminates and `openocd -c "init"` does not,
// spelled alike up to the argument the package chose. Deriving it from a name
// would work only for names the engine knows — the coupling this removes.
//
//   false  runs to completion; the exit code is the verdict
//   true   no natural end; the operator ends it, and a non-zero status
//          afterwards is that rather than a failure
struct NamedRunner {
    std::vector<std::string> argv;
    bool                     longLived = false;
    // The rest of the runner's table (`mcpp::runner_spec`, protocol 19; R2):
    // the packages it is installed from, where it exists, how it reaches the
    // artifact, whether runs overlap, whether it is enabled, and the status by
    // which it says that it ran nothing.
    std::vector<std::string> requires_, hosts;
    std::string              host;
    bool                     exclusive = false;
    bool                     enabled   = true;
    int                      notRunExit = 0;
};

// THE C STANDARD OF A PACKAGE THAT DECLARES NONE (#695).
//
// It is the only C standard the file-level `$cflags` carries, and so it is a
// graph-wide constant rather than the root's value. A package's own
// `[build] c_standard` reaches that package's C units as a per-unit flag, and a
// consumer's value never reaches a dependency: C translation units produce no
// BMI, so nothing requires one standard across a graph, and a program that
// links C objects compiled under different standards is ordinary.
inline constexpr std::string_view kDefaultCStandard = "c11";

// The C standard a package's own C units compile at: its declared value, or
// `kDefaultCStandard`.
inline std::string effective_c_standard(std::string_view declared) {
    return declared.empty() ? std::string(kDefaultCStandard) : std::string(declared);
}

struct BuildConfig : BuildInputs {
    // The sources the package's build program wrote and named (`mcpp:generated=`), as they joined `sources`:
    // a library's interface root may be one of them (`resolve_lib_root_path`).
    std::vector<std::filesystem::path> generatedSources;
    // The module units of prebuilt libraries that the build program named (`mcpp:prebuilt-interface=`), as they
    // joined `sources`: each is compiled for its importers and not linked (SourceKind::PrebuiltInterface).
    std::vector<std::filesystem::path> prebuiltInterfaces;
    // `[build] compiler_runtime_dir`: the directory, relative to the package
    // root, that holds the compiler runtime a `compiler-runtime` supplier
    // provides (design 2026-11-10 E5). Empty: none stated.
    std::string compilerRuntimeDir;
    // THE LINK FLAGS OF THE GRAPH, NOT OF THE ROOT PACKAGE (2026.10.5.2).
    //
    // The profile's `ldflags` and the words `[target.<selector>.abi]` renders
    // for the link belong to every image the plan links. They are also in
    // `ldflags`, which the root's own images read; this copy is what an image
    // that is not the root's reads in their place, beside its own closure's
    // flags, so that the root package's private `[build] ldflags` stay with
    // the root (SPEC-004 §9.6).
    std::vector<std::string> graphLdflags;
    // How `mcpp run` / `mcpp test` execute an artifact this host cannot run,
    // as an argv template (the artifact path is appended, or substituted for
    // `{}`).
    //
    // On BuildConfig rather than only in `[target.<triple>].runner` because
    // the value is MACHINE-SPECIFIC: the emulator lives in a package payload
    // whose path carries a home and a version, so only a `build.mcpp` can
    // compute it — and a build program writes into BuildConfig. A
    // board-support package emitting `mcpp:runner=` is the intended producer;
    // the manifest key remains the consumer's override.
    //
    // EXACTLY ONE provider among the dependencies. Two board-support
    // packages both claiming to know how to run the artifact is a
    // configuration error, not something to merge: appending would produce an
    // argv that is neither one's, and it would fail at exec time with no
    // indication of which package contributed which token.
    // The platform's fields a build program stated (protocol 17; SPEC-013
    // §4.1): its link driver, link inputs, artifact names, seal steps and
    // runner host, at the build-program tier. Filled by `apply`; prepare
    // merges every program's into the build's platform statement.
    mcpp::manifest::platform::Statement programPlatform;
    std::vector<std::string>            runner;
    // NAMED WAYS OF REACHING THE ARTEFACT, AND THE ENGINE KNOWS NONE OF
    // THEIR NAMES.
    //
    // `runner` above is how the artefact is EXECUTED. Writing it to a device,
    // watching what it prints, starting a debug server, deploying it, serving
    // it — every one of those is the same shape: an argv the PACKAGE knows and
    // a tool performs, with the artefact appended or substituted for `{}`. The
    // only thing distinguishing them is a name.
    //
    // SO THE NAME IS DATA, NOT VOCABULARY. An earlier version of this gave
    // `flash`, `monitor` and `debug` their own members, enum values, TOML keys
    // and subcommands — four instances of one idea, where a fifth would have
    // touched nine places. Worse, it put EMBEDDED vocabulary into the engine:
    // a web package could not add `serve`, nor a cluster package `submit`,
    // without an engine release. A map has neither problem, and every domain
    // gets the same flow.
    std::map<std::string, NamedRunner> namedRunners;
    bool                                runExclusive = false;
    // The default runner's table besides its command (`runner_spec` with no
    // name); `argv` is unused, the command being `runner` above.
    NamedRunner                         runnerFields;

    // Was `sources` WRITTEN, as opposed to merely being empty?
    //
    // Presence is semantic here for the same reason it is on
    // `XlingsConfig::subosDeclared`: an absent key selects the default glob,
    // while an explicit `sources = []` selects "compile nothing". A container
    // alone cannot tell those apart, and until this flag existed it did not:
    // `sources = []` and deleting the line produced byte-identical build
    // graphs, so an author had NO spelling for "nothing".
    //
    // A binary distribution package needs that spelling. It ships prebuilt
    // artifacts and, in the header-only shape, no compilable source at all —
    // yet any file left under `src/` would be swept up by the default glob and
    // compiled into the consumer's build, where it can collide with the very
    // symbols the prebuilt library already defines.
    //
    // Deliberately on BuildConfig and not on BuildInputs: the conditional axis
    // (`[target.'cfg(...)'.build]`) only ever APPENDS sources, so "declared
    // empty" has no meaning there — it is the same as contributing nothing.
    bool sourcesDeclared = false;
    // `[build] jobs` — how many compiles to run at once. A decimal count,
    // "auto", or empty (the default) meaning "let the backend decide".
    //
    // Kept as TEXT rather than a number so that "auto" survives into the build
    // that actually runs: resolving it at parse time would freeze one machine's
    // core count into a value that then travels with the manifest.
    std::string jobs;
    // `[build] bmi_schedule` — when the BMI becomes visible to importers:
    // "auto" (default), "on", "off".
    //
    // "on" publishes each module's BMI as soon as it exists and moves code
    // generation onto a separate edge, so downstream units stop waiting for
    // work they do not need. The per-compiler strategy that implements it
    // (`detach-codegen` for gcc, `two-phase` for clang) is chosen by
    // mcpp.build.schedule::decide and reported by `mcpp build --verbose`.
    //
    // NAMED FOR WHAT IT SCHEDULES. It was `schedule`, which said only that
    // something was being scheduled — and disagreed with its own environment
    // override, `MCPP_BMI_SCHEDULE`. The two spellings now match.
    //
    // Text for the same reason `jobs` is: the meaning of "auto" depends on the
    // compiler doing the build, and resolving it at parse time would freeze one
    // machine's answer into a manifest that travels.
    std::string bmiSchedule;
    // `[build] batch_fetch` ("waves" | "each") and `[build] plan_locks`
    // ("selection" | "configuration"): two entries of the build optimizations
    // (SPEC-019, mcpp.buildopt.registry), each with its environment variable.
    std::string batchFetch;
    std::string planLocks;
    // `[build] lock_wait`: the longest a command waits for a lock another
    // process holds ("30s", "10m", "0" for not at all); empty: no bound
    // (SPEC-011 §2). `--lock-wait` and MCPP_LOCK_WAIT state it for one run.
    std::string lockWait;
    // `[build] reproducibility`: "strict", "default" or "relaxed", as written;
    // empty for not stated (mcpp.build.reproducibility).
    std::string reproducibility;
    // `[build] memory_threshold` -- the memory the system must have available
    // before a compiler starts ("2GiB", "512MiB", or bytes; design 2026-11-20
    // §5.5, mcpp#802). Below it the compiler waits for one already running to
    // end; none is ended. Text, resolved with MCPP_MEMORY_THRESHOLD, the
    // machine's config.toml and the engine's default (1 GiB) where it is used.
    std::string memoryThreshold;
    // `[build] private_fragment` -- how a private module fragment is built
    // (SPEC-019): "unit" (the default: the fragment is a unit of its own, so an
    // edit of it reaches no importer) or "as-written". Text, validated where it
    // is read with `MCPP_PRIVATE_FRAGMENT` (mcpp.buildopt.source).
    std::string privateFragment;
    // feature name → extra source globs gated by that feature. A glob listed
    // here is EXCLUDED from the default build and only compiled/linked when the
    // feature is active for this package (resolved in prepare_build). Lets a
    // dependency expose an optional component (e.g. gtest's gtest_main.cc behind
    // the "main" feature) without it being linked by default — see
    // .agents/docs/2026-06-25-gtest-main-feature-and-add-dev-design.md.
    std::map<std::string, std::vector<std::string>> featureSources;
    // `[build] sources` entries written as a table:
    //
    //     sources = ["src/**/*.cppm", { glob = "src/kernels/**/*.cu", accel = "cuda12.9+{sm_89}" }]
    //
    // The glob ALSO appears in `sources`, so every reader that walks the plain
    // list sees it; this carries the constraint that decides whether it
    // applies to a given build. Resolved in prepare_build: the glob must match
    // at least one file (an empty match is a typo, not a no-op); when the
    // build asks for no accelerator the glob is excluded, which is how
    // `--no-accel` yields the CPU-only variant of a project; and when it does
    // ask for one, the constraint must lie within what the build targets, or
    // the build is refused naming both. Device-kind files the effective source
    // set matches are handed to the package's build program
    // (MCPP_DEVICE_SOURCES) rather than compiled by the engine, which has no
    // rule for them: that is the rule package's business.
    struct SourceConstraint {
        std::string glob;
        std::string accel;    // wire form, the mcpp.pack.abi_tag grammar
    };
    std::vector<SourceConstraint> sourceConstraints;
    // feature name → package-owned preprocessor defines (e.g. "-DEIGEN_USE_BLAS").
    // Feature System v2 Stage 1: when the feature is active these are appended to
    // the package's compile flags alongside the automatic -DMCPP_FEATURE_<NAME>
    // (resolved in prepare_build). Restricted by convention to the package's own
    // namespaced macros — features do NOT inject free-form cflags/ldflags, which
    // would break feature-union composition. See
    // .agents/docs/2026-06-29-feature-capability-model-design.md.
    std::map<std::string, std::vector<std::string>> featureDefines;
    // feature name → include directories of the package, entries as `include_dirs`
    // writes them (design 2026-12-21 D7). A feature table takes the `[build]` keys
    // whose values add up and that speak of the package's own tree; while the
    // feature is active these join the package's `include_dirs` after its own
    // entries, features in name order, and from then on are package entries like
    // any other: one expansion, `private_include_dirs` withholds them, and they
    // reach consumers as the package's other directories do. The active set is the
    // one that decides `featureDefines`, so the headers and the macros a consumer
    // sees belong to one configuration.
    std::map<std::string, std::vector<std::string>> featureIncludeDirs;
    // #253: feature name → per-glob compile flags gated by that feature. Same
    // ordered GlobFlags model as `globFlags` below; when the feature is active
    // the entries are appended AFTER the base globFlags (prepare_build), so a
    // feature rule wins over a broader base rule via "last flag wins". Lets a
    // feature's group-specific flags co-locate with its sources (e.g. opencv
    // dnn's mlas defines) instead of living as base rules whose globs go dead
    // on feature-off builds. Private per-TU flags — never propagate (contrast
    // featureDefines above, which are interface switches).
    std::map<std::string, std::vector<GlobFlags>> featureFlags;
    // [build] module_extensions — extra file extensions this package's module
    // INTERFACES use, on top of the built-in `.cppm`. Additive and opt-in:
    // `.ccm` / `.cxxm` / `.ixx` are NOT built in, because widening the
    // built-in set also widens the default source glob, which would make a
    // published package with a vendored MSVC-only `.ixx` start compiling it on
    // the next mcpp upgrade — a break its author cannot fix.
    //
    // Consumed through mcpp.source_kind (never read raw): the table it builds
    // decides the graph shape, so this vector is part of the fingerprint.
    // Scoped to the declaring package — a dependency is classified by its own
    // manifest, never by its consumer's.
    std::vector<std::string>            moduleExtensions;
    // Device extensions this package's build-dependencies declared through
    // `[features].<f>.device_extensions`, for the features this package
    // requested. NOT written in a manifest: filled by prepare from the
    // resolved edges, and carried here so every site that already builds an
    // extension table for a package gets the device axis without a second
    // plumbing route. A package with no rule dependency leaves it empty, which
    // is every package that has none today.
    std::vector<std::string>            deviceExtensions;
    // The rule modules a synthesised `build.mcpp` imports, in the order the
    // features were collected: the module whose `compile()` it calls, or
    // `<module>::apply` for one that compiles no source of its own. Filled by
    // prepare beside `deviceExtensions` above and read only when this package
    // has no build program of its own.
    std::vector<std::string>            ruleModules;
    // [build] accel — which accelerator backends and device architectures this
    // build targets, in the wire form mcpp.pack.abi_tag reads. Empty means the
    // build asks for none, and then every prebuilt artifact satisfies it
    // vacuously; ordering in the descriptor is what makes the CPU variant win.
    std::string                         accel;
    // [build] build_program_timeout — seconds this package's build.mcpp may
    // run before mcpp kills it. 0 = no limit; nullopt = use the built-in 600.
    //
    // `optional` is load-bearing, not style. With a plain `int` the default
    // value would have to be 0, which MEANS "no limit" — so every project that
    // never mentions the key would silently lose its run bound.
    //
    // Deliberately NOT part of the fingerprint: it changes no edge in the
    // graph, and folding it in would make raising a timeout rebuild the whole
    // project — the opposite of what someone raising a timeout wants.
    std::optional<int>                  buildProgramTimeoutSecs;
    std::map<std::filesystem::path, std::string> generatedFiles; // Form B package-owned support files
    // Build-graph nodes declared by this package's build program
    // (`mcpp:action=`). Empty for every package that does not use one, so an
    // ordinary build is untouched.
    std::vector<BuildAction>            actions;
    // Distribution formats this package's build program declared it provides
    // (`mcpp:pack-format=`). Empty for every package that ships no such member,
    // so an ordinary build is untouched.
    //
    // THE ENGINE HOLDS THE DISPATCH AND NOT THE FORMAT. `mcpp pack --format
    // <name>` looks the name up in the union of these lists, exactly as
    // `--target` reaches a triple the engine did not have to know
    // individually. `.deb`'s control fields, WiX's schema and Apple's
    // notarisation each couple a release to a release mcpp does not control,
    // and a name here is the whole of what the engine learns.
    std::vector<std::string>            packFormats;
    // The program of the depending package this package's pack format is
    // assembled from (`mcpp:pack-program=`, protocol 19, design 2026-11-15
    // N30): `mcpp pack --pkg-format <format>` with no program named packs it.
    std::vector<std::string>            packPrograms;
    // `mcpp::place_products(<dir>)` (protocol 23, design 2026-12-28 §2.9): the
    // directories this package's products are placed in, relative to the
    // project's root, beside the engine's own. Read for the packages a build
    // is asked for; a dependency's program lays out nothing here.
    std::vector<std::string>            productPlaces;
    // The warnings and degradations the program stated in its last run, in
    // order. A packaging pass whose provider submitted nothing states them as
    // the provider's reasons (N30).
    std::vector<std::string>            statedReasons;
    // mcpp#755, protocol 15. What a build program stated about SOURCES, carried
    // to prepare the way every other directive is: folded in here, read back
    // after the program ran, replayed with it on a cache hit.
    //
    //   toolDecisions       `mcpp:decision=`: which tool a plugin runs and where
    //                       it came from, `<subject>\t<from>\t<value>\t<file>\t<line>`.
    //   xpkgRequests        `mcpp:xpkg-request=`: payloads declared
    //                       `provision = "on-request"` that the program asked for.
    //   toolchainStatement  `mcpp:toolchain=`: the build toolchain, `<key>=<value>`
    //                       per line, read only from the root's toolchain phase.
    std::vector<std::string>            toolDecisions;
    std::vector<std::string>            xpkgRequests;
    std::vector<std::string>            toolchainStatement;
    bool                                staticStdlib = true;
    // #336 — the C++ runtime DISTRIBUTION contract: what the artifact promises
    // about the machine that runs it ("self-contained" | "toolchain-coupled" |
    // "host-coupled"). Empty = unset, in which case `staticStdlib` supplies it
    // (true → self-contained, false → host-coupled), which is exactly what that
    // flag has always been documented to mean.
    //
    // Why a separate field rather than widening the bool: the bool spells a
    // MECHANISM ("statically link the stdlib") and expanded into three
    // different per-platform meanings — including a silent no-op on
    // Linux/libc++, where it produced a toolchain-coupled artifact while
    // claiming to be static. The contract spells the INTENT, and
    // build/distribution.cppm maps intent to mechanism in one total function.
    std::string                         cxxRuntime;
    // Per-role override for test binaries. Empty = follow `cxxRuntime`.
    // Tests are the one role whose contract legitimately diverges: they never
    // leave the build machine, so "link the host's runtime" is a defensible
    // choice there and an indefensible one for a shipped artifact.
    std::string                         cxxRuntimeTests;
    // Per-role override for shared libraries. Empty = the role default, which
    // on ELF is toolchain-coupled (see `dist::default_contract`): a .so that
    // embeds its own libstdc++ exports it into the process's single global
    // symbol namespace and becomes the executable's C++ runtime by accident.
    // Setting this to "self-contained" is supported and additionally emits
    // `--exclude-libs` so the escape hatch cannot re-open that.
    std::string                         cxxRuntimeShared;
    // "" (default = dynamic), "static", "dynamic" — chosen at resolve
    // time from --static / --target / [target.<triple>].linkage. Wired
    // through to ninja backend as the `-static` link flag.
    std::string                         linkage;
    // [build] target = "<triple>" — the project's default build target
    // (≙ cargo's build.target). Used when no --target flag is passed;
    // "default to fully-static musl" belongs here, not in a toolchain name
    // (static output is a product property, not a compiler-family property).
    std::string                         target;
    // `cStandard` is this package's own C standard (`[build] c_standard`):
    // empty means `kDefaultCStandard`, and the value reaches this package's C
    // units only, never a consumer's or a dependency's (#695). The cflags /
    // cxxflags / ldflags vectors themselves live in BuildInputs above.
    // Dialect-class C++ flags: flags that change what the standard library's
    // headers DECLARE or participate in module dialect checks (issue #210's
    // -freflection: libstdc++'s <meta> is gated on __cpp_impl_reflection).
    // These are module-graph-global — they ride -std='s channels (global
    // cxxflags for every TU incl. deps, the std/std.compat BMI prebuild,
    // scan commands). Populated from [build] dialect_cxxflags plus
    // auto-promotion of known flags found in [build] cxxflags
    // (see dialect_flags()).
    std::vector<std::string>           dialectCxxflags;
    // `[target.<selector>.abi] threads` -- whether the artefact is built with
    // POSIX threads. A GRAPH-WIDE ABI SWITCH, so only the ROOT's value is
    // rendered: into the dialect flag set above (every C++ translation unit,
    // the std module's own commands, the scan, every dependency's cache key),
    // into every package's C flags, and into the link. A dependency states what
    // it needs with `requires_abi` instead. Declared is kept apart from the
    // value because `threads = false` is also a statement.
    bool                               abiThreads = false;
    bool                               abiThreadsDeclared = false;
    // `[target.<selector>.abi] exceptions` -- design 2026-09-12 (the UI
    // framework record) section 2.1, A1: the second member of the table.
    // Whether the artefact is built with C++ exceptions on. A GRAPH-WIDE ABI
    // SWITCH for the same reason `threads` is one: clang records the
    // exception model in a BMI and refuses an importer that disagrees, so
    // the switch must reach the standard library prebuild, the scan, every
    // translation unit, and the link. Rendered only where the target's
    // default is OFF -- Emscripten; every hosted target already links with
    // exceptions on, so the member is satisfied by default there, the same
    // property `threads` has on PE. Declared is kept apart from the value
    // for the same reason `threads` keeps it: `exceptions = false` is also
    // a statement.
    bool                               abiExceptions = false;
    bool                               abiExceptionsDeclared = false;
    // The model `exceptions` names on Emscripten (design 2026-10-29 §6):
    // "wasm" (`-fwasm-exceptions`), "js" (`-fexceptions`), or empty for
    // `exceptions = true`, which keeps its meaning since 2026.9.12.3: "js".
    std::string                        abiExceptionsModel;
    // `[target.<selector>.abi] longjmp` -- the third member (2026.11.12.1):
    // how `sigsetjmp`/`siglongjmp` cross the WebAssembly boundary on an
    // Emscripten row. A model, not a switch: "wasm" (`-sSUPPORT_LONGJMP=wasm`,
    // WebAssembly's own stack switching) or "js" (`-sSUPPORT_LONGJMP=emscripten`,
    // the JavaScript model, which is also the toolchain's default). The root's
    // statement only, rendered into every translation unit and the link, like
    // `threads`; the model reaches every cache key through those flags.
    bool                               abiLongjmpDeclared = false;
    // Whether one of the abi members above was stated by a row of the
    // package's own manifest, not by a `[workspace.target.<sel>.abi]` row the
    // package inherits (mcpp#954): a dependency's own table is reported, the
    // workspace's is the root's decision.
    bool                               abiDeclaredByPackage = false;
    // The workspace manifest whose inherited row stated one of them, when
    // one did: the root's statement only when it is this build's workspace.
    std::filesystem::path              abiInheritedFrom;
    std::string                        abiLongjmpModel;
    std::string                         cStandard;
    // Escape hatch for the hermetic link check: a sandbox toolchain whose
    // CRT/loader resolve OUTSIDE the sandbox is a hard error by default
    // (silent host contamination, or issue #195's bare-CRT link failure);
    // set true to deliberately link against host libraries.
    // MCPP_ALLOW_HOST_LIBS=1 is the per-invocation equivalent.
    bool                                allowHostLibs = false;
    // `[build] allow_host_tools` (design 2026-11-21, offline and toolchain
    // defaults §3.3): the bootstrap tools taken from the machine's PATH instead
    // of the home's store, `ninja` and `patchelf`. `allowHostToolsStated`
    // tells a stated empty list, which takes none, from no statement, which
    // leaves the machine's.
    std::vector<std::string>            allowHostTools;
    bool                                allowHostToolsStated = false;
    // `[build] offline` (design 2026-11-21 §3.2): the network is not used;
    // a payload comes from the home, the download cache or an archive
    // directory. Absent: the machine's, else online.
    std::optional<bool>                 offline;
    // macOS minimum supported OS version for produced binaries
    // (LC_BUILD_VERSION minos), e.g. "14.0". Mirrors the ecosystem
    // conventions around deployment targets (the MACOSX_DEPLOYMENT_TARGET
    // env var that cargo/rustc/cc honor; SwiftPM's `platforms:` manifest
    // field; CMAKE_OSX_DEPLOYMENT_TARGET). Precedence: the env var (an
    // explicit per-invocation override) wins over this manifest default;
    // empty + no env = toolchain/SDK default. No effect off macOS.
    std::string                         macosDeploymentTarget;
    // iOS minimum supported OS version, e.g. "18.0". THE SECOND APPLE
    // PLATFORM, AND THEREFORE A SECOND KEY.
    //
    // It is not a second mechanism: both reach `llvm_triple` through the one
    // `minPlatformVersion` parameter and one fingerprint slot, because a
    // target is macOS or iOS and never both. What it is not is the same
    // NUMBER -- "14.0" is a macOS version and means nothing to an iOS SDK --
    // so one key serving both would put two platforms' version spaces into
    // one string, which is the mistake `x86_64-windows-musl` was added to
    // undo one axis over.
    //
    // Applies to all three iOS rows. Apple's own model is one deployment
    // target per PLATFORM, and the simulator is the same platform as the
    // device; what differs between them is the flag's name
    // (`-mios-simulator-version-min` versus `-miphoneos-version-min`), which
    // is the flag builder's business and not the project's.
    //
    // Empty is legal and means the SDK's own default, which clang supplies
    // for an Apple target. That is a measured property of these targets and
    // not an assumption carried over from Android: bionic REFUSES an
    // unversioned triple, and Darwin does not.
    std::string                         iosDeploymentTarget;
    // Resolved build-profile knobs (from [profile.<name>] + built-in defaults).
    std::string                         optLevel = "2";  // -O level
    bool                                debug    = false; // -g
    bool                                debugLines = false; // -g1: the line tables alone
    // The debug information of the dependencies from the store and git, as
    // the profile's `dependency_debug` resolves it (design 2026-11-20 §5.15):
    // "true", "false" or "lines"; empty when it is the graph's own.
    std::string                         dependencyDebug;
    bool                                lto      = false; // -flto, /GL + /LTCG on cl.exe
    // LTO was requested and some objects of the plan are compiled without it:
    // those that feed a PE shared library whose exports are discovered, or a
    // static library `mcpp pack` ships (2026.10.5.2). Set by prepare, read by
    // the build summary, which says `+ lto (partial)` rather than `+ lto`.
    bool                                ltoPartial = false;
    bool                                strip    = false; // link -s
    // `-DNDEBUG` for every unit of the graph (the profile's `ndebug`).
    bool                                ndebug   = false;
    // `-ffile-prefix-map` for every unit (the profile's `trim_paths`): the
    // paths an artifact carries name packages and roles, not this machine.
    bool                                trimPaths = false;
    // A GCC BMI whose line maps alone moved is kept (the profile's
    // `bmi_cutoff = "ignore-locations"`, resolved; SPEC-018).
    bool                                bmiIgnoreLocations = false;
    // The units compiled in the build directory keep their debug information
    // beside their objects (`split_debuginfo = "unpacked"`, resolved).
    bool                                splitDebuginfo = false;
    // `[build].default-profile` (alias: `profile`) — the project's DEFAULT
    // profile when no --profile/--dev/--release is passed. The global convention
    // default stays "release"; this lets a project opt its plain `mcpp build`
    // into e.g. "dev" without typing --profile. Precedence: --profile/--dev/
    // --release flag > [build].default-profile > "release". NOTE (distribution
    // footgun): a project that defaults to dev should pass `--profile release`
    // when producing a distributable (a pack-time release guard is a follow-up).
    std::string                         defaultProfile;
    // `[build] dependency_linkage` — "static" (default) | "shared" (#519).
    //
    // How this build wants its DEPENDENCIES to arrive: merged into the images
    // that use them, or as separate shared libraries beside them. A separate
    // axis from `[target.<triple>].linkage`, which answers the same-sounding
    // question about the C LIBRARY — and they are not independent, because a
    // statically linked image cannot load a shared object at all
    // (mcpp.build.linkage_form).
    //
    // A SCALAR, so it is deliberately absent from the `cfg(...)` channel:
    // that channel appends, and this needs last-wins. Overridable per profile
    // and per dependency edge. Empty = "static", which is byte-for-byte what
    // mcpp did before the key existed.
    std::string                         dependencyLinkage;
    // `[build] cache` — "global" (default) | "local" | "off". Project-level
    // default for the global dependency cache; --cache and MCPP_BUILD_CACHE
    // both override it. Validated in prepare_build (unknown value: warning, or
    // error under --strict) rather than here, so parsing a manifest never
    // depends on the build-mode vocabulary.
    std::string                         cacheMode;
    // `[build] compile_commands` -- where the project's compile database is
    // published, relative to the project root (design 2026-10-26 D14). Absent:
    // no copy outside target/ (the configuration's own database is always in
    // its build directory). `~/.mcpp/config.toml` [build] compile_commands is
    // the default and MCPP_COMPILE_COMMANDS overrides both. `""` states "none"
    // over a machine default, which is why absent and empty are told apart.
    std::optional<std::string>          compileCommands;
    // `[build] platform-dependencies` — "" (default, allowed) | "refuse".
    // design 2026-09-18 §6: the machine-checkable form of "this build is a
    // closure entirely on openkal (or whatever kernel-abi it names) and
    // nothing else" — any package in the graph that declares itself a
    // platform dependency (`provides = ["platform-sdk"]`) fails the build
    // rather than being silently linked in. Root-only, like `target`;
    // validated in `prepare_build`, not here.
    std::string                         platformDependencies;
    // THE VALUES `[workspace.build]` CONTRIBUTED, per list key (the TOML key,
    // "dialect_cxxflags"), as the workspace wrote them. A diagnostic about one
    // of them names the table that states it -- `[workspace.build]`, not the
    // member's `[build]` (the 2026-09-28 design, WS3). Filled by
    // `mcpp::project::inherit_workspace_build`; empty for a manifest read on
    // its own. A record, not an input: nothing is compiled from it.
    std::map<std::string, std::vector<std::string>> inheritedFromWorkspace;
};

// Canonical package identity used by runtime requirements/artifacts.  A short
// name is never sufficient here: two indices may legitimately contain the
// same name, and provenance must still be attributable after the build.
struct PackageId {
    std::string namespace_;
    std::string name;
    std::string version;
    std::string sourceProvenance;

    std::string canonical() const {
        std::string out;
        if (!namespace_.empty()) {
            out += namespace_;
            out += '.';
        }
        out += name;
        if (!version.empty()) {
            out += '@';
            out += version;
        }
        return out;
    }

    auto operator<=>(const PackageId&) const = default;
};

inline PackageId package_id(const Package& package) {
    PackageId out;
    out.namespace_ = package.namespace_.empty()
        ? std::string(kDefaultNamespace) : package.namespace_;
    out.name = package.name;
    const auto prefix = out.namespace_ + ".";
    if (out.name.starts_with(prefix) && out.name.size() > prefix.size())
        out.name.erase(0, prefix.size());
    out.version = package.version;
    out.sourceProvenance = package.sourceProvenance;
    return out;
}

// Provider-neutral runtime facts.  `requester`/`provider` are resolver-owned:
// descriptors declare the generic fact, then BuildPlan stamps the exact
// PackageId that supplied it.  This prevents a package from spoofing another
// package's identity and keeps same-short-name providers distinguishable.
struct RuntimeRequirement {
    std::string kind;
    std::string value;
    std::string phase = "run";       // link | run
    // How the loader finds whatever satisfies this, e.g. "rpath-of-dispatch",
    // "json-dir", "glvnd-dispatch". DECLARED, never inferred by mcpp: the
    // mechanism is a property of the provider's ecosystem, and inferring it
    // from the capability name would put provider-specific knowledge in mcpp
    // (`test_runtime_contract` gates exactly that).
    //
    // It earns its place because the mechanisms are not interchangeable: an
    // EGL vendor is found through a JSON file whose library_path is ABSOLUTE,
    // while GLX is found through the dispatch library's own DT_RPATH — so
    // "copy the directory across" satisfies one and not the other. Empty means
    // "not declared", which is reported as unknown rather than guessed.
    std::string discovery;
    PackageId   requester;
    bool        required = true;
};

struct RuntimeArtifact {
    std::string           role;
    PackageId             provider;
    std::filesystem::path path;
    std::string           provenance;
    std::string           abi;
    // What device code this artifact carries, in the wire form
    // mcpp.pack.abi_tag reads: `cuda12.8+{sm_80,sm_90f} ptx>=90`.
    //
    // A separate field rather than a segment of `abi`, because an architecture
    // list is a set and the tag is a dash-joined string whose triple already
    // carries a variable number of dashes. Empty means the artifact carries no
    // device code, which constrains nothing.
    std::string           accel;
    std::string           digest;
    std::string           hostFingerprint;
};

// THE LICENSE FILES OF A PACKAGE THAT STATES NONE: engine data, the files a
// package root conventionally holds (design 2026-11-16 §4.3, after PEP 639's
// default). A package states `license_files` to replace it.
inline const std::vector<std::string>& default_license_files() {
    static const std::vector<std::string> patterns{"{LICENSE,LICENCE,COPYING,NOTICE}*"};
    return patterns;
}

// `runtime.deploy` (#615): a file placed in a DIRECTORY RELATIVE TO THE
// EXECUTABLE, which `deploy_files` cannot express, because it flattens every
// entry into `bin/<filename>`. The Vulkan loader on macOS reads its driver
// manifest from `<executable dir>/vulkan/icd.d`, and a flattened copy is never
// found there.
//
// THE ENTRY GRAMMAR (design 2026-11-16 §4.1). An entry is a string, which is
// `{ from = <string> }`, or a table. `from` is relative to the package root and
// may be a glob of the engine's one dialect (`*`, `**`, `?`, `{a,b}`); a match
// is placed under `to` at its path relative to the glob's fixed directory (a
// literal path's fixed directory is its parent, so a literal file lands in
// `to` itself). `name` renames the one file `from` must then match.
struct DeployEntry {
    std::filesystem::path from;   // relative to the package root; a glob before planning
    std::string           to;     // relative to the executable's directory; "." is that directory
    std::string           name;   // the destination's file name; empty: the source's
};

// The problem with a deploy entry's `name`, or an empty string: one path
// component, the same rule as a component of `to`.
inline std::string deploy_name_problem(std::string_view v) {
    if (v.empty()) return "`name` is empty";
    if (v.find('/') != std::string_view::npos || v.find('\\') != std::string_view::npos)
        return "`name` is a file name, not a path";
    if (v == "." || v == "..") return "`name` is `.` or `..`";
    if (v.find(':') != std::string_view::npos) return "`name` names a drive or a scheme";
    return {};
}

// One rule for a path a deploy entry names, checked on the string so that the
// answer is the same on every host; see the payload descriptor's `frontend`
// check for the measurement behind that choice. `dotAllowed` admits exactly
// ".", which `to` uses to mean "beside the executable". Returns the problem, or
// an empty string when there is none.
inline std::string deploy_path_problem(std::string_view field, std::string_view v,
                                       bool dotAllowed) {
    if (v.empty()) return std::format("`{}` is empty", field);
    if (dotAllowed && v == ".") return {};
    if (v.find('\\') != std::string_view::npos)
        return std::format("`{}` contains a backslash; the separator is `/` on every host",
                           field);
    if (v.front() == '/')
        return std::format("`{}` is absolute; it is a relative path", field);
    if (v.find(':') != std::string_view::npos)
        return std::format("`{}` names a drive or a scheme; it is a relative path", field);
    for (std::size_t i = 0, n = 0; i <= v.size(); ++i) {
        if (i != v.size() && v[i] != '/') { ++n; continue; }
        const auto part = v.substr(i - n, n);
        n = 0;
        if (part.empty()) return std::format("`{}` has an empty path component", field);
        if (part == "." || part == "..")
            return std::format("`{}` has a `.` or `..` component", field);
    }
    return {};
}

// Platform-neutral link intent.  Platform spelling belongs to flags.cppm;
// notably runtimeSearchDirs are not link-library search paths.
struct LinkIntent {
    std::vector<std::string>           libraries;
    std::vector<std::filesystem::path> linkLibraryDirs;
    std::vector<std::filesystem::path> transitiveNeededDirs;
    std::vector<std::filesystem::path> runtimeSearchDirs;
    std::vector<std::string>           frameworks;
    std::vector<std::filesystem::path> deployFiles;
    std::vector<DeployEntry>           deploy;        // `runtime.deploy` (#615)
    // `mcpp:link-start=<symbol>` (build-program protocol 16, design 2026-10-26
    // §24.3): the symbol every image linked over this package is entered at.
    std::string                        start;
};

// `[runtime]` — requirements needed when linking/launching built binaries.
struct RuntimeConfig {
    std::vector<std::filesystem::path> libraryDirs;   // relative to package root
    std::vector<std::string>           dlopenLibs;    // runtime-loaded sonames
    std::vector<std::string>           capabilities;  // host/system capabilities REQUIRED
    // Capabilities this package explicitly FULFILS. Only this field creates a
    // descriptor-owned provider fact; legacy `capabilities` is a requirement
    // and can never promote its requester into a provider.
    std::vector<std::string>           provides;
    // [runtime.<capability>] provider = "<pkg>" — explicit provider selection
    // (the three-tier knob: default/auto → explicit override).
    std::map<std::string, std::string> providerOverrides;
    // New structured contract.  The four legacy vectors above remain readable
    // for one compatibility train and are normalized by BuildPlan.
    std::vector<RuntimeRequirement> requirements;
    std::vector<RuntimeArtifact>    artifacts;
    LinkIntent                      linkIntent;
};

// `[xlings]` — mcpp's manifest surface for xlings' LOCAL PROJECT MECHANISM.
//
// Not a schema of mcpp's own: it is what a project writes into the project
// `.xlings.json` that gives a directory its own environment, and mcpp
// materializes it into `<proj>/.mcpp/.xlings.json` verbatim.
//
// `[xlings.workspace]` is the one table an author writes: an entry names a
// package and the version the project uses it at. mcpp both provisions it and
// materializes it as a resolution pin, which are the file's two fields and
// xlings' two consumers.
//
// `deps` is the pre-2026.9.3 spelling of the same statement. It is still
// honoured and is reported, because refusing it would reach a DEPENDENCY's
// manifest that a consumer pinning that package cannot edit.
//
// `envs` is gone: it was materialized here and read by nothing, while the
// documentation described an effect it did not have.
//
// See .agents/docs/2026-09-03-xlings-workspace-as-the-one-table.md, and
// .agents/docs/2026-06-29-manifest-environment-and-platform-design.md (L-1).

// WHEN an entry's package is needed, which is the axis package dependencies
// have had since the beginning (`[dependencies]` / `[build-dependencies]` /
// `[dev-dependencies]`) and tools did not.
//
// `always` IS WHAT AN ENTRY WITHOUT `when` GETS, AND IT IS TODAY'S
// BEHAVIOUR EXACTLY. Narrowing is an optional action, never a question an
// author has to answer, so no manifest needs to change.
//
// `dev` IS THE ONLY TIER THAT DOES NOT PROPAGATE. It means "when the package
// that declared this is itself being developed", so a dependency's `dev` entry
// is never installed for a consumer. The other three reach a consumer, because
// a board-support package that knows which emulator runs its machine is
// precisely the thing that should say so once.
enum class ToolWhen {
    Always,   // no `when`: provisioned by every verb that builds
    Build,    // `mcpp build` onwards — the same as Always today, named
    Run,      // only when the artefact is to be executed (`run`, `test`)
    Dev       // only for the package that declared it, as the root
};

inline std::string_view to_string(ToolWhen w) {
    switch (w) {
        case ToolWhen::Build: return "build";
        case ToolWhen::Run:   return "run";
        case ToolWhen::Dev:   return "dev";
        default:              return "always";
    }
}

// `[xlings.overrides]` (mcpp#755): where a declared payload comes from instead
// of the registry. An overridden payload is not provisioned, and `xpkg_dir`
// answers with the root this entry names.
//
// THE VALUE IS RECORDED, NOT RESOLVED. Whether a string names a file or a
// directory, and where a bare program name is on PATH, are facts about the
// machine the build runs on, and the manifest reader does not consult the
// filesystem; prepare resolves them where the answer is reported.
struct XlingsOverride {
    enum class Kind { Path, Program, Root };
    Kind        kind = Kind::Path;   // `Path`: a string, a file or a directory
    std::string value;               // as written
    std::string version;             // stated version, empty = not stated
    std::string key;                 // the entry's key as written
    int         line = 0;            // where it was written, 0 = unknown
};

struct XlingsConfig {
    // The install addresses `[xlings.workspace]` asks for, resolved for THIS
    // host: `[<ns>:]<target>[@<version>]`. Derived rather than authored — the
    // provisioning pass, `fillXpkgDirs`, `xlingsDepBinDirs` and the `deps`
    // array of the materialised `.xlings.json` all read this, and none of them
    // has to know that a namespace may be written on either half of an entry.
    std::vector<std::string>           deps;
    // The resolution layer, resolved for THIS host: target → `[<ns>:]<version>`,
    // empty when the entry asked only for presence. Materialised as the file's
    // `workspace` object, which is a layer xlings merges over the machine's.
    std::map<std::string, std::string> workspace;
    // The same declaration for every platform, resolved but not collapsed:
    // platform → the install addresses that apply there. Only the descriptor
    // emitter reads it, because `xpm.<platform>.deps` needs all three at once
    // and the host resolution above has already discarded two.
    //
    // A VECTOR, NOT A NESTED MAP, AND NOT A STYLE CHOICE. Spelling this
    // `map<string, map<string, string>>` compiles the module and then produces
    // a TRUNCATED BMI under GCC 16: consumers fail with
    // `failed to read compiled module cluster N: Bad file data` and
    // `failed to load pendings for 'std::map'`, pointing at an unrelated file.
    // Measured while implementing this. The emitter needs the addresses and
    // never the keys, so the inner map bought nothing.
    std::map<std::string, std::vector<std::string>> workspaceByPlatform;
    // address → tier, for every address in `deps`. An entry that wrote no
    // `when` is absent here and reads as `Always` through `when_of` below.
    //
    // BESIDE `deps` RATHER THAN INSIDE IT. `deps` is materialised into
    // `.xlings.json` verbatim, and that file has no such axis — folding the
    // tier into the address would put a word xlings does not parse into a
    // field xlings reads.
    std::map<std::string, ToolWhen>    depWhen;
    // `[feature-xlings.<feature>]` — the same table, gated on a feature of the
    // package that declared it. feature → the install addresses it adds,
    // resolved for THIS host. A consumer that never activates the feature
    // never downloads them.
    std::map<std::string, std::vector<std::string>> featureDeps;
    // The pins those feature-gated entries carry, on the same axis as
    // `workspace`: address → `[<ns>:]<version>`. Merged into the materialised
    // `workspace` object only when the feature is active.
    std::map<std::string, std::string> featurePins;
    std::string                        subos;      // the environment's name, `[subos] name` of the declaration
    // Presence is semantic: an absent key selects McppDefault, while an
    // explicitly written `subos = "default"` selects NamedSubos("default").
    // A string alone cannot distinguish absence from an invalid empty value.
    bool                               subosDeclared = false;
    // `[xlings] subos = { path = "xlings.toml" }` (design 2026-12-18 D11): the environment is the
    // SubOS that file declares (`xlings.<name>.toml`, a variant), as written, relative to the
    // manifest's directory. mcpp reads it and its lock and never writes them.
    std::string                        subosFile;
    // The name the table of the environment's packages is written under: `dependencies`, the
    // name of xlings.toml's table, or `workspace`, the earlier name of the same table (D10).
    // Empty: neither. `mcpp add xim:` writes into the one the manifest has.
    std::string                        table;
    // Whether the manifest has an `[xlings]` table at all: a project file of xlings beside a manifest
    // without one is not taken (design 2026-12-18 §5.7 rule 5).
    bool                               stated = false;
    // The addresses declared `provision = "on-request"` (mcpp#755): installed
    // when a build program asks for them with `xpkg_request`, not before it
    // runs. Beside `deps` for the reason `depWhen` is: the materialised
    // `.xlings.json` has no such axis.
    std::set<std::string>              onRequest;
    // `[xlings.overrides]`, keyed by package identity (`<ns>:<name>`, the
    // namespace defaulted to `xim`). Read only from the ROOT of a build.
    std::map<std::string, XlingsOverride> overrides;
    // `[xlings] archives` (design 2026-11-21 §3.2): directories of archives,
    // as written (relative to the manifest's directory); empty and not
    // stated: the machine's. Read only from the ROOT of a build.
    std::vector<std::string>           archives;
    bool                               archivesStated = false;

    ToolWhen when_of(std::string_view address) const {
        auto it = depWhen.find(std::string(address));
        return it == depWhen.end() ? ToolWhen::Always : it->second;
    }
    bool on_request(std::string_view address) const {
        return onRequest.contains(std::string(address));
    }

    bool empty() const {
        return deps.empty() && workspace.empty() && featureDeps.empty()
            && !subosDeclared;
    }
};

// `[target.<triple>]` — per-target overrides.
// Picked up when caller passes --target <triple> to build/run/test.
struct TargetEntry {
    std::string                         toolchain;     // e.g. "gcc@15.1.0-musl"; empty = inherit [toolchain]
    std::string                         linkage;       // "static" | "dynamic" | "" (= auto by libc)
    // How `mcpp run` executes an artifact for this target when the artifact
    // cannot run on this machine (a freestanding image: wrong ISA, no loader).
    // A TEMPLATE and never a default — which emulator, which machine model and
    // which firmware mode are board facts, and an engine that guesses one is an
    // engine a different board has to fight. The artifact path is appended, or
    // substituted for `{}` when the template contains it.
    std::vector<std::string>            runner;
    // The project's override for a NAMED runner, on the same axis as `runner`
    // and with the same precedence: what the author of THIS project wrote beats
    // what a dependency supplied, and the override is reported. Written as
    // `[target.<triple>.runners]`, one key per name.
    std::map<std::string, std::vector<std::string>> namedRunners;

    // #336 — per-target C++ runtime contract, same vocabulary as
    // [build].cxx_runtime and overriding it for this triple. It lives HERE,
    // beside `linkage`, rather than in the `cfg(...)` conditional channel:
    // both describe what the produced artifact depends on at run time, both
    // are resolved before the build inputs are merged, and the conditional
    // channel deliberately carries build INPUTS and nothing else
    // (ConditionalConfig). One axis, one scoping rule.
    std::string                         cxxRuntime;
    // The target's C library, overriding the `sysroot` column of the target
    // table for this triple. Same axis as `toolchain` overriding `pin`: one
    // names the compiler the target resolves, the other names the C library,
    // and both were engine-only until a project had a reason to disagree.
    //
    // TWO MEMBERS AND NOT AN `std::optional<std::string>`, AND THE REASON IS
    // NOT STYLE.
    //
    // ABSENT and EMPTY are different answers — absent inherits the target row,
    // `sysroot = ""` is the ZERO-LIBC tier — so a plain string alone cannot
    // carry the distinction. An optional can, and was the first version.
    //
    // But an `std::optional<std::string>` DATA MEMBER of an exported struct
    // forces this module's interface to materialise that specialisation's
    // special-member machinery, and under clang with the MSVC standard library
    // that broke every downstream translation unit constructing one:
    //
    //     MSVC\include\optional:307: error: no matching constructor for
    //     initialization of '_SMF_control<_Optional_construct_base<basic_string…
    //
    // The errors named test files the change never touched — the signature of a
    // std type in a newly-exported interface poisoning the importers' module
    // files rather than failing where it was written. `std::optional<std::string>`
    // already appeared in this module as a RETURN type without incident; a
    // member is what forces the instantiation.
    //
    // Two plain members carry the same information and instantiate nothing.
    std::string                         sysroot;
    bool                                sysrootDeclared = false;
    // The table form's `provides` (`{ path = "…", provides = [...] }`): what a
    // directory supplies when measurement cannot say (design 2026-10-23
    // §3.4). The path itself is in `sysroot`, absolute, as `path:<dir>`,
    // because a relative path is relative to the file that wrote it.
    std::vector<std::string>            sysrootProvides;
    int                                 sysrootLine = 0;
    // THE EXECUTION HOST'S WRAPPER (`run_under`, Bazel's word): the argv that
    // reaches the machine an artifact runs on, prefixed to the runner. Empty
    // = run here. A project states it for a team; `config.toml` states it for
    // one machine; `MCPP_TARGET_<TRIPLE>_RUN_UNDER` overrides both.
    std::vector<std::string>            runUnder;
    int                                 runUnderLine = 0;
    // THE OLDEST OS RELEASE THIS ARTIFACT MUST RUN ON, for a target whose
    // compiler takes it as part of the triple.
    //
    // `min_api_level = 24` under `[target.aarch64-linux-android]`. Android's
    // own term is "API level" -- the NDK's CMake toolchain documents
    // `ANDROID_PLATFORM` as "the minimum API level supported by the
    // application or library" -- and the quantity here is that minimum.
    //
    // A PROJECT DECISION AND NOT A TOOLCHAIN PROPERTY, which is why it is a
    // manifest key. One NDK serves a RANGE of levels: naming
    // `android-ndk@30.0.16248370` does not pin API 24, so the level cannot be
    // read off the toolchain.
    //
    // AND NOT PART OF THE CANONICAL TRIPLE, which is the other half. mcpp
    // keeps its own target vocabulary and maps it to a compiler target, and
    // this is the same shape `macos_deployment_target` already has:
    //
    //   canonical    aarch64-linux-android        identity: output dir, cfg(), ABI tag
    //   effective    aarch64-unknown-linux-android24   what clang is given
    //   fingerprint  carries the level            so 21 and 24 are two directories
    //
    // ZERO MEANS UNSET, AND UNSET IS NOT THE SAME AS "THE NDK'S DEFAULT".
    //
    // This comment used to end "which is legal and means the NDK's own
    // default -- what `clang -target aarch64-linux-android` normalises to",
    // which is the THIRD copy of a claim that was measured false:
    //
    //     sys/cdefs.h:365:2: error: Unversioned target triples are not
    //       supported!
    //
    // bionic refuses an unversioned triple, so there is no such normalisation
    // and the level is mandatory. Unset therefore means "the project did not
    // say", and the answer comes from the PAYLOAD -- `platform_floor` in its
    // `.mcpp-toolchain.json`, or `meta/platforms.json` for a payload that
    // ships no descriptor. The other two copies of the false sentence were in
    // `min_platform_version` and in `llvm_triple`; this one was written on a
    // different day and outlived both corrections, which is why the
    // correction is recorded here rather than merely applied.
    int                                 minApiLevel = 0;
    // NO per-role field here. There used to be a `cxxRuntimeTests`, and it was
    // parsed nowhere and applied nowhere — a configuration key that looked
    // available and did nothing (#418). The per-target channel carries the
    // SCALAR contract only; `[build].cxx_runtime`'s table form already covers
    // the role split, and an unsupported key in `[target.<triple>]` is now
    // reported rather than dropped.
};

// The tables of `[package.metadata]` by name, each as JSON text, so that this
// module's interface names no JSON type. What one target states of a name stands
// in place of what every target has of it.
using PackageMetadata = std::map<std::string, std::string>;

// `[target.'cfg(...)'.build]` — platform-conditional build flags (L1). The
// predicate is the raw `[target.<predicate>]` key (e.g. `cfg(windows)`,
// `cfg(all(linux, not(arch="aarch64")))`, or a bare triple). It is stored
// DEFERRED here because manifest parsing is target-agnostic; prepare_build
// evaluates it against the RESOLVED target (host triple for a native build,
// the --target triple for a cross build) and merges matching flags into
// buildConfig. See .agents/docs/2026-06-29-manifest-environment-and-platform-design.md.
struct ConditionalConfig {
    std::string                         predicate;     // the [target.<predicate>] key
    // Where the row was stated (mcpp#954): empty for the package's own
    // manifest, the workspace manifest for a `[workspace.target.<sel>]` row
    // a member inherits. A decision that depends on who stated a row reads
    // this, not the package the row reached.
    std::filesystem::path               inheritedFrom;
    // Everything `[target.<pred>.build]` may contribute, and nothing else.
    //
    // Previously four hand-listed vectors, which is why per-glob `flags` was
    // inexpressible here while the xpkg descriptor's `mcpp.<os>` sections
    // supported it (#258): the conditional reader maintained its own subset
    // of [build]'s keys and nobody noticed it had fallen behind. Carrying the
    // BuildInputs type instead means the set cannot drift, and a key outside
    // it — `linkage`, `target`, a profile knob — is simply not a member, so
    // it cannot silently parse into a field nothing downstream reads.
    //
    // Conditional source globs (G1b) live in `inputs.sources`: appended to
    // [build].sources when the predicate matches the resolved target — the
    // declarative gate for arch-specific code (x86 .asm on x86 targets only).
    // `!`-exclusion globs work there too (the scanner handles positive+
    // negative sets).
    BuildInputs                         inputs;
    // `[target.<sel>.test] discover` (mcpp#942): globs appended to the
    // package's `[test] discover` when the predicate matches the target the
    // tests are built for. The test programs are the test build's inputs, so
    // the cfg axis carries them as it carries `[build] sources`; a `!` entry
    // removes the files it matches from the whole set. Evaluated when the
    // tests are discovered, before dependencies resolve: a predicate on a
    // target-side layer cannot select them.
    std::vector<std::string>            testDiscover;
    // `[target.<sel>.test] files` (design 2026-11-16 §5.2): run files of the
    // tests of the targets the predicate selects, after `[test] files`.
    std::vector<DeployEntry>            testFiles;
    // `[target.<sel>.runtime]` — the DIALECT-NEUTRAL half of a link line.
    //
    // `inputs.ldflags` above is spelled the GNU way and native `cl.exe` rejects
    // `-L`. These two keys say the same thing without committing to a spelling,
    // and `render_link_intent_flags` renders them as `/LIBPATH:` + `<n>.lib` or
    // `-L` + `-l<n>` depending on the target. A generated package carries BOTH,
    // because an older mcpp reads only the first — see the note where they are
    // merged for why the newer client must then IGNORE the ldflags rather than
    // add to them.
    std::vector<std::filesystem::path>  linkLibraryDirs;
    std::vector<std::string>            libraries;
    // `frameworks` is the third per-target runtime key (#622 A2). It is the
    // one Mach-O key that names a platform library, and iOS and macOS do not
    // share those names: `AppKit` is absent from the iOS SDK and `UIKit` from
    // the macOS one. Appended after the top-level list, rendered only on
    // Mach-O, exactly as `libraries` is handled.
    std::vector<std::string>            frameworks;
    // Per target because two builds of one triple, of two C++ libraries, put
    // files of one name into two directories (SPEC-014 §4.8): one list for
    // every target would load whichever comes first.
    std::vector<std::filesystem::path>  runtimeSearchDirs;
    // `[target.<sel>.abi]` -- graph-wide ABI switches as typed members. See
    // BuildConfig::abiThreads for what the value does and where it applies.
    bool                                abiThreads = false;
    bool                                abiThreadsDeclared = false;
    // `[target.<sel>.abi] exceptions` -- see BuildConfig::abiExceptions.
    bool                                abiExceptions = false;
    bool                                abiExceptionsDeclared = false;
    std::string                         abiExceptionsModel;
    // `[target.<sel>.abi] longjmp` -- see BuildConfig::abiLongjmpModel.
    bool                                abiLongjmpDeclared = false;
    std::string                         abiLongjmpModel;
    // `[target.<sel>.build] dialect_cxxflags` -- a GRAPH-WIDE switch under a
    // target condition (issue #717, design 2026-09-27 §6). Like `abiThreads`/
    // `abiExceptions` above, only the ROOT's value is rendered; unlike them it
    // is ADDITIVE rather than scalar, so there is no "declared" pair -- an
    // absent section contributes nothing, exactly as an absent entry in a list
    // does everywhere else.
    //
    // Deliberately NOT a member of `inputs` (BuildInputs): that type is the
    // additive, PER-PACKAGE surface a condition may carry (types.cppm's
    // BuildInputs comment), and this key is graph-wide -- a dependency's own
    // conditional row must reach no command, the same rule its unconditional
    // `[build] dialect_cxxflags` already follows. Recorded here for EVERY
    // package (merge_conditional_config runs for each one), and merged into
    // `BuildConfig::dialectCxxflags` -- the one variable every consumer (the
    // scan, the std BMI prebuild, every TU, the fingerprint) already reads --
    // only for the package that is the root of this build.
    std::vector<std::string>            dialectCxxflags;
    // `[target.<sel>] requires_abi = { ... }` -- design 2026-09-12 (the UI
    // framework record) section 2.6, A6: a requirement can sit on the target
    // axis, because the sources it gates (`[target.<sel>.build] sources`) are
    // selected by this SAME predicate. No "declared" pair: a requirement is a
    // union (this selector asks, or it does not), so `false` carries nothing
    // a plain absence would not -- unlike `abi`'s value, which the root
    // renders and where `false` overrides an outer `true`.
    bool                                requiresAbiThreads = false;
    bool                                requiresAbiExceptions = false;
    // `[target.<sel>] requires = [...]` (design 2026-10-26 §6.3): the
    // target-axis form of `[package] requires`, its public and private
    // entries apart; unioned in by `merge_conditional_config`.
    std::vector<std::string>            requires_;
    std::vector<std::string>            privateRequires;
    // `[target.<sel>.feature-requires-abi] <feature> = { ... }` -- the
    // per-feature form of the same requirement, on the target axis. Named
    // after `feature-deps`/`feature-xlings` below, the two existing
    // per-target-per-feature tables (SPEC-004 section 4; #359).
    std::map<std::string, bool>        featureRequiresAbiThreads;
    std::map<std::string, bool>        featureRequiresAbiExceptions;
    // Conditional dependencies (Phase 1b): merged into the corresponding
    // manifest maps in prepare_build when the predicate matches the resolved
    // target — before dependency resolution, so they resolve like any dep.
    std::map<std::string, DependencySpec> dependencies;
    std::map<std::string, DependencySpec> devDependencies;
    std::map<std::string, DependencySpec> buildDependencies;
    // #359: `[target.<sel>.feature-deps.<feature>]`. The conditional channel
    // carried three of the four dependency maps and silently lacked the
    // fourth, which is the exact failure this struct's `BuildInputs` comment
    // above describes for #258 — the conditional reader kept its own subset of
    // the keys and fell behind without anyone noticing.
    //
    // It is load-bearing for build-time provisions: a library that declares a
    // host tool behind a feature (`grpc`'s `codegen` pulling protoc) has no
    // other way to say "not on this platform", and an unconditional
    // declaration turns an unsupported platform into a hard error raised from
    // inside the LIBRARY's manifest, which its user cannot work around.
    std::map<std::string, std::map<std::string, DependencySpec>> featureDeps;
    // `[target.<sel>.defines.<MACRO>]` rewrites `default`, `min` and `max`
    // of an assignable macro (design 2026-12-08). `type`, `suffix`, `scope`
    // and `values` belong to the declaration and are refused when a condition
    // writes them. Applied with the other rows of this selector.
    struct DefineBoundPatch {
        bool         hasDefault = false;
        DefineValue  defaultValue;
        bool         hasMin = false;
        bool         hasMax = false;
        std::int64_t min = 0;
        std::int64_t max = 0;
    };
    std::map<std::string, DefineBoundPatch> definePatches;
    // `[target.<sel>.feature-mutex-groups.<group>]` (or `.<gate>.<group>`)
    // rewrites `default` of a declared feature mutex group only.
    struct FeatureMutexGroupPatch {
        bool        hasDefault = false;
        std::string defaultMember;
    };
    std::map<std::string, FeatureMutexGroupPatch> featureMutexGroupPatches;
    // `[target.<sel>.package.metadata]`: what the package states of itself for
    // this target alone, by the name of its reader.
    PackageMetadata                     packageMetadata;
    // `[target.<sel>.targets.<name>] kind` -- the per-row form of
    // `[targets.<name>] kind`, for a library target the package declares
    // unconditionally and only between the two library forms (`Library`,
    // `SharedLibrary`). Keyed by target name. A framework that is linked
    // statically on the desktop rows and must be one shared copy on Android
    // states that once, in its own manifest, and every consumer keeps a
    // single unconditional dependency line.
    std::map<std::string, RowTargetKind> targetKinds;
    // SPEC-004 §4: `[target.<sel>.xlings…]` — the TARGET axis of the tool plane.
    //
    // THE WHOLE TYPE, NOT A HAND-PICKED SUBSET, for the reason `inputs` above
    // carries `BuildInputs`: a conditional reader that keeps its own list of
    // the fields falls behind and nobody notices. #258 and #359 are both that
    // failure, and this is the third section to get the treatment.
    //
    // WHY A SECOND AXIS EXISTS AT ALL. Top-level `[xlings]` resolves its
    // platform-keyed values against the HOST, which is correct for a tool that
    // has to execute on the build machine (`xim:dpcpp`, `xim:shaderc`).  It is
    // wrong for an input the device compiler compiles AGAINST (`xim:glibc`,
    // `xim:linux-headers`): that follows the target. The two coincide on a
    // non-cross build, which is why the difference was invisible until a rule
    // package had to name a C library.
    //
    // `subos` is deliberately NOT settable here and is rejected at parse: it
    // names the project's environment, which is one per project rather than
    // one per target.
    XlingsConfig                        xlings;

    // Does this block say anything at all?
    //
    // DEFINED HERE, BESIDE THE FIELDS, AND THAT IS THE POINT. Two parsers —
    // mcpp.toml and the xpkg descriptor — decide whether to record a block by
    // asking this question, and both used to answer it with a hand-written
    // disjunction over the fields they happened to know. `libraries` and
    // `linkLibraryDirs` were added to this struct without being added to either
    // list, so a predicate carrying ONLY a `[target.<pred>.runtime]` table was
    // parsed, populated and then dropped. Adding one unrelated `defines` entry
    // under the same predicate made it work, which is what a reader would have
    // to discover to explain the behaviour.
    //
    // That is the third time this struct has been read by a list that fell
    // behind it: see the `BuildInputs` note above for #258 and the
    // `featureDeps` note for #359, both of which end with the same sentence.
    // #258 was repaired structurally, by carrying a whole type so the set could
    // not drift; #359 was repaired by adding the missing member to the list.
    // This is #258's medicine: a field added below and forgotten here is a
    // question asked at the point where the field is written, instead of in two
    // files that do not mention each other.
};

// The same question for a whole conditional block, and a free function for the
// same reason `is_empty(BuildInputs)` is one.
inline bool is_empty(const ConditionalConfig& c) {
    return is_empty(c.inputs) && c.linkLibraryDirs.empty() && c.libraries.empty()
        && c.frameworks.empty() && c.runtimeSearchDirs.empty()
        && c.dependencies.empty() && c.devDependencies.empty()
        && c.buildDependencies.empty() && c.featureDeps.empty()
        && c.targetKinds.empty()
        && c.xlings.empty() && c.xlings.overrides.empty()
        && !c.abiThreadsDeclared && !c.abiExceptionsDeclared && !c.abiLongjmpDeclared
        && !c.requiresAbiThreads && !c.requiresAbiExceptions
        && c.requires_.empty() && c.privateRequires.empty()
        && c.featureRequiresAbiThreads.empty() && c.featureRequiresAbiExceptions.empty()
        // #717: `dialect_cxxflags` is a member of ConditionalConfig, not of
        // `c.inputs` (BuildInputs), so `is_empty(c.inputs)` above does not see
        // it -- a section carrying only this key would otherwise be dropped
        // before it is ever evaluated, the same failure #296 was filed for.
        && c.dialectCxxflags.empty()
        // mcpp#942: a section that only selects test programs.
        && c.testDiscover.empty() && c.testFiles.empty()
        // A condition that only rewrites an assignable macro's bounds or a
        // feature mutex group's default.
        && c.definePatches.empty()
        && c.featureMutexGroupPatches.empty()
        && c.packageMetadata.empty();
}

// `[lib]` — library "root" interface convention.
//
// Convention-over-configuration: a library package's primary module
// interface lives at `src/<package-tail>.cppm`, where `<package-tail>` is
// the last dotted segment of `[package].name` (e.g. `mcpplibs.tinyhttps`
// → `src/tinyhttps.cppm`). That file declares `export module
// <full-package-name>;` and re-exports the public partitions. The lib
// root then drives:
//   * `[modules].exports` default (the lib root's module = the only
//     externally-visible base module),
//   * `mcpp publish` xpkg generation (consumer just `import <name>;`),
//   * downstream tooling (docs / explain) entry point.
//
// Override the convention with `[lib].path = "src/foo.cppm"` (cargo-style)
// — the file must still `export module <package-name>;` (no partition).
//
// Lib-root is only meaningful for projects that ship a `kind = "lib"`
// target. Pure-binary projects (mcpp itself, scaffolded `mcpp new`)
// don't trigger any lib-root checks.
struct LibConfig {
    std::filesystem::path               path;          // explicit override; empty = use convention
};

// `[pack]` — `mcpp pack` configuration. See docs/10-pack-and-release.md.
//
// `default_mode` picks the mode when the user runs bare `mcpp pack` (no
// `--mode` flag), as `--mode` names it (SPEC-014 §1):
//   "system"                            — the machine provides the libraries
//   "vendored" (alias "bundle-project") — the project's libraries travel (default)
//   "self-contained" (alias "bundle-all") — the machine provides nothing
//   "static"                            — `--linkage static --mode self-contained"
struct PackConfig {
    std::string                         defaultMode;   // empty → "bundle-project"
    // THERE IS DELIBERATELY NO `[pack] profile`. Which profile `mcpp pack`
    // builds with is `--profile` > `[build] default-profile` > "release" —
    // packaging only changes the LAST step (from "dev"), because a fourth
    // precedence level would have to be resolved before `prepare_build` runs
    // and this manifest is what `prepare_build` produces.
    // Strip the SHIPPED artifacts (not a link-time `-s`; see mcpp.pack.strip).
    // Tri-state: unset = the default (strip), which is what a published binary
    // wants. `false` ships the artifact exactly as built.
    std::optional<bool>                 strip;
    // Where the separated `*.debug` files go, package-root-relative or
    // absolute. Empty = do not separate, which is the default: most publishers
    // do not ship a debug package, and writing one by default would double the
    // output of every `mcpp pack`.
    std::string                         debugSymbols;
    std::vector<std::string>            include;       // extra files/globs to ship
    std::vector<std::string>            exclude;       // patterns to drop from include
    // Mode C overrides — let the user expand or contract the PEP 600
    // skip list when their target distros differ from the default
    // assumption ("modern desktop Linux").
    std::vector<std::string>            alsoSkip;      // libs to ALSO skip on top of PEP 600
    std::vector<std::string>            forceBundle;   // libs to bundle even if PEP 600 says skip
    // The three axes' project defaults (SPEC-014 §1): `linkage` ("static",
    // "shared", or both for a library), `format` (the package formats, as `--pkg-format` names them:
    // a string, or a list of containers of one staged tree), `compress`
    // (`<algorithm>[:<level>]`, as `--compress` takes it), `systems` (as
    // `--systems` names them). Empty: unstated.
    std::vector<std::string>            linkage;
    std::vector<std::string>            format;
    std::string                         compress;
    std::vector<std::string>            systems;
    // The signer (SPEC-014 §4): an argv run on each program, image and library
    // of the staged tree, and on a single file, before the container is
    // written; `{}` is the file.
    std::vector<std::string>            sign;
    // `[pack] universal`, read only to answer it (COMPAT(pack-universal)):
    // `true` is refused with `[pack] targets = ["openkal"]`, `false` is said
    // and ignored (design 2026-10-29 §13.2). A pack's targets are its legs.
    std::optional<bool>                 universal;
    // The targets `mcpp pack` acts on when the command names none (SPEC-015
    // §3.3): targets and target sets, as `--target` takes them (`openkal`,
    // `x86_64-linux-musl`). Empty: unstated, the build's target.
    std::vector<std::string>            targets;
    // The toolchains a library is packed with, one leg per target and
    // toolchain, and the features it is packed with; `--toolchain` and
    // `--features` state over them.
    std::vector<std::string>            toolchains;
    std::vector<std::string>            features;
    // The descriptions a library package carries for build systems other
    // than mcpp (design 2026-11-27 §3.12.2 one): "pkg-config" and "cps".
    // Unset: both; an empty list: none.
    std::optional<std::vector<std::string>> descriptions;
};

// `[workspace]` — multi-package workspace support (0.0.11+).
//
// A workspace root mcpp.toml declares member packages. Members share
// a unified lock file, target directory, and can inherit dependency
// versions via `.workspace = true`.
//
// Virtual workspace (no [package]): pure management node.
// Rooted workspace ([package] + [workspace]): root is also a package.
// THE MERGE DISCIPLINE, STATED ONCE.
//
// Four keys were inherited before these tables existed — `[toolchain]`,
// `[target.<triple>]`, `[indices]` and `[workspace.dependencies]` — under three
// different rules, none of them written down. That is how the fifth key gets
// whichever rule its author happened to read. The rule for everything here:
//
//   SCALARS   the member wins when it DECLARED the key; otherwise the
//             workspace value applies. "Declared" is a fact the parser
//             records, not a comparison against a default — see
//             Package::standardDeclared for why the difference is load-bearing.
//
//   VECTORS   append, workspace first. A member adds to the shared set rather
//             than restating it, and the workspace flag comes first so a
//             member's flag can override it on the command line where later
//             wins. A member that needs to NOT have a workspace flag is a
//             signal the flag was declared at the wrong altitude.
//
//   DEPENDENCIES keep their explicit `x.workspace = true` opt-in, and that
//             exception is deliberate rather than historical: a dependency is
//             an EDGE in the resolution graph, and inheriting edges implicitly
//             would change what a member resolves without the member's manifest
//             naming it.
//
// Implicit-if-absent rather than cargo's per-key `x.workspace = true` for
// package and build keys, because the drift this exists to remove is a member
// that FORGOT to opt in. Making inheritance the default makes drift the thing
// you have to ask for.
//
// NOT EVERY KEY IS INHERITABLE. `[build] allow_host_libs` turns a correctness
// gate off; a workspace root setting it once would disable that gate for every
// member, including members added later by someone who never read the root
// manifest. Keys that describe HOW TO BUILD are inheritable; keys that describe
// WHICH SAFETY CHECK NOT TO RUN stay with the package whose artifact it is.
struct WorkspaceInherited {
    // `[workspace.package]` — the subset that is meaningful to share. `name` is
    // deliberately absent: two members cannot have one name, and a workspace
    // that could set it would be describing a single package.
    std::string              standard;
    bool                     standardDeclared = false;
    std::string              version;
    std::string              license;
    std::string              description;
    std::string              repo;
    std::vector<std::string> authors;
    std::string              mcppFloor;     // `[workspace.package] mcpp`, as `Package::mcppFloor`
    // `[workspace.build]` — the INHERITABLE SUBSET of `[build]`, and the subset
    // is a stated list rather than "whatever [build] happens to carry". A key
    // that is not in it is refused at parse time with the reason, because
    // silently ignoring a key in a table whose whole purpose is propagation is
    // the failure this table exists to remove.
    BuildConfig              build;
    bool                     buildPresent = false;

    // `[workspace.toolchain]`, `[workspace.indices]`, `[workspace.profile.*]`,
    // `[workspace.target.<sel>]` and `[workspace.xlings]` are not here: they
    // are read by the same reader as the tables they mirror, into
    // `WorkspaceConfig::layer` (SPEC-004 §9.10, rule W2).
};

// THE INHERITABLE SUBSET OF `[build]`, STATED ONCE.
//
// The parser reads `[workspace.build]` by iterating this table, derives its
// known-key check and its error text from it, and `mcpp publish` writes the
// inherited values back under the same keys. The set used to be written four
// times (the assignments, the known-key list, the error message and the
// usage chapter), and a key added to one of them was refused by another:
// `ios_deployment_target` was parsed and inherited but not known (#690, F3).
// A row pairs the TOML key, which is the same under `[build]` and
// `[workspace.build]`, with the `BuildConfig` member it fills.
struct WorkspaceBuildKey {
    std::string_view key;
    std::variant<std::vector<std::string> BuildConfig::*,
                 std::vector<std::filesystem::path> BuildConfig::*,
                 std::string BuildConfig::*> field;
};

inline constexpr std::array<WorkspaceBuildKey, 15> kWorkspaceBuildKeys{{
    {"cflags",                  &BuildConfig::cflags},
    {"cxxflags",                &BuildConfig::cxxflags},
    {"ldflags",                 &BuildConfig::ldflags},
    {"defines",                 &BuildConfig::defines},
    {"dialect_cxxflags",        &BuildConfig::dialectCxxflags},
    {"include_dirs",            &BuildConfig::includeDirs},
    {"include_dirs_after",      &BuildConfig::includeDirsAfter},
    {"private_include_dirs",    &BuildConfig::privateIncludeDirs},
    {"c_standard",              &BuildConfig::cStandard},
    {"linkage",                 &BuildConfig::linkage},
    {"target",                  &BuildConfig::target},
    {"cxx_runtime",             &BuildConfig::cxxRuntime},
    {"dependency_linkage",      &BuildConfig::dependencyLinkage},
    {"macos_deployment_target", &BuildConfig::macosDeploymentTarget},
    {"ios_deployment_target",   &BuildConfig::iosDeploymentTarget},
}};

struct WorkspaceConfig {
    std::vector<std::string>                            members;       // relative paths to member dirs
    std::vector<std::string>                            exclude;       // paths to exclude
    std::map<std::string, DependencySpec>               dependencies;  // [workspace.dependencies]
    WorkspaceInherited                                  inherited;     // [workspace.package|build]
    bool                                                present = false;

    // The `[workspace.X]` tables the root writes (`toolchain`, `indices`,
    // `profile`, `target`, `xlings`); what they say is `Manifest::layer`.
    std::vector<std::string>                            layerTables;
};

// `[hooks]` — project build lifecycle commands (#496).
//
// The commands are host-shell strings written by the project author, run by
// `mcpp build` around the build it performs. See docs/04-mcpp-toml.md §2.16.
//
// ONLY THE ROOT PROJECT'S HOOKS ARE EVER RUN. Every manifest mcpp parses
// carries this field, including a DEPENDENCY's — and `mcpp build` reaches the
// invoker (mcpp.hooks) with the root project's manifest alone. A dependency
// that declares hooks is inert by construction, which is the only reason
// `mcpp add` of a third-party package does not become "run their shell
// command on my next build". Anything that adds a second call site inherits
// that responsibility.
// One event's command. Spelled either as a bare string or as a table — the
// same string-or-table shape `[dependencies]` and `[resources].version-info`
// already use, so it adds no parsing semantics.
struct HookCommand {
    std::string cmd;
    // Per-event override of the table's `timeout_seconds`. 0 = inherit. Only
    // meaningful for a self-closing interval; see below.
    int         timeoutSeconds = 0;
    // Restart the command if it exits before its interval closes. Only
    // `during_build` has an interval that can outlast a run, so this is
    // REJECTED on the other events rather than accepted and ignored.
    bool        loop           = false;

    bool empty() const { return cmd.empty(); }
};

// A hook is a command mcpp OWNS FOR AN INTERVAL; the event names the interval.
//
//   build_start / build_finished / build_failed   opens at the event,
//                                                 closes when the command exits
//   during_build                                  opens before the build,
//                                                 closes after it
//
// The first three are SELF-CLOSING, and "synchronous" is not a separate mode —
// it is what an interval closed by the command itself looks like. Everything
// that reads as a special case for `during_build` falls out of that one
// difference instead of being declared: `timeout_seconds` bounds one run and
// so does not apply where the build already bounds it; `loop` restarts a
// command that ended before its interval did, which a self-closing interval
// makes impossible.
//
// See .agents/docs/2026-08-30-project-build-hooks-owned-intervals.md.
struct Hooks {
    HookCommand buildStart;
    HookCommand buildFailed;
    HookCommand buildFinished;
    HookCommand duringBuild;

    int         timeoutSeconds = 10;   // default for one run of a hook command
    bool        enabled        = true; // whole table

    // EXPERIMENTAL: FALSE, AND CURRENTLY THE ONLY VALUE.
    //
    // The key means "a hook failure fails the build". While `[hooks]` is
    // experimental it does not get to decide that: a hook that fails is
    // reported as a warning and the build keeps whatever result it earned on
    // its own. `side_effect = true` is REJECTED by the parser rather than
    // accepted and ignored — a project that believes its build is gated on a
    // notifier, and is not, has been told something false.
    //
    // The mechanism below it is intact and is what the key will switch on when
    // the feature graduates; the parser check is the whole of the gate, so
    // removing it is the whole of the change.
    bool        sideEffect     = false;

    // "This project has work for `mcpp build` to do." Distinct from `enabled`:
    // a table that only sets policy keys declares no command, and must leave
    // the build path it would otherwise divert (the fast path) untouched.
    bool active() const {
        return enabled && !(buildStart.empty() && buildFailed.empty()
                            && buildFinished.empty() && duringBuild.empty());
    }

    // The bound on one run of `c`. The per-event value wins; 0 means it was
    // not given, which is what makes "inherit" expressible at all.
    int timeout_for(const HookCommand& c) const {
        return c.timeoutSeconds > 0 ? c.timeoutSeconds : timeoutSeconds;
    }
};

// [profile.<name>] — bundled build settings (opt level, debug, lto, strip).
struct Profile {
    std::string optLevel = "2";
    bool        debug    = false;
    // `debug = "lines"` (2026-11-12 §17, W5): debug information, the line
    // tables alone. `debugWritten` is a string as the table wrote it, which
    // prepare refuses unless it is "lines".
    bool        debugLines = false;
    std::string debugWritten;
    bool        lto      = false;
    bool        strip    = false;
    // Which scalars the table WROTE: a profile inherited from the workspace
    // layer is merged key by key (W3), and "the member did not write `opt`"
    // cannot be read off a default of "2".
    bool        optDeclared   = false;
    bool        debugDeclared = false;
    bool        ltoDeclared   = false;
    bool        stripDeclared = false;
    // `ndebug` and `trim_paths` (design 2026-10-23 §15.3-§15.4). Their
    // defaults depend on the profile's NAME -- on for `release` and `dist`,
    // off for `dev` and `debug` -- so "not written" is kept apart from
    // either value and the default is applied where the name is known.
    bool        ndebug           = false;
    bool        ndebugDeclared   = false;
    bool        trimPaths        = false;
    bool        trimPathsDeclared = false;
    // `bmi_cutoff` (mcpp#946): "ignore-locations" or "exact", as written.
    std::string bmiCutoff;
    bool        bmiCutoffDeclared = false;
    // `split_debuginfo` (design 2026-10-31 §4.1): "unpacked" leaves the
    // debug information of the units compiled in the build directory beside
    // their objects, "off" puts it in the artifact. Default by the profile's
    // name, as `trim_paths`: unpacked for `dev` and `debug`.
    std::string splitDebuginfo;
    bool        splitDebuginfoDeclared = false;
    // `dependency_linkage`, per profile (#519).
    //
    // DECLARED-OR-NOT IS LOAD-BEARING, and that is why there are two members
    // rather than one: resolving a profile REPLACES the whole struct with the
    // declared one, so a plain value alone would make `[profile.dev] opt = 0`
    // silently reset a `[build] dependency_linkage = "shared"` back to the
    // field default. Not declared means "whatever [build] said".
    //
    // TWO MEMBERS AND NOT AN `std::optional<std::string>`, for exactly the
    // reason `TargetEntry::sysroot` gives above, and this was the last member
    // in the module still shaped the way that note forbids. An
    // `std::optional<std::string>` DATA MEMBER of an exported struct forces
    // this module's interface to materialise that specialisation's
    // special-member machinery, and under clang with the MSVC standard library
    // it does not compile:
    //
    //     optional:262: error: no matching constructor for initialization of
    //     '_SMF_control<_Optional_construct_base<basic_string<char,...>>, ...>'
    //
    // reached through `Manifest` -> `std::map<std::string, Profile>` ->
    // `Profile`. The error names whichever translation unit happens to copy a
    // Manifest -- `tests/unit/test_modgraph.cpp` is one -- and says nothing
    // about the member that caused it.
    std::string dependencyLinkage;
    bool        dependencyLinkageDeclared = false;
    // `dependency_debug` (design 2026-11-20 §5.15): the debug information of
    // the dependencies from the store and git, `true`, `false` or `"lines"`,
    // as written ("true"/"false" for a boolean). Not written: "lines" for
    // `dev` and `debug`, else the profile's `debug`.
    std::string dependencyDebug;
    bool        dependencyDebugDeclared = false;
    // Passthrough escape hatch (fixed keys, open values — I6 completeness).
    // `cflags` and `cxxflags` are root-position words: they reach the units of
    // the build's roots (the root package, the selected members), as `[build]
    // cflags` does (SPEC-004 §9). `ldflags` reaches every image.
    std::vector<std::string> cflags;
    std::vector<std::string> cxxflags;
    std::vector<std::string> ldflags;
    // The graph-wide words of the profile (mcpp#1025): `[build]
    // dialect_cxxflags`'s meaning and reach -- the standard library module,
    // the scan and every C++ unit of the graph -- after `[build]`'s own.
    std::vector<std::string> dialectCxxflags;
};

struct Manifest {
    std::filesystem::path       sourcePath;    // mcpp.toml's filesystem path

    // Unknown top-level keys silently skipped while synthesizing from an
    // xpkg mcpp segment — surfaced as warnings by `mcpp xpkg parse` so
    // schema evolution is loud in lint instead of invisible.
    std::vector<std::string>    xpkgUnknownKeys;

    // CAPABILITY NAMES INSIDE THE RESERVED `mcpp:` PREFIX THAT THIS ENGINE
    // DOES NOT KNOW, AND WHY THEY ARE RECORDED RATHER THAN REFUSED HERE.
    //
    // The reserved prefix is a closed set so that a misspelled layer name is an
    // error instead of a silently disabled behaviour. Refusing at PARSE time
    // made the set closed in a second, unintended sense: a package declaring a
    // layer added after the reader was released failed to load AT ALL, so the
    // vocabulary could never be extended by a published package.
    //
    // Measured 2026-08-24, `openkal-llvm-runtime` declaring the newly named
    // compiler-runtime layer, read by the release before it:
    //
    //   error: dependency 'openkal-llvm-runtime': mcpp.toml: error:
    //          `provides = ["mcpp:compiler-runtime=compiler-rt"]` names no
    //          capability mcpp knows.
    //
    // Whose manifest it is decides the answer. A name in the ROOT project's own
    // manifest is the author's to fix and they are looking at the build — an
    // error. A name in a DEPENDENCY's manifest was written against a newer
    // engine, and the correct response is to ignore the layer and say so, which
    // is what this engine already does for every other unknown key.
    std::vector<std::string>    unknownCapabilities;

    Package                     package;
    Language                    language;
    Modules                     modules;
    std::vector<Target>         targets;

    // version-string keyed dependencies (M2 short form only).
    std::map<std::string, DependencySpec> dependencies;
    std::map<std::string, DependencySpec> devDependencies;
    std::map<std::string, DependencySpec> buildDependencies;   // host-side tools (M5+ behavior)

    Toolchain                   toolchain;     // optional; empty == fallback
    BuildConfig                 buildConfig;
    // `[defines.<MACRO>]` (design 2026-12-08, mcpp 2026.12.9.1): a finite set
    // of macros a consumer may assign. The key is the macro name. Fixed
    // macros stay in `[build] defines`. `defineOwnerErrors` are declarations
    // the owner wrote that this engine refuses; the build records
    // `define-owner` from them.
    struct AssignableDefine {
        std::string              type;                 // integer | string | enum
        std::string              scope = "interface";  // interface | private
        std::string              suffix;
        std::vector<std::string> values;
        DefineValue              defaultValue;
        bool                     hasMin = false;
        bool                     hasMax = false;
        std::int64_t             min = 0;
        std::int64_t             max = 0;
    };
    std::map<std::string, AssignableDefine> assignableDefines;
    std::vector<std::string>                defineOwnerErrors;
    // `[feature-mutex-groups.<group>]` and `[feature-mutex-groups.<gate>.<group>]`:
    // mutually exclusive feature groups owned by this package. Keyed by
    // canonical group id (`<group>` or `<gate>.<group>`).
    struct FeatureMutexGroup {
        std::string              name;
        std::string              gate;           // empty if ungated
        std::vector<std::string> members;
        std::string              defaultMember;
        bool                     hasDefault = false;
        bool                     required   = false;
    };
    std::map<std::string, FeatureMutexGroup> featureMutexGroups;
    std::vector<std::string>                 featureMutexGroupOwnerErrors;
    // Root-only `[decisions."<pkg>"]` fallback for deep transitive packages.
    struct PackageDecision {
        std::string              namespace_;
        std::string              shortName;
        std::vector<std::string> features;
        std::string              declaredIn;
    };
    std::map<std::string, PackageDecision>   decisions;
    Resources                   resources;          // [resources] (mcpp#365)
    RuntimeConfig               runtimeConfig;
    XlingsConfig                xlings;             // [xlings] build environment (L-1)
    Hooks                       hooks;              // [hooks] lifecycle commands (#496)
    // `[test] discover`: the globs whose every match is one test program, in
    // the vocabulary of `[build] sources` (a leading `!` excludes). A test's
    // name is its path relative to the fixed prefix of the first glob that
    // matched it. Not declared means `["tests/**/*.cpp"]`; declared and empty
    // means no test is discovered (#634 A5). Two members rather than an
    // optional vector, for the reason `TargetEntry::sysrootDeclared` records.
    std::vector<std::string>    testDiscover;
    bool                        testDiscoverDeclared = false;
    // `[test] files` (design 2026-11-16 §5.2): the files the working directory
    // of each test program holds, in the entry grammar of `[runtime] deploy`;
    // `to` and `name` are relative to that directory.
    std::vector<DeployEntry>    testFiles;
    // `[test] features` (mcpp#941): the features the package's own test build
    // turns on, beside its defaults and `--features`. The tests are a consumer
    // of the package, and this is that consumer's request: it is resolved in
    // the test build alone, as a dev-dependency is, and no other consumer of
    // the package sees it. Each name is a feature `[features]` declares.
    std::vector<std::string>    testFeatures;
    // `[test] windows_code_page`: the ANSI code page of every discovered test
    // program on Windows, in the vocabulary of the target key of the same
    // name. Empty is `legacy`, the system's code page.
    std::string                 testWindowsCodePage;
    // `[test] windows_long_paths`: the same for every discovered test program.
    std::optional<bool>         testWindowsLongPaths;
    // `[test] main = { from = "<dependency>/<entry>" }` and `[test] start`
    // (design 2026-10-26 §24.4 item 6): the beginning every discovered test
    // program takes from a dependency's entry target, the test file then
    // being an ordinary translation unit of it, and the symbol each test
    // image is entered at.
    std::string                 testMainFrom;
    std::string                 testStart;
    // `[test] programs`: "file" (a test program per discovered file) or
    // "directory" (the files of one directory below a discover glob's fixed
    // directory are one program, named by the directory). Empty: "file".
    std::string                 testPrograms;
    // `[test] link` (design 2026-11-09 §17.2): "used" (the default) -- the
    // linker keeps what a test reaches (`--gc-sections`, `-dead_strip`), so a
    // test of one module does not carry the package's every function --, or
    // "objects", every object whole.
    std::string                 testLink;
    // `[test] split` (design 2026-11-09 §17.3): how a test program that speaks
    // the protocol is run -- "file" (the default: a process per file of its
    // cases), "case" (a process per case) or "none" (one process).
    std::string                 testSplit;
    // `[test] store` (design 2026-11-09 §17.3): the directory `mcpp test`
    // writes its runs to in the mtest store's form (mtest P12), relative to the
    // project; empty: `target/mtest`; "none": no store.
    std::string                 testStore;
    // Set once a workspace root's own package has received `[workspace.package]`
    // and `[workspace.build]` (`mcpp::project::inherit_as_root_package`). The
    // manifest is read on two paths before it is planned, and an appended
    // vector must be appended once.
    bool                        inheritedAsRootPackage = false;
    // THE WORKSPACE LAYER: what `[workspace.toolchain]`, `[workspace.indices]`,
    // `[workspace.profile.<name>]`, `[workspace.target.<sel>]` (with its
    // `.build`, `.abi`, `.runtime` and `.xlings` subtables) and
    // `[workspace.xlings]` say to every member (SPEC-004 §9.10, W1-W3). Set
    // on a workspace root only; `workspace.layerTables` names the tables.
    //
    // Read by the reader of the tables they mirror -- the document under
    // `workspace.` is a manifest of its own, without `[package]` -- so the
    // keys, subtables and selectors of `[workspace.X]` are those of `X` by
    // construction, not by a second list. Null when none of them is written.
    // A workspace root without `[package]` that writes one of them also at
    // the root position is refused for that table.
    std::shared_ptr<const Manifest> layer;
    // W7: the package tables a workspace root WITHOUT `[package]` wrote
    // (`[build]`, `[targets]`, `[dependencies]`, ...). They act on no
    // package there; the parser records them, the loader warns (`--strict`:
    // refuses). Empty for every other manifest.
    std::vector<std::string>    virtualRootPackageTables;
    std::vector<ConditionalConfig> conditionalConfigs;  // [target.'cfg(...)'.build], deferred
    std::map<std::string, Profile> profiles;   // [profile.<name>]
    // [features] — feature name → implied features ("default" = default set).
    std::map<std::string, std::vector<std::string>> featuresMap;

    // Feature System v2 Stage 3 — capabilities (provides/requires). A capability
    // is just a shared string. A package satisfies one via package-level
    // `provides` or via a feature's `provides`; a feature `requires` an abstract
    // capability instead of a concrete package, and the resolver binds exactly
    // one provider from the graph. See
    // .agents/docs/2026-06-29-feature-capability-model-design.md.
    std::vector<std::string>                        provides;        // package-level
    // [package] requires — the symmetric half of `provides`, and the only way
    // the layering rule can be enforced without a product name in the engine.
    //
    // A C++ runtime built from libc++'s sources is compiled, and its module,
    // by clang; gcc cannot consume it. That fact belongs to the package:
    //
    //     requires = ["mcpp:compiler=llvm"]
    //
    // The engine then checks a relation it can state generically — the named
    // layer must resolve to the named implementation — and reports a mismatch
    // by naming both, which a hardcoded table could not do for a family it had
    // never heard of.
    //
    // Names outside the `mcpp:` prefix are the feature system's and pass
    // through untouched, exactly as they do in `provides`.
    // The spelling is `requires_` because `requires` is a keyword.
    std::vector<std::string>                        requires_;
    // `requires = [{ layer = "mcpp:c++-abi=<impl>", visibility = "private" }]`
    // (design 2026-10-26 §6.3, D20): a requirement that holds for THIS
    // package's own code and stops at its boundary. Where the graph's C++
    // layer is another implementation, the package's runtime is an island
    // behind a C interface -- accepted only where the engine can verify the
    // island conditions (SPEC-002). `private` is accepted for `mcpp:c++-abi`
    // alone: one image has one C library (openkal's boundary). Unioned from
    // `[package]` and every matching `[target.<sel>]`, as `requires_` is.
    std::vector<std::string>                        privateRequires;
    // `[package] observes = ["mcpp:kernel-abi"]` (2026.12.13.1): the layers whose
    // provider this package's build program is told of, with nothing required of
    // it. A specification describes the build it is part of (openkal's
    // `openkal.buildinfo`) and is built alone as well, where a requirement would
    // refuse the build: observing reads what `requires` would read, and an
    // unresolved layer reads as empty. A layer without an implementation name;
    // `mcpp:kernel-abi` is the one whose facts a build program is given.
    std::vector<std::string>                        observes;
    // `[defaults."<capability>"] <selector> = <package>` (mcpp#911 G7; SPEC-002
    // §3.6): the provider of a capability this package requires when neither
    // the graph nor the platform provides it, per target selector. The layer
    // mechanism of the platform, for any package: graph > platform > default.
    struct CapabilityDefault {
        std::string                                 capability;
        std::string                                 selector;
        mcpp::manifest::platform::PackageRef        ref;
        int                                         line = 0;
    };
    std::vector<CapabilityDefault>                  capabilityDefaults;
    // `requires_abi = { threads = true, exceptions = true }` at package
    // level, and per feature. A statement that the ARTEFACT's ABI has a
    // switch on, compared at resolution with the root's
    // `[target.<selector>.abi]`. A feature's entry counts only when that
    // feature is active.
    bool                                            requiresAbiThreads = false;
    bool                                            requiresAbiExceptions = false;
    std::map<std::string, bool>                     featureRequiresAbiThreads;
    std::map<std::string, bool>                     featureRequiresAbiExceptions;
    // The TARGET-AXIS form of the same requirement (design 2026-09-12, the UI
    // framework record, section 2.6, A6): `[target.<sel>] requires_abi =
    // {...}` and `[target.<sel>.feature-requires-abi] <f> = {...}`, unioned
    // in by `merge_conditional_config` when the selector matches the resolved
    // target. Kept apart from the two members above -- rather than folded
    // into them -- so the check that reports an unmet requirement can name
    // the SELECTOR that asked, as written, and not just "the package": each
    // vector holds the predicate text of every matching selector that
    // declared the member, in the order merge_conditional_config visited them.
    std::vector<std::string>                        targetRequiresAbiThreads;
    std::vector<std::string>                        targetRequiresAbiExceptions;
    std::map<std::string, std::vector<std::string>> targetFeatureRequiresAbiThreads;
    std::map<std::string, std::vector<std::string>> targetFeatureRequiresAbiExceptions;
    // [c-abi] — a `mcpp:c-abi=<impl>` provider's declaration of the C
    // environment it presents (design 2026-09-18 §3.2). `std::nullopt` when
    // the table is absent, which is today's behaviour unchanged. Validated at
    // parse time against `provides` — see `load()` in toml.cppm — so every
    // manifest carrying a value here is one this engine has already confirmed
    // the right to state it.
    std::optional<mcpp::targetside::CAbiDecl>       cAbiDecl;
    // [c-abi-link] names — the names this C library answers from itself
    // (SPEC-013 §9.2): a link statement of one needs no library of its own.
    std::vector<std::string>                        cAbiLinkNames;
    // [kernel-abi] — the interfaces a package PROVIDES or REQUIRES, named in
    // the vocabulary of the specification that owns the layer and never in
    // this engine's (design 2026-09-20 §5.5). Both lists are opaque strings
    // here: the only operation performed on them is a set difference, so a
    // specification may add an interface without this engine learning its
    // name.
    //
    // WHY THE ANSWER BELONGS AT RESOLUTION AND NOT IN THE PREPROCESSOR.
    // openkal SPEC 0.14 §6.2 tabulates three times at which information about
    // a capability becomes available and states that each is the EARLIEST at
    // which it exists: dependency resolution answers "may this program be
    // built against this implementation", the link answers "was an interface
    // used that the implementation does not provide", and a property word
    // answers "how does it behave within an interface it provides". A source
    // file asking `#ifdef` asks the first question during preprocessing,
    // which is earlier than the answer exists; that is why every macro-shaped
    // answer to it has had to be replaced by the next one.
    //
    // `provides-interfaces` may be stated only by a package that provides the
    // layer, the same rule `[c-abi]` follows and for the same reason.
    // `requires-interfaces` may be stated by anyone: it is a statement about
    // the package making it.
    std::vector<std::string>                        kernelAbiProvidesInterfaces;
    std::vector<std::string>                        kernelAbiRequiresInterfaces;
    // [package] c-environment = "platform" — this package's own translation
    // units compile in the triple's OWN default environment even when the
    // graph's `c-abi` declares another (design §3.4). Empty = no override, the
    // ordinary case. The only accepted value is "platform"; anything else is a
    // parse error naming the one value that exists.
    std::string                                     cEnvironment;
    // [package] exclusive — the capabilities this package claims it is the ONLY
    // provider of.
    //
    // WHY THIS IS DECLARED RATHER THAN INFERRED
    //
    // Two packages providing one capability is usually fine and sometimes the
    // point: `compat.openblas` and an MKL package both provide `blas`, and a
    // build that links one program against each is legitimate. So the engine
    // cannot refuse duplicate providers as a rule — the rule would break a case
    // this project documents.
    //
    // What it also cannot do is detect the case that is NOT fine. Two
    // implementations of one accelerator interface define the same symbols, and
    // the link then resolves every call to whichever archive the linker reached
    // first. Seeing that requires the object files, which do not exist when
    // capabilities are bound.
    //
    // So the package says it. An author who knows their library defines
    // `cublasCreate` writes:
    //
    //     provides  = ["gpu-blas"]
    //     exclusive = ["gpu-blas"]
    //
    // and two such packages in one graph are refused at binding time, naming
    // both — instead of at link time naming a symbol, or at run time naming
    // nothing at all.
    //
    // An entry that is not also in `provides` (or a feature's `provides`) is
    // a typo and is reported: claiming exclusivity over something you do not
    // provide cannot be acted on.
    std::vector<std::string>                        exclusive;
    // [package] std-module / std-module-flags — a package that IS a standard
    // library says where its `std' module source is and what that source needs
    // to compile. The build tool otherwise asks the COMPILER where std.cppm is
    // (`-print-library-module-manifest-path'), which is right whenever the
    // standard library is the compiler's own and wrong when it is a package's:
    // that source was configured for a target the compiler knows nothing about,
    // and its include path and its __config_site are the package's.
    //
    // Both are read only from a package that also provides the capability the
    // std-module gate reads; a package that says one without the other is
    // saying something about a library it does not supply.
    std::string                                     stdModule;       // relative path
    // The second module over the SAME library. A package that names
    // `std-module` and not this one offers `import std;` and not
    // `import std.compat;` — a complete answer, and better than silently
    // pairing its own `std` with the toolchain's `std.compat`.
    std::string                                     stdCompatModule;
    // (`std-module-flags` lives on BuildInputs so the cfg axis can carry it —
    //  see the member there.)
    std::map<std::string, std::vector<std::string>> featureProvides; // feature → caps
    std::map<std::string, std::vector<std::string>> featureRequires; // feature → caps
    // `[features.<f>] description` (mcpp#992): one line for a reader of the
    // package's features; absent for a feature written in the short form.
    std::map<std::string, std::string>              featureDescriptions;

    // `[features].<f>.device_extensions` — the device source extensions this feature's
    // rule compiles (mcpp 2026.9.7.1+).
    //
    // THE ENGINE EXPOSES THE CAPABILITY; THE PACKAGE SUPPLIES THE FACT. The key
    // is named after `[build] module_extensions` because it is the same shape:
    // mcpp knows what it means for a file to be a device source -- never
    // scanned, never a BMI, compiled by something mcpp does not drive -- and
    // does not know that `.cu` is CUDA. A rule package states which extensions
    // it compiles, and a consumer that activates that feature gets them
    // classified as device sources. A NEW device language therefore costs no
    // engine change, which is what `docs/20`'s "a sixth backend is a package
    // rather than an engine change" has claimed and, until this key, was not.
    //
    // NOTHING IS DERIVED FROM IT. An earlier revision also used it to ACTIVATE
    // the matching feature, so a consumer could name the package and nothing
    // else. That was withdrawn for two reasons, and neither was cost:
    //
    //   - Two packages may claim one extension. A third-party rule for `.cu`
    //     is a thing someone will write, and derivation would then have to
    //     guess or refuse, where `features = ["rules-cuda"]` has already said
    //     which one.
    //   - A manifest's job is to describe the build. A derived feature set is
    //     absent information that has to be reconstructed by running the
    //     build, which is worse for a reader and worse for anything reading the
    //     manifest as context.
    //
    // So the feature is requested by name, as every other feature is, and this
    // key answers only "what does that feature compile".
    //
    // WHICH FEATURE COMPILES AN EXTENSION IS NOT STATED SEPARATELY. It is the
    // feature the line is written on. A second key naming the rule would be the
    // same fact twice.
    std::map<std::string, std::vector<std::string>> featureDeviceExtensions;

    // `[features].<f>.rule_module` — the module a consumer's build program
    // imports to reach this feature's rule, and whose `compile()` it calls, or
    // `apply()` where the feature states no `device_extensions`.
    //
    // DECLARED RATHER THAN DISCOVERED, which is the trade this codebase already
    // makes for `mcpp::action`'s `provides`/`imports` and for
    // `[modules] scan_overrides`. The name is in the feature's own interface
    // unit and could be scanned out of it, but the program that imports it has
    // to be written BEFORE anything is compiled, and a build that had to scan a
    // dependency's sources to decide what to write would order the two the
    // wrong way round.
    //
    // Present exactly when `device_extensions` is: together they say "this
    // feature is a build rule, here is what it compiles and here is how to
    // reach it". A feature with one and not the other is refused at parse time.
    std::map<std::string, std::string> featureRuleModule;
    // `[features].<f>.tools` -- this package's own `kind = "bin"` targets that
    // the feature makes available as host tools (mcpp#709). A consumer on whose
    // behalf the feature is active receives each one as if its dependency edge
    // had written `tools = [...]`: built once for the build machine, reachable
    // from its build program through `mcpp::dep_bin`. The key moves a request a
    // package already knows it needs into the package, so a consumer that
    // enables a rule does not also have to name the rule's tools.
    std::map<std::string, std::vector<std::string>> featureTools;
    // Feature System v2 Stage 2a — dependencies activated by a feature. A dep
    // declared ONLY here is optional: pulled into the resolution worklist only
    // when its feature is active (root --features or a dep spec's features=[...]).
    // Each value is a full DependencySpec, so a feature-dep may itself request
    // features. See .agents/docs/2026-06-29-feature-optional-dependencies-s2-design.md.
    std::map<std::string, std::map<std::string, DependencySpec>> featureDeps;
    // Feature System v2 #243 — dep/feat forwarding (Cargo parity). When this
    // package's feature <featureName> is active, each <depFeature> is injected
    // into the request set for dependency <depStableKey>, so a feature can open
    // a feature OF a dependency (e.g. an opencv module package's `dnn` feature
    // forwarding `compat.opencv/dnn`). <depStableKey> shares the keyspace of
    // `featuresMap`'s siblings `dependencies` / `featureDeps` (the raw selector
    // string == resolve_dependency_selector(...).stableMapKey). Forwarding is
    // additive: it only opens more of a dep's features, never pulls the dep in
    // (that is featureDeps' job) and is unaffected by `default-features`.
    // featureName → [(depStableKey, depFeature)].
    std::map<std::string, std::vector<std::pair<std::string, std::string>>>
        featureForwards;
    // Root-only: [capabilities] cap = "provider" pins (also fed by --cap).
    std::map<std::string, std::string>              capabilityPins;
    // #355 `[tools.overrides]` — "<package>:<tool>" → absolute path to an
    // existing host binary, which mcpp uses INSTEAD of building the tool.
    //
    // The escape hatch every comparable system provides (vcpkg's
    // VCPKG_HOST_TRIPLET, CMake's LLVM_NATIVE_TOOL_DIR, Qt's QT_HOST_PATH,
    // Cargo's `target = "target"`). Without one, a user whose tool cannot be
    // built from source — or who already has the right binary — has no way
    // forward at all.
    //
    // Deliberately NOT part of the tool store key: an override is an escape
    // hatch, not a reproducible input. `mcpp doctor` reports the ones in
    // effect so a build that silently used one is still explainable.
    std::map<std::string, std::string>              toolOverrides;

    // [target.<triple>] tables — empty if user didn't declare any.
    std::map<std::string, TargetEntry> targetOverrides;

    // PLATFORMS (SPEC-013; design 2026-10-28). `platform` is a platform
    // package's own `[platform]` section, `platformDeclared` whether it has
    // one. `platformOverrides` holds the platform part of every
    // `[target.<selector>]` table, in file order (selection and per-field
    // overrides; the engine orders matching selectors by specificity), and
    // `hostPlatform` the `[host]` table: the platform of the host graph.
    mcpp::manifest::platform::Statement              platform;
    bool                                             platformDeclared = false;
    std::vector<mcpp::manifest::platform::Override>  platformOverrides;
    mcpp::manifest::platform::Override               hostPlatform;

    // [pack] — `mcpp pack` config (see docs/10-pack-and-release.md).
    PackConfig                         packConfig;

    // [lib] — library root interface convention (M5.x+).
    LibConfig                          lib;

    // [workspace] — multi-package workspace.
    WorkspaceConfig                    workspace;

    // [indices] — custom package index repositories (index-name → IndexSpec).
    std::map<std::string, mcpp::pm::IndexSpec> indices;

    // M5.0: post-parse computed/inferred state
    CppStandardConfig           cppStandard;
    bool                        usesModules    = true;   // refined by scanner
    bool                        usesImportStd  = true;   // refined by scanner
    std::vector<std::string>    inferredNotes;           // for `Inferred ...` banner
    // `targets` was inferred from the source tree (no `[targets]` table), not
    // declared. A consumer treats a package whose DECLARED targets are all
    // programs as a tool provider that contributes nothing to its own graph
    // (#649 E6); a package that declared nothing keeps the older reading, so an
    // inferred `bin` from `src/main.cpp` is not taken as that statement.
    bool                        targetsInferred = false;

    // Non-fatal schema warnings collected during parse (e.g. unsupported keys
    // under [targets.<name>]). The caller (prepare_build) prints these and, under
    // --strict, escalates them to errors — mirroring the feature/platform path.
    std::vector<std::string>    schemaWarnings;

    // The tables the text defines by a `[header]` and by dotted keys both
    // (`[dependencies.compat]` after `compat.libpng = ...` under
    // `[dependencies]`), as dotted paths. TOML 1.0 refuses the file; mcpp reads
    // it, which an older `mcpp add` relied on (mcpp#964), and reports it as
    // COMPAT(reopened-dotted-table).
    std::vector<std::string>    reopenedTables;

    // `[package.metadata]` (#647 E1), and what the target of this build adds to
    // it (`[target.<selector>.package.metadata]`, a descriptor's platform block).
    //
    // THE ENGINE DOES NOT INTERPRET IT. A table belongs to whoever reads it
    // (`[package.metadata.<name>]`), and it travels to the root build program
    // verbatim in the graph document (`mcpp::graph_file()`). A path in it is
    // resolved by that reader against the package's manifest directory, which
    // the document states beside it, because only the reader knows which
    // values are paths.
    PackageMetadata             packageMetadata;
    // `[distribution]` of a library package `mcpp pack` wrote (SPEC-014 §4.9).
    Distribution                distribution;
    // The manifest as it was before its first conditional merge, recorded by
    // `merge_conditional_config`. The merge evaluates `[target.<selector>]`
    // sections for ONE target, and a package's manifest can be needed for a
    // second one: a host-tool sub-build compiles a dependency for the host,
    // and merging the already merged manifest again applied the consumer's
    // entries and then the host's, so a flag in a matching section reached
    // the tool twice (#690, F12). Null when no merge has run.
    std::shared_ptr<const Manifest> beforeConditionalMerge;
};

struct ManifestError {
    std::string                 message;
    std::filesystem::path       file;
    std::size_t                 line   = 0;
    std::size_t                 column = 0;

    std::string format() const {
        if (line)
            return std::format("{}:{}:{}: error: {}", file.string(), line, column, message);
        return std::format("{}: error: {}", file.string(), message);
    }
};

std::expected<CppStandardConfig, std::string> normalize_cpp_standard(std::string_view raw);

// The same for a level a package may state for its own units: c++11, c++14 and c++17 as well, with
// their GNU spellings. No module is built at those.
std::expected<CppStandardConfig, std::string> normalize_package_standard(std::string_view raw);

// `standard = <raw>` of a package, or what its workspace states for it: its own level, and the
// level of its module units (`Package::ownStandard`).
std::expected<void, std::string> state_standard(Manifest& m, std::string_view raw);

// The standard as the package states it, for a reader of the package.
const std::string& stated_standard(const Package& p);

// A CppStandardConfig::level back as the value users write ("c++23"). The
// inverse of the whitelist above, so it lives next to it instead of becoming a
// second table somewhere in the build layer.
std::string cpp_standard_level_name(int level);

// The module-graph-global dialect flag set: explicit [build] dialect_cxxflags
// plus KNOWN dialect-class flags auto-promoted out of [build] cxxflags
// (they also stay per-unit there — duplication is harmless and keeps the
// mechanism explainable). Deduplicated, declaration order preserved.
std::vector<std::string> dialect_flags(const BuildConfig& bc);

// True when `flag` belongs to the known dialect-class list (changes what
// libstdc++/libc++ headers declare, or participates in BMI dialect checks).
bool is_dialect_flag(std::string_view flag);

// True when `flag` changes the language dialect the standard library BMI is
// compiled with, but is deliberately NOT auto-promoted into the graph-global
// set (`-fno-exceptions`, `-fno-rtti`, and their MSVC spellings). See the
// implementation for why the list is split in two rather than merged.
//
// Disjoint from `is_dialect_flag` by construction: a flag is promoted or it is
// recognised-and-refused, never both, so a caller cannot double-count one.
bool is_unpromoted_dialect_flag(std::string_view flag);

// The dialect-class flags present in `flags` that will NOT reach the `import
// std` BMI prebuild — the exact set that makes an importing TU fail with
// "language dialect differs". Empty when there is nothing to say.
//
// `flags` is the EFFECTIVE per-unit set, not `[build] cxxflags`: the same flag
// arrives from `[profile.<name>] cxxflags`, from `[target.<triple>.build]`, and
// from a `cfg(...)` block, and all three reach the compile line while none
// reaches the prebuild. A check that reads one table is silent on three
// spellings of one mistake.
std::vector<std::string> dialect_flags_missing_from_prebuild(
    std::span<const std::string> flags, std::span<const std::string> prebuild);

// The lib root's CONVENTIONAL name: `src/<package-tail>.cppm`, or `[lib] path`
// when the manifest states one. It does not touch the filesystem, so it is the
// right answer for a diagnostic or a validator's expectation and the wrong one
// for "which file is actually there" — `mcpp.manifest.toml` owns the probing
// form, because probing needs the extension table and this module deliberately
// does not import it (see the note there).
std::filesystem::path resolve_lib_root_path(const Manifest& manifest);

// True if the manifest declares at least one `kind = "lib"` target.
// Lib-root convention only applies when this returns true.
bool has_lib_target(const Manifest& manifest);

// Whether `key` names a dependency in any table of the manifest: the three kinds, a feature's,
// and each of these under a target condition.
bool declares_dependency(const Manifest& manifest, const std::string& key);

// Does this package supply the C++ layer, the standard library itself?
//
// Either spelling of the layer: `hosted-standard-library` predates the layer
// vocabulary, `mcpp:c++-abi=<impl>` is the current one, and a package written
// against a newer engine may carry only the second. One predicate, because the
// std module adoption and the per-unit standard below must agree about which
// package is the standard library.
bool provides_cxx_layer(const Manifest& manifest);

// The level of a package's own C++ units: those that neither provide nor import a module.
//
// ONE STANDARD IS A RULE ABOUT MODULES. A BMI is read only at the level it was written at, so every
// unit that provides or imports one is compiled at the graph's level, the root's. The other units
// read and write none, and a level imposed on them as well broke packages in silence: sources
// written for C++17 compile at C++23 with other meanings (a C++20 compiler rewrites `a == b` into
// `b == a`, and an `operator==` of a published library then called itself without end, mcpp#1125).
// Which level is right is the author's knowledge, so it is taken where the package states it: a
// library whose headers declare other things at other levels states none, and is compiled as its
// consumer is.
//
// The value of the `standard` key. A package that provides the C++ layer is read by the spelling
// before it too, as since 2026.9.15.2: libc++ 22 does not compile below C++23.
std::optional<CppStandardConfig> implementation_standard(const Manifest& manifest);

// THE FEATURES A PACKAGE DECLARES, AS A READER SEES THEM (mcpp#992): one entry
// per feature, by name, from whichever source the manifest came from (the
// package's `mcpp.toml`, a descriptor's inline table). `isDefault`: on without
// being named, through the `default` set and what it implies; `implies`: this
// package's features it turns on; `enables`: `<dependency>/<feature>` it
// requests. `default` itself is not an entry. Every machine output of a
// package's features is rendered from this.
struct FeatureInfo {
    std::string              name;
    bool                     isDefault = false;
    std::vector<std::string> implies;
    std::vector<std::string> enables;
    std::string              description;
};
std::vector<FeatureInfo> feature_catalog(const Manifest& manifest);

} // namespace mcpp::manifest

// ── helpers shared by the toml and xpkg parsers (exported: separate
//    modules need them reachable; they live in the manifest namespace) ──
export namespace mcpp::manifest {

// True when a compile-flag element holds a `-std` word. The element is read as
// words (mcpp.manifest.flag_words), so `"-O2 -std=c++20"` is caught as well.
bool starts_with_std_flag(std::string_view flag) {
    for (auto const& w : flag_words(flag))
        if (w == "-std" || w.starts_with("-std=")) return true;
    return false;
}

bool is_basename(std::string_view value) {
    return !value.empty()
        && value.find('/') == std::string_view::npos
        && value.find('\\') == std::string_view::npos;
}

std::optional<std::string> validate_target_soname(const Target& t,
                                                  std::string_view targetPath) {
    if (t.soname.empty()) return std::nullopt;
    // A LIBRARY may declare one, whatever form it is built in.
    //
    // This used to require `kind = "shared"`, which read as tidiness and was
    // in fact a constraint on the ecosystem: a `soname` is the name a library
    // is FOUND BY, and it is the only thing that lets mcpp's build of a
    // package and a third party's copy of the same library resolve to one
    // file rather than two. A package cannot state that unless it can write
    // the name down while still being consumed as a static library — which is
    // the normal case (mcpp-index: 84 `kind = "lib"` against 12 `"shared"`).
    //
    // RELAXED RATHER THAN MOVED: the old spelling made the whole manifest
    // FAIL TO LOAD, in both parsers. Any descriptor that starts writing this
    // key is therefore unreadable by every mcpp released before this change,
    // so the ecosystem-side rollout is gated on the index's floor moving —
    // see .agents/docs/2026-08-28-issue519-dependency-linkage-form.md §11.3.
    // The engine accepting it is what makes that gate start counting down.
    if (t.kind != Target::Library && t.kind != Target::SharedLibrary) {
        return std::format("{}soname is only valid for library targets", targetPath);
    }
    if (!is_basename(t.soname)) {
        return std::format("{}soname must be a library basename, got '{}'",
                           targetPath, t.soname);
    }
    return std::nullopt;
}


bool is_dialect_flag(std::string_view flag) {
    // Deliberately conservative first list (design doc §1.3a):
    // -fno-exceptions / -fno-rtti stay per-unit — see
    // `is_unpromoted_dialect_flag` below for why, and for what now happens
    // instead of silence.
    static constexpr std::string_view exact[] = {
        "-freflection",  "-fno-reflection",   // P2996 (GCC 16+)
        "-fcontracts",   "-fno-contracts",    // P2900
        "-fchar8_t",     "-fno-char8_t",
    };
    for (auto e : exact)
        if (flag == e) return true;
    // libstdc++ dual-ABI switch changes declared symbols/types wholesale.
    if (flag.starts_with("-D_GLIBCXX_USE_CXX11_ABI=")) return true;
    return false;
}

bool is_unpromoted_dialect_flag(std::string_view flag) {
    // THE SECOND TIER, AND WHY THE LIST IS SPLIT AT ALL.
    //
    // A flag is AUTO-PROMOTED (the list above) when a graph that mixes it is
    // ill-formed anyway: `-freflection`, `-fchar8_t` and the libstdc++ dual-ABI
    // macro change what the standard library headers DECLARE, so no dependency
    // can hold a coherent different opinion and promoting is the only outcome
    // that can work.
    //
    // A flag is NOT auto-promoted when a dependency can legitimately disagree.
    // `-fno-exceptions` and `-fno-rtti` remove a language facility the
    // dependency may use, and the consumer cannot make that decision on its
    // behalf: promoting them would compile every dependency without exceptions
    // because the root package asked for it, and the failure would land in
    // source the user does not own.
    //
    // WHAT WAS MISSING WAS THE THIRD OPTION. Left in `cxxflags`, these flags
    // reach every TU but not the `import std` BMI prebuild, so the compiler
    // refuses the BMI it was handed:
    //
    //   std: error: language dialect differs 'C++23', expected
    //               'C++23/no-exceptions'
    //
    // Recognising them here does not promote them. It lets the build refuse
    // BEFORE compiling, naming `dialect_cxxflags` — the key that does apply to
    // the prebuild — instead of leaving the user with a compiler message about
    // a file mcpp generated.
    static constexpr std::string_view exact[] = {
        "-fno-exceptions", "-fexceptions",
        "-fno-rtti",       "-frtti",
        // The MSVC spellings of the same two axes. `cl` bakes the choice into
        // the module the same way it bakes `_MSVC_MT`/`_MSVC_MD` in — which
        // `stdmod::ensure_built` already threads through for the CRT — so the
        // mismatch class exists there too. A GNU-only list would make this
        // check silent on one of the three supported toolchains, and silence
        // is what it exists to remove.
        "/EHsc", "/EHs-c-", "/EHa", "/EHac", "/GR", "/GR-",
    };
    for (auto e : exact)
        if (flag == e) return true;
    return false;
}

std::vector<std::string> dialect_flags_missing_from_prebuild(
    std::span<const std::string> flags, std::span<const std::string> prebuild) {
    std::vector<std::string> out;
    for (auto const& f : flags) {
        // An auto-promoted flag is already in `prebuild` by construction, so
        // asking the membership question covers both tiers with one rule
        // rather than special-casing the promoted list here — and it stays
        // correct on the day a flag moves from one tier to the other.
        if (!is_dialect_flag(f) && !is_unpromoted_dialect_flag(f)) continue;
        if (std::find(prebuild.begin(), prebuild.end(), f) != prebuild.end())
            continue;
        if (std::find(out.begin(), out.end(), f) == out.end())
            out.push_back(f);
    }
    return out;
}

std::vector<std::string> dialect_flags(const BuildConfig& bc) {
    std::vector<std::string> out;
    auto add = [&](const std::string& f) {
        if (std::find(out.begin(), out.end(), f) == out.end())
            out.push_back(f);
    };
    for (auto& f : bc.dialectCxxflags) add(f);
    for (auto& w : flag_words(bc.cxxflags))
        if (is_dialect_flag(w)) add(w);
    return out;
}

std::expected<CppStandardConfig, std::string> normalize_cpp_standard(std::string_view raw) {
    auto trim_copy = [](std::string_view input) {
        std::size_t begin = 0;
        while (begin < input.size()
               && std::isspace(static_cast<unsigned char>(input[begin]))) {
            ++begin;
        }
        std::size_t end = input.size();
        while (end > begin
               && std::isspace(static_cast<unsigned char>(input[end - 1]))) {
            --end;
        }
        return std::string(input.substr(begin, end - begin));
    };

    std::string s = trim_copy(raw);
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    CppStandardConfig out;
    // C++20 is the floor: named modules are a C++20 feature, so mcpp's whole
    // build model does not exist below it. `import std;` still works here on
    // every toolchain mcpp ships (GCC >= 15, Clang >= 17 + libc++, MSVC STL
    // since STL#3977) — it is a C++23 *library* feature that all three
    // implementations also provide in C++20 mode. See
    // .agents/docs/2026-07-31-cpp20-standard-support-design.md.
    if (s == "c++20" || s == "c++2a") {
        out.canonical = "c++20";
        out.flag = "-std=c++20";
        out.level = 20;
        out.gnuDialect = false;
        return out;
    }
    if (s == "gnu++20" || s == "gnu++2a") {
        out.canonical = "gnu++20";
        out.flag = "-std=gnu++20";
        out.level = 20;
        out.gnuDialect = true;
        return out;
    }
    if (s.empty() || s == "c++23" || s == "c++2b") {
        out.canonical = "c++23";
        out.flag = "-std=c++23";
        out.level = 23;
        out.gnuDialect = false;
        return out;
    }
    if (s == "gnu++23" || s == "gnu++2b") {
        out.canonical = "gnu++23";
        out.flag = "-std=gnu++23";
        out.level = 23;
        out.gnuDialect = true;
        return out;
    }
    if (s == "c++26" || s == "c++2c") {
        out.canonical = "c++26";
        out.flag = "-std=c++26";
        out.level = 26;
        out.gnuDialect = false;
        return out;
    }
    if (s == "gnu++26" || s == "gnu++2c") {
        out.canonical = "gnu++26";
        out.flag = "-std=gnu++26";
        out.level = 26;
        out.gnuDialect = true;
        return out;
    }
    if (s == "c++latest") {
        out.canonical = "c++latest";
        out.flag = "-std=c++26";
        out.level = 999;
        out.gnuDialect = false;
        return out;
    }
    if (s == "c++fly") {
        out.canonical = "c++fly";
        out.flag = "-std=c++26";      // static GNU fallback; the real spelling
        out.level = 1000;             // comes from cppfly::std_flag (per-toolchain
        out.gnuDialect = false;       // latest, > c++latest's 999)
        out.experimental = true;
        return out;
    }

    return std::unexpected(std::format(
        "unsupported C++ standard '{}'; expected c++20, c++23, c++26, c++2a, c++2c, "
        "gnu++20, gnu++23, gnu++26, c++latest, or c++fly",
        raw));
}

std::expected<CppStandardConfig, std::string> normalize_package_standard(std::string_view raw) {
    std::string s(raw);
    std::erase_if(s, [](unsigned char c) { return std::isspace(c); });
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (const int level : { 11, 14, 17 })
        for (const std::string_view family : { "c++", "gnu++" })
            if (s == std::format("{}{}", family, level))
                return CppStandardConfig{ .canonical = s, .flag = "-std=" + s, .level = level,
                                          .gnuDialect = family == "gnu++" };
    auto known = normalize_cpp_standard(raw);
    if (!known)
        return std::unexpected(known.error() + "; c++11, c++14, c++17 and their gnu++ spellings are taken too, "
                                               "for the units that use no module");
    return known;
}

std::expected<void, std::string> state_standard(Manifest& m, std::string_view raw) {
    auto own = normalize_package_standard(raw);
    if (!own) return std::unexpected(own.error());
    m.package.standardDeclared = true;
    m.cppStandard = own->level < 20 ? CppStandardConfig{} : *own;
    m.package.standard = m.language.standard = m.cppStandard.canonical;
    m.package.ownStandard = std::move(*own);
    return {};
}

const std::string& stated_standard(const Package& p) {
    return p.ownStandard.canonical.empty() ? p.standard : p.ownStandard.canonical;
}

std::string cpp_standard_level_name(int level) {
    switch (level) {
        case 20: return "c++20";
        case 23: return "c++23";
        case 26: return "c++26";
        case 999: return "c++latest";
        case 1000: return "c++fly";
        default: return std::format("c++{}", level);
    }
}

bool has_lib_target(const Manifest& manifest) {
    for (auto& t : manifest.targets) {
        if (t.kind == Target::Library || t.kind == Target::SharedLibrary) {
            return true;
        }
    }
    return false;
}

bool declares_dependency(const Manifest& manifest, const std::string& key) {
    auto inFeatureDeps = [&](const auto& byFeature) {
        for (auto const& [f, deps] : byFeature)
            if (deps.contains(key)) return true;
        return false;
    };
    if (manifest.dependencies.contains(key) || manifest.devDependencies.contains(key)
        || manifest.buildDependencies.contains(key) || inFeatureDeps(manifest.featureDeps))
        return true;
    for (auto const& cc : manifest.conditionalConfigs)
        if (cc.dependencies.contains(key) || cc.devDependencies.contains(key)
            || cc.buildDependencies.contains(key) || inFeatureDeps(cc.featureDeps))
            return true;
    return false;
}

std::filesystem::path resolve_lib_root_path(const Manifest& manifest) {
    if (!manifest.lib.path.empty()) return manifest.lib.path;
    std::string tail = manifest.package.name;
    if (auto p = tail.rfind('.'); p != std::string::npos) tail = tail.substr(p + 1);
    return std::filesystem::path("src") / (tail + ".cppm");
}

bool provides_cxx_layer(const Manifest& manifest) {
    return std::ranges::any_of(manifest.provides, [](const std::string& p) {
        return p == "hosted-standard-library" || p.starts_with("mcpp:c++-abi=");
    });
}

std::optional<CppStandardConfig> implementation_standard(const Manifest& manifest) {
    if (!manifest.package.ownStandard.canonical.empty()) return manifest.package.ownStandard;
    if (!manifest.package.standardDeclared) return std::nullopt;
    if (!provides_cxx_layer(manifest)) return std::nullopt;
    auto level = normalize_cpp_standard(manifest.package.standard);
    if (!level) return std::nullopt;
    return *level;
}




} // namespace mcpp::manifest

namespace mcpp::manifest {

std::vector<FeatureInfo> feature_catalog(const Manifest& manifest) {
    // The default set's closure under `implies`: what a consumer that names
    // nothing receives.
    std::set<std::string> on;
    std::vector<std::string> pending;
    if (auto it = manifest.featuresMap.find("default"); it != manifest.featuresMap.end())
        pending = it->second;
    while (!pending.empty()) {
        auto f = std::move(pending.back());
        pending.pop_back();
        if (!on.insert(f).second) continue;
        if (auto it = manifest.featuresMap.find(f); it != manifest.featuresMap.end())
            pending.insert(pending.end(), it->second.begin(), it->second.end());
    }
    std::vector<FeatureInfo> out;
    for (auto const& [name, implied] : manifest.featuresMap) {
        if (name == "default") continue;
        FeatureInfo info{.name = name, .isDefault = on.contains(name), .implies = implied};
        if (auto it = manifest.featureForwards.find(name); it != manifest.featureForwards.end())
            for (auto const& fwd : it->second) info.enables.push_back(fwd.first + "/" + fwd.second);
        if (auto it = manifest.featureDescriptions.find(name); it != manifest.featureDescriptions.end())
            info.description = it->second;
        out.push_back(std::move(info));
    }
    return out;
}

} // namespace mcpp::manifest
