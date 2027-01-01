// mcpp.build.plan — backend-agnostic representation of "what to build".
//
// The pipeline is:
//   manifest + modgraph + toolchain + fingerprint  →  BuildPlan  →  Backend.build()

export module mcpp.build.plan;

import std;
import mcpp.build.graph_shape;
import mcpp.build.refusal;
import mcpp.targetside;
import mcpp.manifest;
import mcpp.source_kind;
import mcpp.modgraph.graph;
import mcpp.modgraph.scanner;
import mcpp.build.roots;
import mcpp.toolchain.detect;
import mcpp.toolchain.fingerprint;
import mcpp.toolchain.target_rows;   // a row's fixed executable suffix (N48)
import mcpplibs.os.platform;
import mcpp.toolchain.platform;
import mcpp.runtime.search;
import mcpp.runtime.binding;
import mcpp.provider;
import mcpp.home;
import mcpp.home.files;
import mcpp.platform;

export namespace mcpp::build {

struct CompileUnit {
    std::filesystem::path           source;
    // The unit's ROLE. Copied from the SourceUnit the scanner classified, and
    // read by the object namer, the link-object collectors, the ninja rule
    // picker, the CDB emitter and the assembly dialect check — none of which
    // look at the extension any more. See mcpp.source_kind.
    //
    // Declared second so a hand-built unit reads `.source` then `.kind`. There
    // is no safe default: a unit whose kind was never set would route to the
    // generic C++ rule, which is a silent misroute rather than an error. Any
    // producer other than make_plan (i.e. a test) must state it.
    mcpp::SourceKind                kind = mcpp::SourceKind::Other;
    std::filesystem::path           object;            // relative to plan.outputDir
    std::string                     packageName;
    std::vector<std::filesystem::path> localIncludeDirs;
    // #249: emitted as -idirafter (searched after the toolchain's system
    // dirs) — a dep source root on this list can't shadow standard headers.
    std::vector<std::filesystem::path> localIncludeDirsAfter;
    // Dependency and layer headers, emitted as system headers after every
    // `-I` (design 2026-12-18 D17, mcpp#1095).
    std::vector<std::filesystem::path> localIncludeDirsSystem;
    // A system directory of the project's own tree (a layer supplier read by
    // path): the depfile lists system headers too, so an edit of them
    // compiles the unit again (D17). `-MMD` leaves them out.
    bool                            trackSystemHeaders = false;
    std::vector<std::string>        packageCflags;
    std::vector<std::string>        packageCxxflags;
    std::vector<std::string>        packageAsmflags;   // per-glob asmflags (G4)
    // The logical module name, when this unit is a module interface; empty
    // otherwise (a module name is never empty). A plain string and not an
    // `std::optional<std::string>`: that member type does not copy under
    // clang with the MSVC STL once the module interface around it changes
    // (`_SMF_control` has no matching constructor), and the error names this
    // struct from whichever unit copies a CompileUnit first.
    std::string                     providesModule;
    // The unit's BMI, relative to the toolchain's BMI directory: the module's
    // name (`common.gcm`) when the root package provides it, and below the
    // provider's directory (`gpp.updater/common.gcm`) for every other package
    // (pack drive and selection design 2026-10-01, B1). Empty on a unit that
    // provides nothing, and on a unit built by hand, which then takes the name.
    std::string                     bmiFile;
    std::vector<std::string>        imports;           // logical names imported
    // The standard its package states for its own units, where that is not the graph's, and whether
    // this unit is compiled at it: a unit that provides or imports a module is not (SPEC-004 §20).
    // What `mcpp why flags` says of the unit's `-std=`.
    std::string                     ownStandard;
    bool                            atOwnStandard = false;
    // A file of a test program (its `main` file, or another of its directory):
    // the one kind of unit `trim_paths` leaves its paths, since a test finds
    // its fixtures through `__FILE__` and runs where it was built.
    bool                            testUnit = false;
    // A target's entry `main`, synthesized for the image that links it (a test
    // program's `mtest/main`). It provides no module, so it compiles where the
    // image is built, beside the package's other units: the global cache
    // serves and fills those and passes this one by, and the instance digest
    // does not count it, as it does not count the root's units (design
    // 2026-11-20 §5.4: an entry without a cache address took the whole of
    // mcpplibs.mtest out of the cache in every project).
    bool                            entryUnit = false;
    // The key of this unit's module map in `BuildPlan::moduleScopes`: the BMI
    // of every module the unit imports, directly or through another module,
    // and of the module it provides. Empty when every such BMI lies at its
    // name in the BMI directory, which is where the compilers look unaided.
    std::string                     moduleScope;
    // Unit came from a scan_overrides declaration — plan-vs-ddi
    // verification is mandatory for it (ninja_backend emits --expect-*).
    bool                            scanOverridden = false;
    // The source file as written, when `source` is a unit built for it
    // (mcpp.modgraph SourceUnit::writtenAs); empty otherwise.
    std::filesystem::path           writtenAs;
    // The module declaration form the scanner read (mcpp.modgraph.graph).
    // Stated as the unit's role by the build database.
    mcpp::modgraph::ModuleDeclaration declaration = mcpp::modgraph::ModuleDeclaration::None;

    // THE EXTENSION SAYS WHICH LANGUAGE; THE MODULE DECLARATION SAYS WHICH
    // ROLE (D8, #790). A C++ unit that provides a module -- an interface, or
    // either kind of partition -- writes a BMI and takes the module rule,
    // whatever its extension; a module-extension file takes it as well, for
    // its depfile handling, even when it holds an implementation unit. Read
    // by every place that chooses a rule or a BMI edge, so the rule, the BMI
    // the edge declares and the flags the edge passes cannot disagree.
    // Before this the choice was the extension's: a `.cpp` holding
    // `module m:part;` declared a BMI its `cxx_object` edge never wrote, and
    // was rebuilt by every build (R4); `export module m;` in a `.cpp` was not
    // found by its importers under Clang (R5).
    bool is_implementation_partition() const {
        return declaration == mcpp::modgraph::ModuleDeclaration::ImplementationPartition;
    }
    // A build program's `.mcpp` source takes the module rule too: that rule
    // states the unit's language per edge (`module_lang`), which a `.mcpp`
    // file needs whether or not it imports anything (mcpp#797).
    bool uses_module_rule() const {
        return mcpp::produces_bmi(kind)
            || (kind == mcpp::SourceKind::Cxx && !providesModule.empty())
            || mcpp::needs_explicit_cxx_language(source);
    }
    // This unit's outputs are already in the global cache: the backend emits
    // `stage_file` edges from the cache instead of a compile edge (and skips
    // the P1689 scan for it entirely). The unit itself stays in the plan so
    // compile_commands.json keeps an entry for it and clangd does not lose the
    // dependency's sources.
    bool                            servedFromCache = false;
    std::filesystem::path           cachedObject;   // absolute, inside the cache
    std::filesystem::path           cachedBmi;      // absolute; empty if no module
    // This unit's outputs fill a global-cache entry after the build: the
    // entry holds its package's every BMI and object, so the backend builds
    // the unit even where nothing in this build imports or links it (the
    // engine package's `mcpp.core' in a build plugin's configuration, where
    // the plugin imports `mcpp' alone).
    bool                            fillsCache = false;
    // mcpp#344: this object's address INSIDE a global-cache entry — relative to
    // `<entry>/obj/`, and a pure function of the owning package (its source's
    // path relative to its own package root). Distinct from `object`, which is
    // a build-dir path and therefore depends on which other packages this
    // particular build contains.
    //
    // Empty means "no admissible cache address": the root package (never
    // cached), or a dependency source that could not be anchored to anything
    // machine-independent. prepare.cppm drops the WHOLE package out of the
    // cache when any of its units has an empty address — a half-staged package
    // mixes cached and freshly built BMIs, which is the mismatch GCC reports as
    // a CRC error three edges later.
    std::filesystem::path           packageObjectRel;
};

struct LinkUnit {
    std::string                     targetName;
    // Of a library: the word its file is named by and `-l` takes.
    std::string                     libraryWord;
    // The package the unit belongs to (qualified name): the root's, a
    // member's, or the dependency's whose library or program it is. The build
    // report attributes the link step to it (build progress design
    // 2026-09-29, §6.3).
    std::string                     package;
    enum Kind { Binary, StaticLibrary, SharedLibrary, TestBinary } kind = Binary;
    // Does this image belong to a DEPENDENCY rather than to the package being
    // built? A `kind = "shared"` dependency contributes a link unit to the
    // consumer's plan, and that unit is not one of the consumer's targets.
    //
    // It decides where a `role = "object"` action's outputs go. "Every linked
    // image" is the right default for a build program's objects -- a test
    // binary and a static library both need them -- but it was reading as
    // "every link unit in the plan", so a device island was linked into a
    // dependency's shared library as well. Measured: `compat:opencl`'s ICD
    // loader, a C library, came out carrying `saxpy_device` and thirty-seven
    // `sycl::` instantiations, and the process then had two copies of the
    // island. Latent until a SYCL project first had a shared dependency.
    bool                            dependencyOwned = false;
    // mcpp#711: the dependency whose program this is, when a consumer's edge
    // asked for it with `artifacts = [...]` (qualified package name). Empty for
    // every other unit. A dependency-owned `Binary` is always one of these; the
    // name is what `${mcpp.artifact:<package>/<target>}` is resolved against.
    std::string                     artifactOf;
    // A workspace plan's link unit of a selected member (workspace design
    // 2026-09-29 §15): the member's qualified package name, and the index of
    // its link group in `BuildPlan::linkGroups`, which holds the link flags
    // and the runtime files of the member's closure. Empty and -1 on every
    // other unit.
    std::string                     memberOf;
    int                             linkGroup = -1;
    // Normally relative to plan.outputDir. A `role = "object"` action's outputs
    // land here ABSOLUTE, on purpose: ninja identifies a file by the string an
    // edge declares, and the action edge declares whatever prepare_actions
    // produced — respelling it here would create a second node and "missing and
    // no known rule to make it". Do not normalise this vector.
    std::vector<std::filesystem::path> objects;
    std::vector<std::filesystem::path> implicitInputs; // relative to plan.outputDir
    // Each shared image on the line and why it is there: a direct dependency,
    // or the package whose interface reached a unit's compile (design
    // 2026-11-27 §3.2.1); read by `mcpp why flags`.
    struct SharedImage {
        std::filesystem::path image;
        std::string           reason;
    };
    std::vector<SharedImage>        sharedImages;
    std::vector<std::string>        linkFlags;          // per-link edge flags
    // The loader-tag flag for THIS unit's form (mcpp.build.loader_contract).
    // Separate from linkFlags because its correctness is positional: gcc specs
    // and clang config files hand ld `--enable-new-dtags`, last occurrence
    // wins, so the emitter puts this after every other linker argument.
    // Deciding it stays here; placing it is the emitter's business.
    std::string                     loaderTagFlag;
    // The symbol patterns this unit publishes, empty when it publishes all.
    // Carried as the neutral list rather than a rendered flag: the file to
    // write and the flag that names it are both platform-shaped, and the
    // backend is where the target OS is known.
    std::vector<std::string>        exportPatterns;
    // On a platform whose compile convention hides definitions, a shared
    // library's export list is made from its own package's objects
    // (mcpp.build.elf_exports): the version script, relative to
    // plan.outputDir, and the objects it is made from, which the link reads
    // as rewritten copies. Empty elsewhere.
    std::filesystem::path           exportScript;
    std::vector<std::filesystem::path> exportObjects;
    std::filesystem::path           output;            // relative to plan.outputDir
    // The import library a PE shared library also produces — empty on ELF and
    // Mach-O, and empty for every non-shared unit. It is a SECOND output of the
    // link edge, declared implicitly so the consumer that links it has a
    // producer; without that, ninja reports "no known rule to make it" naming a
    // file the link command does in fact write.
    std::filesystem::path           importLibrary;     // relative to plan.outputDir
    // The program database of a program or a shared library of the MSVC ABI
    // whose profile has debug information (mcpp#1144): the linker writes it
    // beside the image, so it is an output of the link edge as the import
    // library is. Empty elsewhere: ELF and MinGW carry theirs in the image.
    std::filesystem::path           programDatabase;   // relative to plan.outputDir
    // The generated module-definition file, on the MSVC ABI only.
    //
    // MSVC exports nothing from a DLL without `__declspec(dllexport)` or a
    // `.def`, so without this the import library is empty and every consumer
    // fails with unresolved externals for symbols that are visibly in the
    // objects. MinGW's linker auto-exports and needs none of this.
    std::filesystem::path           defFile;           // relative to plan.outputDir
    // The target states `windows_auto_export` (either value); see
    // `Target::windowsAutoExport`.
    bool                            autoExportStated = false;
    std::string                     soname;            // ABI name for shared libraries
    std::vector<std::filesystem::path> runtimeAliases; // relative aliases, e.g. bin/libfoo.so.1
    std::optional<std::filesystem::path> entryMain;   // src path of main.cpp for bin
    // Of a test: the files that are its own (its `main` file and, under
    // `[test] programs = "directory"`, its directory's others).
    std::vector<std::filesystem::path> ownSources;
    // `windows_subsystem` / `windows_entry` of the target this unit links
    // (#618), carried as the declared words. Rendering them needs the linker
    // the emitter addresses, which the plan does not know, so the backend does
    // it; see `windows_executable_link_flags`. Empty on every non-Binary unit.
    std::string                     windowsSubsystem;
    std::string                     windowsEntry;
    // Design 2026-10-26 §24: where the program's beginning comes from, as
    // `<package>/<entry>` when a dependency's entry target supplies it (empty
    // for the target's own `main`), and the symbol the image is entered at
    // with the statement that put it there (empty = the linker script's
    // `ENTRY()` or the linker's default). The backend renders `start`.
    std::string                     entryFrom;
    std::string                     start;
    std::string                     startFrom;
    // `main = false` (mcpp#981): the image has no program start, and its starter
    // enters it only through the names it exports. Such a unit is no program
    // `mcpp run` starts.
    bool                            noProgramStart = false;
    // The test protocol the selected entry states it implements
    // (`test-protocol`, docs/08); 0 when none does. `mcpp test` also reads a
    // program's marker for it (mtest spec/protocol.md P2.3).
    int                             testProtocol = 0;
    // The package whose entry begins this test, when one does: the framework
    // whose guide `mcpp test --guide` names (BuildPlan::testFrameworks).
    std::string                     testFramework;
    // The statement `linkage = "static"` of this program's target, by which its own link holds the C library
    // whatever the rest of the build links; empty where there is none. The backend gives such a unit a line of its own.
    std::string                     holdsCLibrary;
};

// One Windows resource script compiled into one linkable resource artifact
// (mcpp#365).
//
// Deliberately NOT a CompileUnit. A `.rc` has no module semantics, so putting it
// there would drag it into the module graph, the topological order, the cache
// key and compile_commands.json — where clangd would be handed a file no C++
// frontend can parse. It is its own edge whose output joins `LinkUnit::objects`,
// which is the one thing `[build].ldflags` could never do: ldflags is a flat
// string in the link command, so a `.res` named there is invisible to ninja and
// changing it produced "no work to do".
struct ResourceUnit {
    // The package whose `[resources]` declared the script (qualified name).
    std::string                        package;
    std::filesystem::path              source;    // absolute; synthesised ones live under outputDir
    std::filesystem::path              output;    // relative to plan.outputDir
    // The `.rc`'s own inputs: quoted #includes and the data files named by its
    // resource statements. Neither windres nor llvm-rc can emit a depfile
    // (verified against llvm-rc 22.1.8: /I, /D, no dependency output), so these
    // come from a text scan plus `[resources].extra-inputs`.
    std::vector<std::filesystem::path> implicitInputs;
    // The directories the script's `#include`s are searched in: its package's
    // directory and include_dirs. A workspace plan compiles the resources of
    // several members, each against its own package.
    std::vector<std::filesystem::path> includeDirs;
    // The resource compiler's flags for this script. `BuildPlan::rcFlags` are
    // the first unit's; a unit whose flags differ states its own.
    std::vector<std::string>           flags;
};

// Files the link units that hold it carry in their own bytes (SPEC-014 §6.1), each found by its
// file name: one edge, whose object joins `LinkUnit::objects` as a resource's does.
struct CarriedUnit {
    std::vector<std::filesystem::path> files;     // absolute
    std::filesystem::path              output;    // relative to plan.outputDir
};

struct RuntimeCapabilityProvider {
    std::string                       capability;
    mcpp::manifest::PackageId         provider;
};

// A library a package requires at run time and loads with `dlopen`, and the
// directories of that package's own shared objects, from which the loader
// looks it up (design 2026-11-21, offline and toolchain defaults §3.10). A
// named struct, not a pair, for the module hazard `RuntimeCapabilityProvider`
// records.
struct DlopenRequirement {
    std::string                        soname;
    std::string                        requester;    // the package, canonical
    std::vector<std::filesystem::path> originDirs;
};

struct ResolvedRuntimeContract {
    std::vector<mcpp::manifest::RuntimeRequirement> requirements;
    std::vector<mcpp::manifest::RuntimeArtifact>    artifacts;
    mcpp::manifest::LinkIntent                      linkIntent;
    std::vector<RuntimeCapabilityProvider>           providers;
    std::vector<DlopenRequirement>                   dlopen;
    // A deploy glob that matched no file, or a `name` whose `from` did not
    // match exactly one: each a sentence naming the package and the entry.
    std::vector<std::string>                         errors;
};

// The files a deploy entry of `root`'s package places (design 2026-11-16
// §4.1): each match of `from` under `to`, at its path relative to the glob's
// fixed directory, renamed by `name`. A literal `from` (no wildcard) is
// returned as written, existing or not: a build may generate it. Exported as a
// pure seam for the tests.
std::expected<std::vector<mcpp::manifest::DeployEntry>, std::string>
expand_deploy_entry(const std::filesystem::path& root, const mcpp::manifest::DeployEntry& entry);

// Normalize structured and legacy runtime metadata and stamp every fact with
// the exact package identity that supplied it.  Exported as a pure seam for
// contract tests and machine-readable tooling; it performs no host probing.
ResolvedRuntimeContract resolve_runtime_contract(
    const std::vector<mcpp::modgraph::PackageRoot>& packages);

// A static package this build could not link into exactly one image (#646 F1).
//
// `images` names the shared libraries of the plan whose static closure
// reaches the package (by target name); `program` says whether the root's own
// images reach it as well. `make_plan` leaves such a package where it always
// was, in the root's images, and records it here: whether that is refused or
// reported depends on the target format, which prepare decides.
struct StaticPlacementConflict {
    std::string              package;   // qualified package name
    std::vector<std::string> images;    // shared library target names
    bool                     program = false;
};

// Where each static package of a graph is linked.
//
// A shared image's STATIC CLOSURE is the set of static packages reachable from
// its package without crossing another shared package. A static package in
// exactly one closure, which the root does not reach itself, belongs in that
// image; one in several closures, or in one and the root's, has no single
// image to live in (`conflicts`). Packages in no closure stay with the root.
//
// Indices are package indices; 0 is the root. `sharedImages` maps each shared
// package to the number of images it produces; `boundaries` are packages that
// are neither placed nor traversed (a distribution package's library is
// already built).
struct StaticPlacement {
    std::map<std::size_t, std::size_t> intoImage;   // static package -> shared package
    struct Conflict {
        std::size_t              package = 0;
        std::vector<std::size_t> images;            // shared packages reaching it
        bool                     root = false;
    };
    std::vector<Conflict> conflicts;
};

StaticPlacement place_static_packages(
    const std::map<std::size_t, std::vector<std::size_t>>& edges,
    const std::map<std::size_t, std::size_t>&              sharedImages,
    const std::set<std::size_t>&                           boundaries);

// The standard-library units this configuration's build compiles, when it
// imports `std` (design 2026-09-26 §3.5, D5a/D5b). Populated once, in
// prepare.cppm, by recovering the invocation from the command mcpp actually
// ran to build the module into the shared std cache
// (mcpp.toolchain.stdmod::StdModuleDescription) — recovered here, on the
// plan, rather than separately by each renderer, so compile_commands.json,
// `emit --spec compile-commands` and the S1 document cannot list different
// arguments for the same unit (P1, mcpp.build.compile_commands's header).
// Zero, one (`std`) or two (`std`, `std.compat`) entries.
struct StdModuleUnit {
    std::filesystem::path    source;
    std::filesystem::path    workDirectory;    // the shared std cache, not outputDir
    std::vector<std::string> arguments;        // driver first, as recovered
    std::filesystem::path    object;
    std::filesystem::path    bmi;              // the BMI the build writes (S1 `provides`)
    std::string              module;           // "std" | "std.compat"
    std::vector<std::string> requiresModules;  // {} for std, {"std"} for std.compat
};

// Splits a command string mcpp rendered for the host shell into words,
// undoing its quoting: POSIX `sh` rules, or the Microsoft C runtime's rules
// on Windows. The reader is mcpp::manifest::host_command_words; this name is
// kept for the standard-library units' recovery below.
std::vector<std::string> split_command_words(std::string_view command, bool windows);

// The working directory and argument vector of the command in `commands`
// whose words name `source`, recovered from the rendering: a leading `cd`, an
// `env` word and environment assignments, and redirections are removed. A
// driver path that the rendering left unquoted despite a space is rejoined.
// Empty when no command names the source. Used to populate
// StdModuleUnit::workDirectory/arguments (prepare.cppm) from
// mcpp.toolchain.stdmod::StdModuleDescription's recorded commands.
struct RecoveredInvocation {
    std::filesystem::path    workDirectory;
    std::vector<std::string> arguments;
};
std::optional<RecoveredInvocation> recover_invocation(
    const std::vector<std::string>& commands,
    const std::filesystem::path& source,
    const std::filesystem::path& driver,
    const std::filesystem::path& defaultDirectory,
    bool windows);

// How the build's report names a package of the plan (build progress design
// 2026-09-29, §4.2, §6.3): the qualified name the plan's units carry, whether
// the command asked for it (the root, or a selected member), the subject of
// its line, and the units the global cache supplied.
struct PlanPackage {
    std::string name;
    bool        requested   = false;
    // As a package line names it (build output design revision 3, §5.10): the
    // short name for a package inside the project, the full identity for any
    // other; `detail` is its version and origin; `source` is where it comes
    // from: project, official, index, git or path.
    std::string subject;
    std::size_t cachedUnits = 0;
    std::string detail;
    std::string source;
};

// The module map of a set of compile units (pack drive and selection design
// 2026-10-01, B1): which BMI each module name means to them. A unit is given
// one when a module it imports, or the module it provides, lies below its
// provider's directory, which is every module of a package other than the
// root. GCC reads `mapFile` through `-fmodule-mapper=`, because its mapper
// does not fall back for a name it does not list; clang and MSVC read
// `argsFile` as an argument file of `-fmodule-file=` or `/reference` lines.
// The dyndep step reads `mapFile` on every compiler.
//
// The map lists what the UNIT reaches through its imports, and nothing that
// the rest of the graph holds. A map derived from the graph, or from the
// package's whole closure, would name other members' modules under
// `--workspace` and not under `-p`, and the dev-dependencies' modules under
// `mcpp test` and not under `mcpp build`, and a unit compiled in one build
// directory by both would be compiled again at every switch (#751).
struct ModuleScope {
    // Relative to the build directory, with a hash of `content` in its name,
    // so a changed resolution changes the flag that names it.
    std::filesystem::path mapFile;
    // `<module name> <BMI path relative to the build directory>` lines, one
    // per name, sorted by name.
    std::string           content;
    // clang and MSVC: relative to the build directory, named after `mapFile`
    // with the `.modmap` suffix that CMake's module maps carry and that
    // compilation-database readers recognise as module mechanics. Empty for
    // GCC.
    std::filesystem::path argsFile;
    // The arguments `argsFile` holds, unquoted, each BMI path absolute. The
    // backend writes them one per line in the host's response-file syntax,
    // with the byte order mark an MSVC tool needs to read a non-ASCII path.
    std::vector<std::string> arguments;
};

// A package of the graph whose entry states how its tests are written or run
// (`test-guide`, `test-protocol`, `test-main`): a test framework.
struct TestFramework {
    std::string package;    // qualified name
    std::string version;
    std::string entry;      // `<package>/<entry>`
    int         protocol = 0;
    std::string guide;      // absolute path of its guide, or empty
    std::string repo;
    // What it states of the mcpp test spec (docs/specs/test.md, B6): the
    // optional capabilities it implements, and its session's command (O9).
    std::vector<std::string> capabilities;
    std::vector<std::string> session;
};

// A package's license files, as a pack stages them (design 2026-11-16 §4.3):
// the package as its directory under `share/licenses/` names it, its root, and
// its `license_files` or the engine's default.
struct LicenseSource {
    std::string                package;
    std::filesystem::path      root;
    std::vector<std::string>   patterns;
    bool                       declared = false;
};

struct BuildPlan {
    mcpp::manifest::Manifest        manifest;
    // Every package of the graph, as the report names it; the backend writes
    // the step record from it and from the statements it emits.
    std::vector<PlanPackage>        packages;
    // Packages whose declared `[build] c_standard` the compiler has no level
    // for, spelt `<package> (<standard>)`, in the order their first C unit
    // appears. Filled only for cl.exe and reported once by the backend, so a
    // declared value is never dropped without a word.
    std::vector<std::string>        cStandardsNotApplied;
    // Every package root of the graph, the root's first. The hermetic check
    // reads it on an isolated graph link: a package may add a package-relative
    // `-L` (openkal-musl's empty archives), and a path dependency's root can
    // be anywhere on the machine, not only under the store.
    std::vector<std::filesystem::path> packageRoots;
    // Every package of the graph with its license files (§4.3), the root's
    // first: the program's link and run closure, whatever its linkage.
    std::vector<LicenseSource>         licenseSources;
    // THE PATHS AN ARTIFACT CARRIES, MAPPED (`trim_paths`; design 2026-10-23
    // §15.3, mcpp#832): each package's root to `<name>@<version>`, and the
    // store, the home, the build directory, the toolchain and the target base
    // to fixed placeholders. Ordered by prefix length, shortest first, so that
    // a driver that tries the last-given mapping first takes the longest
    // match. Empty unless the profile trims.
    std::vector<std::pair<std::filesystem::path, std::string>> trimMap;
    // THE ROOTS OF THE BUILD (SPEC-020 §8): the home, every store, the
    // toolchain, its stated base, the build directory and every package, each
    // once with the name an output gives it. `trimMap` and the link's hermetic
    // check read them; filled by `make_plan`.
    std::vector<mcpp::build::roots::Root> roots;
    // THE SAME MAP, PER PACKAGE (mcpp#844, design 2026-10-26 part 2 §10.4),
    // by `CompileUnit::packageName`: the fixed roots and the roots of the
    // package and its dependency closure -- every prefix the package's units
    // can write -- in the order of `trimMap`. A unit's command carries its
    // package's map and no other, so a package's command line does not
    // depend on which members the plan builds. Filled by prepare, which owns
    // the dependency edges.
    std::map<std::string, std::vector<std::pair<std::filesystem::path, std::string>>,
             std::less<>> packageTrimMaps;
    mcpp::toolchain::Toolchain      toolchain;
    mcpp::toolchain::Fingerprint    fingerprint;
    // Where the target's platform interface, C library and C++ runtime come
    // from, resolved once in prepare after the dependency graph is known.
    //
    // It is a field of the plan rather than of the toolchain because it is not
    // a property of the compiler: the same clang serves a build whose system
    // comes from its own payload and one whose system is built from source by
    // that same clang. Attaching it to the toolchain is what produced the
    // `openkal-llvm` family name, which had to be invented to carry a fact
    // about the dependency graph on an object that describes a compiler.
    mcpp::targetside::TargetSide    targetSide;
    // What every unit of this build receives from beneath it -- the target
    // side's include directories and flags, the engine's predefines, the
    // realised C environment -- as the build's contract states it for a
    // foreign build compiling for the target (`write_build_contract`).
    mcpp::modgraph::UsageRequirements contractTargetSide;
    // THE C++ ISLAND OF THIS BUILD, when it has one (design 2026-10-26 §6.3):
    // a C++ runtime other than the build's own reaches the link -- declared by
    // packages' private `mcpp:c++-abi` requirements, named on the link line,
    // or needed by a library the line names. The runtime table then embeds
    // the build's own runtime hidden with one unwinder, the named words follow
    // it on the line, and every C++ image is verified after the link
    // (mcpp.build.cxx_runtime). Absent: one runtime, nothing to verify.
    struct CxxIsland {
        std::string                 own;          // "libc++" / "libstdc++"
        std::string                 foreign;
        std::vector<std::string>    packages;     // the packages that declared it
        std::vector<std::string>    namedWords;   // link words naming the foreign runtime
        std::vector<std::string>    neededBy;     // libraries on the line that NEED it
    };
    std::optional<CxxIsland>        cxxIsland;
    // Which graph this plan will write into build.ninja. The fingerprint does
    // NOT cover dev-deps or test targets, so `mcpp build` and `mcpp test`
    // share an output directory and overwrite each other's graph; this is what
    // lets a fast path tell them apart (mcpp#407, mcpp.build.graph_shape).
    GraphShape                      graphShape = GraphShape::Normal;
    // The file the graph is written to, in the output directory. `mcpp test`
    // writes `test.ninja` (design 2026-11-10 supplement, T5): the build's own
    // graph stays where its fast path replays it, and the two share the
    // directory's objects, `.ninja_log` and `.ninja_deps`, so an output both
    // graphs name is rebuilt when one names another command for it.
    std::string                     graphFile = "build.ninja";
    // WHERE THIS PLAN'S OWN STATE LIVES, relative to the output directory
    // (design 2026-11-27 §3.7.1, SPEC-019 `plan-locks`): empty when the plan
    // holds the configuration's directory alone, `plans/<key>` when
    // commands that select different members share it. The graph, ninja's log
    // and dependencies, the schedule's semaphore, the step record, the
    // placement lists and the sidecars the fast path reads are the plan's;
    // objects, BMIs and the members' programs stay in the output directory,
    // protected by their publication.
    std::filesystem::path           stateDir;
    std::filesystem::path state_dir() const { return stateDir.empty() ? outputDir : outputDir / stateDir; }
    // The plan's record of what it resolved (`resolution.json`, docs/05),
    // kept with the plan; write_resolution publishes it as the configuration's.
    std::filesystem::path resolution_record() const { return state_dir() / "resolution.json"; }
    // The module-edge schedule this plan will emit, resolved ONCE (see
    // mcpp.build.schedule.policy). The backend writes the graph in this shape,
    // the graph records the tag, and the fast path compares against it — three
    // readers, one derivation. Deriving it separately in the backend and in the
    // executor is how the BMI-equivalence check and the job count drifted into
    // disagreeing about what a module edge is.
    // Does this build need position-independent code?
    //
    // ONE DERIVATION, THREE READERS — the flag assembly, the whole-project
    // fingerprint, and the per-package cache key. It used to be derived by
    // `flags.cppm` alone, by scanning the link units, and the other two did
    // not know about it at all. That was survivable only while a package's
    // form was fixed by its author: once a consumer can ask for the shared
    // form (`[build] dependency_linkage`), the same cache entry can serve
    // non-PIC objects to a link that puts them inside a shared object, and
    // the failure is `relocation R_X86_64_32S ... can not be used when making
    // a shared object` on a file nobody edited.
    bool                            needsPic = false;
    // Static packages that no single image could take (#646 F1); see
    // `StaticPlacementConflict`. Empty for every graph without a shared
    // library over a static package that something else reaches too.
    std::vector<StaticPlacementConflict> staticPlacementConflicts;
    std::string                     scheduleTag = "none";
    // What this graph was planned FOR, beyond what names its directory: the
    // workspace members of the plan and the requested features, as one tag
    // (`request_tag`). Neither moves the build directory (workspace design
    // 2026-09-29 §3), so build.ninja records the tag and the fast paths
    // compare it before replaying the file.
    std::string                     requestTag;
    // Whether `--accel` / `--no-accel` selected this graph's device variant
    // over `[build] accel`. The variant is in the fingerprint, so the two
    // builds land in different directories -- and the fast path, which runs
    // before any plan exists, replays whichever directory was built LAST. A
    // plain `mcpp build` after `mcpp build --no-accel` therefore reported
    // "Finished in 0.00s" and handed back the CPU variant. The graph records
    // the selection so the fast path can decline a graph an override chose.
    bool                            accelOverridden = false;
    // What to hand ninja. Under detach-codegen a compiler stops holding a slot
    // when it publishes, so this must exceed the real compiler cap or the ready
    // frontier starves — see the hazard note in schedule/detach_codegen.
    int                             scheduleNinjaJobs = 0;
    // For the machine's ninja: its slots for one job (buildopt::schedule::Decision).
    int                             schedulePlacesPerJob = 1;
    int                             scheduleCompilerCap = 0;
    // The memory a compiler may start below (design 2026-11-20 §5.5), in bytes:
    // the compiler executor waits below it (MCPP_MEMORY_THRESHOLD in its env).
    std::uint64_t                   memoryThreshold = 0;
    // The unit cache (design 2026-11-20 §5.3): its directory, empty when the
    // build uses no global cache, and the roots whose files never change in
    // place, which the compiler executor reads a path of as its identity.
    std::filesystem::path              unitCacheDir;
    std::vector<std::filesystem::path> immutableRoots;
    // The payloads under them packaged again (mcpp#1140), or into which the package's description writes files, each
    // with the word that names what it holds; an empty directory for the toolchain's, which every compile reads.
    std::vector<std::pair<std::filesystem::path, std::string>> payloadRevisions;
    // One immutable snapshot selected before workspace member substitution.
    // Build/run/test and cache fast paths consume this value; none may re-read
    // xlings active/current state.
    mcpp::runtime::RuntimeBinding runtimeBinding;
    std::string                     cppStandard = "c++23";
    std::string                     cppStandardFlag = "-std=c++23";
    // Module-graph-global dialect flags (issue #210), pre-joined with a
    // leading space per flag (e.g. " -freflection"). Rides -std='s channels:
    // global $cxxflags (all TUs incl. deps), std BMI prebuild, scans.
    std::string                     dialectFlags;

    std::filesystem::path           projectRoot;      // where mcpp.toml lives
    std::filesystem::path           outputDir;        // target/.build/<key>/ (mcpp.build.target_layout)
    // WHERE THE PRODUCTS ARE PLACED (mcpp.build.products, design 2026-12-28
    // §2.4): `target/<target>/<profile>`, relative to the project's root, and
    // the directories the build programs stated (`mcpp::place_products`), each
    // for one product directory. Empty for a plan whose products are read
    // where they are built: a host tool's, the build programs' graph, a plan
    // in a directory of its own.
    struct ProductPlace {
        std::filesystem::path from;   // a product directory, relative to outputDir
        std::filesystem::path to;     // relative to the project's root
        std::string           by;     // the package whose build program stated it
    };
    std::filesystem::path           productRoot;
    std::vector<ProductPlace>       productPlaces;
    // The engine the graph's commands run: the directory's link to this
    // engine (mcpp.build.graph_engine); empty, this engine's own path.
    std::filesystem::path           engine;
    // Where compile_commands.json goes. Carried rather than derived from
    // projectRoot: under BuildOverrides::work_dir the package root is a shared
    // (possibly read-only) registry directory, and deriving the path would put
    // an IDE database there. Empty → projectRoot, the historical default.
    std::filesystem::path           compileDbPath;
    // Whether writing this plan's compile database also publishes the root
    // copy. False for each plan of a command that planned several
    // configurations, which publishes the root file itself, once, from all of
    // them (`publish_root_compile_commands` over a list).
    bool                            publishRootCompileDb = true;
    // `[build] compile_commands` as resolved (resolve_compile_commands):
    // relative to the project root, empty when no copy is published. Recorded
    // with the build so a fast path publishes to the same place.
    std::string                     rootCompileDb;
    // See StdModuleUnit above. Empty when the build does not import `std`.
    std::vector<StdModuleUnit>      stdModuleUnits;
    // GCC only: a specs file that replaces the pristine `*link:`, so the
    // payload's own (patched by every home that ever installed against it)
    // cannot inject rpath entries into this build's artifacts. Empty for
    // clang, which bypasses its cfg with --no-default-config instead.
    std::filesystem::path           gccCleanSpecs;
    std::filesystem::path           stdBmiPath;      // absolute path to prebuilt std.gcm
    std::filesystem::path           stdObjectPath;   // absolute path to prebuilt std.o
    std::filesystem::path           stdCompatBmiPath;    // absolute path to prebuilt std.compat.pcm
    // By `CompileUnit::moduleScope`. Empty when every module of the plan is
    // the root package's, and then the BMI directory is flat and no command
    // names a map.
    std::map<std::string, ModuleScope, std::less<>> moduleScopes;
    // The package instances this plan compiles, as `<package>/<digest>` below
    // `obj/` and the BMI directory (design 2026-11-19 §11.1): named in the
    // plan's `uses.list`, and recorded with the time a build last used each
    // (`instances.tsv`). `mcpp clean --stale` removes an instance no list names
    // and no build has used within its window.
    // Keyed by the package's qualified name; the value is `<slug>/<digest>`.
    // A GCC BMI records its imports at their instance paths, so the build
    // cache keys a package's entry by its instance too (`bmiPathConvention`).
    std::map<std::string, std::string> instanceDirs;
    std::filesystem::path           stdCompatObjectPath; // absolute path to prebuilt std.compat.o
    std::filesystem::path           scanDepsPath;    // clang-scan-deps binary (Clang only)
    // THE TARGET'S PLATFORM (SPEC-013): the merged statement, its flags for
    // this target and the programs its link and seal run. `active` is false
    // for a target that uses none; the runner fields are filled either way,
    // because a build program and the project state them for any target.
    mcpp::platform::Resolved        platform;
    // NASM assembly (.asm sources). Both resolved in prepare AFTER the plan
    // exists — only when the plan actually contains .asm units (lazy, hard
    // failure when unavailable; never a silent skip).
    std::filesystem::path           nasmPath;        // nasm binary (empty → no .asm units)
    std::string                     nasmFormat;      // -f value derived from the target triple
    // Windows resources (mcpp#365). Resolved in prepare AFTER the plan exists
    // and only when the plan actually has resource units — same lazy, hard-fail
    // shape as nasm above: a resource that silently vanished would show up as
    // "my icon is gone" with nothing to attribute it to.
    std::vector<ResourceUnit>       resourceUnits;
    std::filesystem::path           rcPath;          // windres / llvm-rc / rc.exe
    // "gnu"  → windres, emits a COFF object (ld cannot consume a .res)
    // "msvc" → rc.exe / llvm-rc, emits a .res (link.exe and lld-link take it)
    std::string                     rcStyle;
    std::vector<std::string>        rcFlags;         // -I / -D, target-shaped
    std::vector<CarriedUnit>        carriedUnits;

    std::vector<CompileUnit>        compileUnits;     // topologically sorted
    std::vector<LinkUnit>           linkUnits;
    // The test frameworks of the graph (docs/08 "Writing a test").
    std::vector<TestFramework>      testFrameworks;
    // Build-graph nodes declared by build programs (`mcpp:action=`). Paths are
    // absolute and engine variables already substituted by the time they get
    // here, so the backend only has to spell edges.
    std::vector<mcpp::manifest::BuildAction> actions;
    // The distribution formats the RESOLVED GRAPH provides, sorted and unique
    // (`mcpp:pack-format=`). This is what `mcpp pack --format <name>` resolves
    // against and what an unknown value's refusal names.
    //
    // Collected on EVERY prepare, including the pass that asked for no format
    // at all -- which is the pass that has to answer "what is available". See
    // `mcpp::provides_pack_format` for the author-facing rule that makes this
    // possible: declare unconditionally, submit conditionally.
    std::vector<std::string> providedPackFormats;
    // Non-empty when this prepare is the second pass of `mcpp pack --format
    // <name>`: the staged closure `${mcpp.stage_dir}` expanded to. Recorded on
    // the plan so the graph header line can say which format wrote this graph,
    // and the fast paths can decline to replay it for a plain build.
    std::string packFormat;
    std::vector<std::filesystem::path> runtimeLibraryDirs;
    // ONLY the dependency packages' [runtime] library_dirs (not toolchain/
    // payload dirs). These are the dirs that must be baked into the produced
    // binary's RUNPATH (e.g. compat.glx-runtime). Kept separate so static/musl
    // links don't pull the glibc payload dir.
    std::vector<std::filesystem::path> depRuntimeLibraryDirs;
    std::vector<mcpp::manifest::RuntimeRequirement> runtimeRequirements;
    std::vector<mcpp::manifest::RuntimeArtifact>    runtimeArtifacts;
    mcpp::manifest::LinkIntent                      linkIntent;
    // The names a link statement gives that this build answers without a file
    // of their own (the C library's, and the graph's library targets): a
    // direct link is given no word for one (SPEC-013 §9.2).
    std::set<std::string>                           answeredLibraries;
    // Each program's image has a starter beside it (SPEC-013 §4.3): the launcher `mcpp pack` writes, as a product.
    bool                                            startersBeside = false;
    // The complete run-time search closure of the artifacts this plan will
    // produce, in loader order and tagged with where each directory came from
    // (`mcpp.runtime.search`).
    //
    // This is the RECORD — what resolution.json publishes and `mcpp why
    // runtime` explains. Emission is still owned by each origin's existing
    // producer (payloads by the toolchain link model, package dirs by
    // LinkIntent), with one exception: SubosFarm entries have no other
    // producer, so `flags.cppm` renders them from here, appended last.
    //
    // The farm deliberately does NOT enter `runtimeLibraryDirs`. That
    // vector becomes LD_LIBRARY_PATH for `mcpp run`, which is inherited by
    // every child process including host binaries — measured to kill
    // `xdg-open`/`notify-send` outright when a private libc is on it. The farm
    // is reachable PER OBJECT (DT_RPATH) and must stay that way.
    std::vector<mcpp::runtime::search::Dir>        runtimeSearch;
    // The project states its environment (`[xlings] subos`): the union view of
    // that environment is its own (design 2026-11-27 §4.1). False: the view is
    // the machine's default environment, which the project reaches through
    // COMPAT(implicit-default-environment) until the row's floor.
    bool                                           statedEnvironment = false;
    // Windows runtime-DLL deployment. On PE (`supports_rpath` is false) a
    // directly-launched .exe cannot RUNPATH-locate a dependency's DLL, so each
    // *.dll found in a dependency's [runtime] library_dir is copied beside the
    // produced executable (into bin/). The filter is the *.dll extension, not a
    // platform `if constexpr`: a real Linux/macOS dependency ships .so/.dylib
    // (never .dll), so this list is empty there and non-Windows builds are
    // byte-for-byte unchanged; only a Windows prebuilt-DLL package (or a test
    // that ships a .dll) populates it. dest is relative to outputDir.
    struct DeployFile {
        // Absolute source paths. Usually one; more than one means two or more
        // packages of this graph each generate a file for this destination
        // (SPEC-007 R4.2) — an `artifacts` dependency and its consumer asking
        // one plugin for the same translation catalog is the case #723 was
        // filed for. Planning no longer refuses this: at planning time a
        // generated source may not exist yet, so its content cannot be
        // compared. `mcpp stage` (mcpp.build.stage) is where the sources are
        // actually checked, at build time, against each other's bytes.
        std::vector<std::filesystem::path> sources;
        std::filesystem::path dest;     // relative to outputDir, e.g. bin/libopenblas.dll
        // Where the entry comes from: a declaration, the toolset's C++
        // runtime, or a DLL found in a runtime search directory. The plan
        // lists declared and derived candidates; which file sits beside the
        // program is decided once, by mcpp.build.runtime_placement (read
        // through `CompileFlags::runtimeDeploy`), never by a reader of this
        // list.
        enum class Origin : std::uint8_t { Declared, Toolchain, Derived };
        Origin origin = Origin::Declared;

        // Whether `other` names this destination. On a PE target the
        // comparison folds case: the file systems a Windows program runs from
        // and its loader both do, so `Foo.DLL` and `foo.dll` are one file
        // there, whatever the build host's file system does.
        bool is_destination(const std::filesystem::path& other, bool peTarget) const {
            if (!peTarget) return dest == other;
            auto fold = [](std::string s) {
                std::ranges::transform(s, s.begin(),
                    [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return s;
            };
            return fold(dest.generic_string()) == fold(other.generic_string());
        }
    };
    std::vector<DeployFile>            runtimeDeployFiles;
    // The shared images that packages of the set carry as files their link
    // statements name, on a platform that seals an image or links without a
    // run path (SPEC-013 §4.6). A seal step's `{needed}` holds them beside the
    // shared libraries this plan builds, and a direct link's programs have
    // them placed beside them.
    std::vector<std::filesystem::path> carriedImages;
    // Whether a package of the set supplies a shared library with a C++ interface, built, that needs
    // the process's C++ run-time. Programs and tests share it, as with one the plan builds
    // (SPEC-002 §2.5.1).
    bool                               packagedCxxLibrary = false;
    // THE RUN-TIME A PACKAGE OF THE GRAPH SUPPLIES BUILT (SPEC-002 §2.5): the
    // C library, the C++ run-time and the compiler's in one library, in the
    // forms its `[[runtime.artifacts]]` state for this target, by role. Empty
    // where the layers are compiled here or are the toolchain's. Which form an
    // image takes is the contract of its role (`role_contracts_of`).
    struct BuiltRuntime {
        std::string           package;   // `libokrt-dev@1.0.0`
        std::filesystem::path archive;   // `static-library`: the image holds the run-time
        std::filesystem::path shared;    // `shared-library`: the process holds it, once
        std::filesystem::path beside;    // `nonshared-library`: what an image that uses `shared` holds itself
        std::filesystem::path compat;    // `compat-library`: names withdrawn from the headers, linked
                                         // where a package's archive was made with earlier ones
        std::string           sharedName;     // the name `shared` is needed by
        bool                  carriedUse = false;   // an image a package carries needs `shared`
        std::vector<LinkUnit::Kind> sharedBy;       // the units of this plan whose images use it
        bool present() const { return !archive.empty() || !shared.empty(); }
    };
    BuiltRuntime                       builtRuntime;
    // Aggregated host-runtime requirements from dependency packages'
    // [runtime] metadata. Capability/provider-driven — no platform special-casing
    // in mcpp: providers (e.g. compat.glx-runtime) declare these per platform.
    std::vector<DlopenRequirement>     runtimeDlopenLibs;   // deps' required dlopen sonames, by requester
    std::vector<std::string>           runtimeCapabilities; // union of host capabilities
    // (capability, provider package). A named aggregate instead of std::pair:
    // musl-gcc 15.1 modules failed to emit vector<pair<string,string>>'s
    // move-ctor instantiation across the module boundary (release link error).
    std::vector<RuntimeCapabilityProvider> runtimeProviders;
    // Where the files the runtime needs are placed beside the programs,
    // relative to outputDir: `bin`, or a workspace member's product directory
    // while its link group is swapped in (§15).
    std::filesystem::path              productDir = "bin";

    // A workspace plan's per-member link data (workspace design 2026-09-29
    // §15). A selected member's link units link the member's closure -- the
    // member and what it reaches without an `artifacts` or member edge -- with
    // that closure's own link flags, and the files its runtime needs are
    // placed in its product directory. The fields repeat the plan's own, so a
    // group is read by swapping it into a copy of the plan
    // (`swap_link_group`). Empty outside a workspace plan, where the plan's
    // own fields serve the root's units.
    struct Placement {
        std::filesystem::path source;   // relative to outputDir
        std::filesystem::path dest;     // relative to outputDir
    };
    struct LinkGroup {
        std::string                      member;      // qualified package name
        std::filesystem::path            productDir;  // relative to outputDir
        std::vector<std::string>         ldflags;     // the plan's, then the closure's
        std::vector<std::filesystem::path> runtimeLibraryDirs;
        std::vector<std::filesystem::path> depRuntimeLibraryDirs;
        std::vector<mcpp::manifest::RuntimeRequirement> runtimeRequirements;
        std::vector<mcpp::manifest::RuntimeArtifact>    runtimeArtifacts;
        mcpp::manifest::LinkIntent       linkIntent;
        std::vector<DeployFile>          runtimeDeployFiles;
        std::vector<std::filesystem::path> carriedImages;
        std::vector<DlopenRequirement>   runtimeDlopenLibs;
        std::vector<std::string>         runtimeCapabilities;
        std::vector<RuntimeCapabilityProvider> runtimeProviders;
        // The graph-built shared libraries the member's units load, placed
        // beside them (a hard link where the file system allows, §5.3).
        std::vector<Placement>           placements;
        // The group of a program shipped through `artifacts`: it holds the
        // link line and the runtime contract of the program's own closure,
        // and places nothing, since the members that ship the program place
        // it and its runtime files. `member` is empty.
        bool                             linkOnly = false;
    };
    std::vector<LinkGroup>             linkGroups;
};

// Exchange a link group's fields with the plan's own. Called twice, it
// restores both; between the calls, the plan describes the group's units to
// every reader of those fields (`compute_flags` in particular).
void swap_link_group(BuildPlan& plan, BuildPlan::LinkGroup& g);

// Merge the generic facts exported by the already-selected xlings
// RuntimeBinding.  This is data ingestion only: xlings has already selected
// providers and materialized artifacts before mcpp sees this snapshot.
void merge_runtime_binding_contract(
    BuildPlan& plan,
    const mcpp::runtime::RuntimeBinding& binding);

// The run-time search closure for this plan, in loader order and tagged with
// provenance. Exported so a test can exercise the guards (cross target, non-ELF
// format, undeclared SubOS) without linking a binary for each.
std::vector<mcpp::runtime::search::Dir> runtime_search_closure(
    const BuildPlan& plan,
    const mcpp::runtime::RuntimeBinding& binding);

// Is `p` inside one of `roots`, judged LEXICALLY?
//
// Lexical is the whole point (mcpp#344). std::filesystem::relative() runs
// weakly_canonical on both sides and therefore RESOLVES SYMLINKS, and a payload
// store whose entries are symlinks into another store is ordinary — e2e's
// _inherit_toolchain.sh builds one, and so does any CI cache that links a warm
// payload tree into a fresh MCPP_HOME. Under canonicalization those packages
// stop looking like store packages and silently drop out of the build cache.
// Both the cacheability gate and the cache-address anchor ask "where was this
// installed", which is a question about the path, not about the inode — and
// they must answer it the same way, so there is one function.
bool path_is_under_any(const std::filesystem::path&              p,
                       const std::vector<std::filesystem::path>& roots);

// THE TEST FRAMEWORKS A PACKAGE STATES (docs/08): each entry of `m` that
// states its guide, its protocol, its session or capabilities, or that it
// begins a test, appended to `out`. `dir` is the package's root, which a
// guide's path is relative to. Read by the plan and by `mcpp test --guide`,
// which reads a resolved graph and plans nothing (#932).
void collect_test_frameworks(const mcpp::manifest::Manifest& m, const std::filesystem::path& dir,
                             std::vector<TestFramework>& out);

// True if a source file defines a top-level `int main(`/`auto main(` entry,
// ignoring comments and string/raw-string literals. Drives the archive-vs-inline
// choice for kind="lib" dependencies (see plan.cppm).
bool source_defines_main(const std::filesystem::path& src);

// Build a BuildPlan from already-validated inputs. Fails (mcpp#233) only
// when the object-path uniqueness assertion below finds a residual
// collision after the relPath-mirroring scheme — a would-be ninja
// "multiple rules generate X" turned into a diagnosable mcpp error.
std::expected<BuildPlan, std::string>
make_plan(const mcpp::manifest::Manifest&         manifest,
         const mcpp::toolchain::Toolchain&       tc,
         const mcpp::toolchain::Fingerprint&     fp,
         const mcpp::modgraph::Graph&            graph,
         const std::vector<std::size_t>&         topoOrder,
         const std::vector<mcpp::modgraph::PackageRoot>& packages,
         const std::filesystem::path&            projectRoot,
         const std::filesystem::path&            outputDir,
         const std::filesystem::path&            stdBmiPath,
         const std::filesystem::path&            stdObjectPath,
         // Roots of the immutable xpkgs payload stores (there is more than
         // one: the global registry, plus the project-local `.mcpp/**/data`
         // roots a custom git index installs into). Used ONLY to anchor the
         // cache address of a dependency source that lives outside its own
         // package root (a build.mcpp OUT_DIR product). Empty is legal and
         // simply makes those units uncacheable.
         const std::vector<std::filesystem::path>& storeRoots = {},
         // The target's platform (SPEC-013): its artifact names, when it
         // states them, replace the target row's.
         const mcpp::platform::Resolved*         platform = nullptr);

// Expand one manifest `include_dirs` entry against the project root — the
// #249 consistency join + the expand_dir_glob the dep path uses. Exported
// (like modgraph's glob_literal_prefix) so unit tests can assert its
// native-separator contract directly; see the definition below.
std::vector<std::filesystem::path>
expand_manifest_include_entry(const std::filesystem::path& root,
                              const std::filesystem::path& inc);

// How a package is named when one part of the plan has to be matched against
// another. `CompileUnit::packageName` and `BuildAction::packageName` are both
// this, and mcpp#534's ordering edge joins them — so it is exported rather
// than re-derived at the second call site, which is how the same decision
// ends up spelled two ways.
std::string qualified_package_name(const mcpp::manifest::Manifest& manifest);

// THE WORD A PACKAGE'S SHARED LIBRARY IS NAMED BY WHERE ANOTHER PACKAGE LINKS IT
// (mcpp#975, `lib<word>.so`), by the function that names its object directory:
// `compat.sdl3` and `mcpplibs.mwrap.sdl3` both made `libsdl3.so` from a target
// named `sdl3`, and the plan wrote two rules for one file. The package is
// spelled as a dependency key spells it: a package of the default namespace by
// its bare name, which is the name its library always had (`libdepShared.so`),
// another by its namespace and name (`libcompat_sdl3.so`). A target named
// otherwise than its package keeps its name after the package's
// (`libcompat_sdl3_extra.so`). A library package keeps the word (SPEC-014
// §4.8): an image built over the library in a graph names the file it was
// linked with, and the package has to hold a file of that name.
std::string library_word(const mcpp::manifest::Manifest& manifest, const mcpp::manifest::Target& target);

// What `${mcpp.target_file:<name>}` names in `plan`: the build-dir-relative
// output of the link unit of that target name. A plan of several members may
// hold a target of one name in each of them; the name then means the unit of
// `actingMember`, the member the referring package acts for. `output` is empty
// when no unit has the name. `members` is non-empty when the name is ambiguous:
// several members define it and none of them is `actingMember`.
struct TargetFileAnswer {
    std::string              output;
    std::vector<std::string> members;
};
TargetFileAnswer resolve_target_file(const BuildPlan& plan, std::string_view name,
                                     std::string_view actingMember);

// Where the backend writes the object list of the link unit whose
// build-dir-relative output is `output` (design 2026-11-19 §8.2):
// `<out>/objects/<output><suffix>`, `.list` one absolute path per line and
// `.rsp` in response-file quoting. Absolute and generic, as every path token is.
std::filesystem::path objects_list_path(const BuildPlan& plan, std::string_view output,
                                        std::string_view suffix);

// The record of a configuration's package instances (design 2026-11-19 §11.1):
// `<outputDir>/instances.tsv`, one `<package>/<digest>\t<seconds>` line per
// instance, the time a build last used it. Which instances a plan uses now is
// stated with everything else it uses, in its `uses.list`: `mcpp clean` keeps
// what a list names, and the rest for as long as the window says.
std::map<std::string, std::int64_t> read_instances(const std::filesystem::path& outputDir);
void write_instances(const std::filesystem::path& outputDir,
                     const std::map<std::string, std::int64_t>& instances);
// `sharedPlans`: the configuration's directory is shared by plans of their own
// (design 2026-11-27 §3.7.1), and the record is read and written under its own
// lock.
void record_instances(const std::filesystem::path& outputDir, const std::vector<std::string>& used,
                      bool sharedPlans = false);
// The values of the lines `<word> <value>` of a `uses.list`.
std::vector<std::string> uses_of(const std::filesystem::path& list, std::string_view word);
// A build that ran the graph in `stateDir` without planning used the plan and
// its instances now. The time of its `uses.list` is the plan's last use.
void record_replay(const std::filesystem::path& outputDir, const std::filesystem::path& stateDir);

// Writes the plan's `resolution.json` and, for a plan with a directory of its
// own, the configuration's copy: each replaced whole, so plans that finish at
// once leave one plan's record in the output directory, never a mix of two.
void write_resolution(const BuildPlan& plan, std::string_view text);

// Replaces `${mcpp.objects:<name>}` and `${mcpp.objects_rsp:<name>}` in `s`
// with `objects_list_path` of the unit `resolve_target_file` names, records the
// unit in `units` once, and a name no unit has, or several members define, in
// the two sets the refusal reads. True when `s` held either token.
bool substitute_objects_tokens(const BuildPlan& plan, std::string& s, std::string_view actingMember,
                               std::vector<std::string>& units,
                               std::set<std::string>& unresolved,
                               std::map<std::string, std::vector<std::string>>& ambiguous);

// The references an action's arguments made that the plan cannot answer, as
// the refusal a user reads: names no link unit has (`unresolvedTargets`), names
// several members define for a package that acts for none of them
// (`ambiguousTargets`, from `resolve_target_file`), and `${mcpp.artifact:}`
// references no requested artifact matches (`unresolvedArtifacts`).
std::expected<void, std::string> refuse_unresolved_references(
    const BuildPlan& plan, const std::set<std::string>& unresolvedTargets,
    const std::map<std::string, std::vector<std::string>>& ambiguousTargets,
    const std::set<std::string>& unresolvedArtifacts);

// The references an action's arguments made that its role or this run cannot
// answer: `${mcpp.stage_dir}` where no tree is staged (`stageDirNoPass`; the
// package several packed members reach is `stageDirShared`, the stage's own
// reason `stageDirWhy`), and `${mcpp.stage_dir}` or `${mcpp.objects:<name>}`
// used by a role that runs before what it names. Each set holds action ids.
struct ActionRoleReferences {
    std::set<std::string> stageDirNoPass, stageDirWrongRole, objectsWrongRole;
    std::string stageDirWhy, stageDirShared;
};
std::expected<void, std::string> refuse_action_roles(const ActionRoleReferences& r);

// The objects a package contributes to an image that links it whole: its
// module units, which link unconditionally, then its implementation units, in
// plan order. A shared library that carries a private copy of a graph C++
// runtime takes the runtime package's objects through this (#641).
std::vector<std::filesystem::path>
package_link_objects(const BuildPlan& plan, std::string_view packageName);

// mcpp#426: does this link unit contain any C++ at all? An object the plan did
// not compile (an action's output, a staged std module object) has no declared
// language and counts as C++: a wrong "no" is an undefined-symbol link failure,
// a wrong "yes" is a C++ driver on a C link. The ninja emitter chooses the
// driver and the C++ runtime slot with this, and the refusal of a C++ shared
// library without a C++ runtime reads the same answer (#641).
bool link_unit_holds_cxx(const BuildPlan& plan, const LinkUnit& lu);

// Does an image of `kind` load a shared library that shares the process's
// run-time? One of this plan that holds C++, directly or through another
// shared library of the plan, answered from the link edges the plan declares
// (a consumer lists each shared library it links among its implicit inputs),
// so it is the process the build will produce and not a guess about it. Where
// a package supplies the run-time built (`BuildPlan::builtRuntime`) it is the
// C library too, so any shared library counts, and so does an image a package
// carries that needs it, and a shared library with a C++ interface that a
// package supplies built (`packaged`). The C++ runtime contract of programs and
// tests reads this (#646 F3a); the refusal of a stated split asks of the
// build's own libraries alone, so a statement made for a package made earlier
// keeps its meaning.
bool image_loads_cxx_shared_library(const BuildPlan& plan, LinkUnit::Kind kind, bool packaged = true);

// WHETHER TWO NAMES THAT DIFFER ONLY IN CASE NAME ONE FILE in `dir`: asked of
// the file system that holds it (its nearest existing ancestor), once per
// directory, by a probe rather than by the name of a system -- a volume of
// either kind is mounted on every system. A directory that cannot be probed
// is read as distinguishing case.
bool folds_case(const std::filesystem::path& dir);
// The text two output paths are compared by: folded to lower case where the
// file system does not distinguish case. Every check that two products would
// write one file compares through it.
std::string output_key(const std::filesystem::path& p, bool foldCase);

// The `trim_paths` map (`BuildPlan::trimMap`) of the packages `keep` marks,
// `keep[i]` for `packages[i]`; every package when `keep` is empty. The fixed
// roots are always in it.
std::vector<std::pair<std::filesystem::path, std::string>>
trim_map(const std::vector<mcpp::modgraph::PackageRoot>& packages,
         const mcpp::toolchain::Toolchain& tc,
         const std::filesystem::path& outputDir,
         const std::vector<std::filesystem::path>& storeRoots,
         const std::vector<char>& keep = {});

} // namespace mcpp::build

module :private;

import mcpp.pm.patch;          // a variant's name (design 2026-11-02 §14.1)
import mcpp.build.loader_contract;
import mcpp.modgraph.glob;     // a deploy glob's fixed directory (design 2026-11-16 §4.1)
import mcpp.toolchain.cppfly;
import mcpp.toolchain.dialect;
import mcpp.toolchain.linkmodel;
import mcpp.toolchain.model;      // target_supports_full_static
import mcpp.toolchain.triple;
import mcpp.pack.abi_tag;    // which interface a packaged library has
import mcpp.pack.prebuilt;   // is_distribution_package — a shipped shared lib is not rebuilt
import mcpp.build.linked_files; // the images a package carries
import mcpp.runtime.elf;       // the name such an image is needed by
import mcpp.runtime.env_contract;
import mcpp.provider.select;
import mcpp.diag;
import mcpp.libs.contents;
import mcpp.libs.path_identity;

namespace mcpp::build {

void swap_link_group(BuildPlan& plan, BuildPlan::LinkGroup& g) {
    std::swap(plan.manifest.buildConfig.ldflags, g.ldflags);
    std::swap(plan.runtimeLibraryDirs, g.runtimeLibraryDirs);
    std::swap(plan.depRuntimeLibraryDirs, g.depRuntimeLibraryDirs);
    std::swap(plan.runtimeRequirements, g.runtimeRequirements);
    std::swap(plan.runtimeArtifacts, g.runtimeArtifacts);
    std::swap(plan.linkIntent, g.linkIntent);
    std::swap(plan.runtimeDeployFiles, g.runtimeDeployFiles);
    std::swap(plan.carriedImages, g.carriedImages);
    std::swap(plan.runtimeDlopenLibs, g.runtimeDlopenLibs);
    std::swap(plan.runtimeCapabilities, g.runtimeCapabilities);
    std::swap(plan.runtimeProviders, g.runtimeProviders);
    std::swap(plan.productDir, g.productDir);
}

} // namespace mcpp::build

namespace mcpp::build {

void collect_test_frameworks(const mcpp::manifest::Manifest& m, const std::filesystem::path& dir,
                             std::vector<TestFramework>& out) {
    for (auto const& entry : m.targets) {
        if (entry.kind != mcpp::manifest::Target::Entry) continue;
        if (entry.testGuide.empty() && !entry.testProtocol && !entry.testMain
            && entry.testCapabilities.empty() && entry.testSession.empty()) continue;
        out.push_back({
            qualified_package_name(m), m.package.version,
            std::format("{}/{}", m.package.name, entry.name), entry.testProtocol,
            entry.testGuide.empty() ? std::string{} : (dir / entry.testGuide).lexically_normal().generic_string(),
            m.package.repo, entry.testCapabilities, entry.testSession});
    }
}

std::string qualified_package_name(const mcpp::manifest::Manifest& manifest) {
    if (!manifest.package.namespace_.empty()
        && manifest.package.name.starts_with(manifest.package.namespace_ + ".")) {
        return manifest.package.name;
    }
    if (manifest.package.namespace_.empty()) return manifest.package.name;
    return manifest.package.namespace_ + "." + manifest.package.name;
}

namespace {

// A package's name as a part of a file's name.
std::string name_in_path(std::string_view s) {
    std::string out(s);
    std::ranges::replace_if(out, [](char c) { return c == '.' || c == '/'; }, '_');
    return out;
}

} // namespace

std::string library_word(const mcpp::manifest::Manifest& manifest, const mcpp::manifest::Target& target) {
    auto const& package = manifest.package;
    const auto qualified = qualified_package_name(manifest);
    const auto spelled = name_in_path(package.namespace_ == mcpp::manifest::kDefaultNamespace ? package.name : qualified);
    return target.name == package.name || target.name == qualified
        ? spelled : std::format("{}_{}", spelled, target.name);
}

bool link_unit_holds_cxx(const BuildPlan& plan, const LinkUnit& lu) {
    std::unordered_set<std::string> notCxx;
    for (auto const& cu : plan.compileUnits) {
        if (mcpp::is_cxx_like(cu.kind)) continue;
        notCxx.insert(cu.object.generic_string());
    }
    return std::ranges::any_of(lu.objects, [&](const std::filesystem::path& o) {
        return !notCxx.contains(o.generic_string());
    });
}

StaticPlacement place_static_packages(
    const std::map<std::size_t, std::vector<std::size_t>>& edges,
    const std::map<std::size_t, std::size_t>&              sharedImages,
    const std::set<std::size_t>&                           boundaries) {
    auto closure = [&](std::size_t start) {
        std::set<std::size_t> out;
        std::vector<std::size_t> stack{start};
        while (!stack.empty()) {
            const auto at = stack.back();
            stack.pop_back();
            auto it = edges.find(at);
            if (it == edges.end()) continue;
            for (auto next : it->second) {
                if (next == 0 || next == start) continue;
                if (sharedImages.contains(next) || boundaries.contains(next)) continue;
                if (out.insert(next).second) stack.push_back(next);
            }
        }
        return out;
    };
    const auto rootClosure = closure(0);
    std::map<std::size_t, std::vector<std::size_t>> owners;
    for (auto const& [shared, count] : sharedImages) {
        (void)count;
        for (auto s : closure(shared)) owners[s].push_back(shared);
    }
    StaticPlacement out;
    for (auto const& [s, images] : owners) {
        std::size_t imageCount = 0;
        for (auto p : images) imageCount += sharedImages.at(p);
        const bool root = rootClosure.contains(s);
        if (!root && images.size() == 1 && imageCount == 1)
            out.intoImage.emplace(s, images.front());
        else
            out.conflicts.push_back({ .package = s, .images = images, .root = root });
    }
    return out;
}

namespace {

// A package `mcpp pack` wrote states each leg as an artifact, and whether its interface is C++. Of the
// two forms for one target the archive is linked unless the build names the shared one. A library that
// holds a copy of the C++ run-time of its own needs none of the process's: its image says which it is.
bool needs_a_cxx_runtime(const std::filesystem::path& image) {
    const auto facts = mcpp::runtime::elf::inspect_elf_runtime(image);
    return facts && std::ranges::any_of(facts->needed, [](auto const& name) {
        return name.starts_with("libstdc++.so") || name.starts_with("libc++.so");
    });
}

bool links_a_shared_cxx_library(const mcpp::modgraph::PackageRoot& pkg,
                                const mcpp::toolchain::triple::Triple& target) {
    if (pkg.buildTimeOnly || !mcpp::pack::is_distribution_package(pkg.manifest)) return false;
    bool shared = false, archive = false;
    for (auto const& a : pkg.manifest.runtimeConfig.artifacts) {
        const auto tag = mcpp::pack::parse_abi_tag(a.abi);
        if (!tag || tag->triple != target.str() || !mcpp::pack::has_cxx_interface(pkg.manifest, pkg.root, a)) continue;
        shared |= a.role == "shared-library"
            && needs_a_cxx_runtime(a.path.is_absolute() ? a.path : pkg.root / a.path);
        archive |= a.role == "static-library";
    }
    return shared && !archive;
}

} // namespace

bool image_loads_cxx_shared_library(const BuildPlan& plan, LinkUnit::Kind kind, bool packaged) {
    std::map<std::string, const LinkUnit*> sharedByOutput;
    for (auto const& lu : plan.linkUnits)
        if (lu.kind == LinkUnit::SharedLibrary)
            sharedByOutput.emplace(lu.output.lexically_normal().generic_string(), &lu);
    const bool cLibraryToo = plan.builtRuntime.present();
    const bool outside = plan.builtRuntime.carriedUse || (packaged && plan.packagedCxxLibrary);
    if (sharedByOutput.empty() && !outside) return false;
    for (auto const& lu : plan.linkUnits) {
        if (lu.kind != kind) continue;
        if (outside) return true;
        std::vector<const LinkUnit*> stack{&lu};
        std::set<const LinkUnit*> seen;
        while (!stack.empty()) {
            const LinkUnit* at = stack.back();
            stack.pop_back();
            for (auto const& input : at->implicitInputs) {
                auto it = sharedByOutput.find(input.lexically_normal().generic_string());
                if (it == sharedByOutput.end() || !seen.insert(it->second).second) continue;
                if (cLibraryToo || link_unit_holds_cxx(plan, *it->second)) return true;
                stack.push_back(it->second);
            }
        }
    }
    return false;
}

bool folds_case(const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    static std::mutex lock;
    static std::map<fs::path, bool> asked;
    std::error_code ec;
    auto at = fs::absolute(dir, ec).lexically_normal();
    while (!at.empty() && !fs::is_directory(at, ec) && at.has_parent_path() && at.parent_path() != at)
        at = at.parent_path();
    std::lock_guard guard(lock);
    if (auto it = asked.find(at); it != asked.end()) return it->second;
    const auto lower = std::format(".mcpp-case-probe-{:x}", std::random_device{}());
    std::string upper = lower;
    for (auto& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    bool folds = false;
    if (std::ofstream(at / lower).good()) {
        folds = fs::exists(at / upper, ec);
        fs::remove(at / lower, ec);
    }
    asked.emplace(at, folds);
    return folds;
}

std::string output_key(const std::filesystem::path& p, bool foldCase) {
    auto text = p.lexically_normal().generic_string();
    if (foldCase)
        for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

namespace {

std::string sanitize_for_path(std::string_view module_name) {
    std::string s;
    s.reserve(module_name.size());
    for (char c : module_name) {
        if (c == ':') s.push_back('-');
        else          s.push_back(c);
    }
    return s;
}

// Both the naming POLICY and its formatting now live in mcpp.source_kind, so
// the planner and `mcpp pack` cannot answer "what is this object called"
// differently. This alias keeps the local spelling every call site below uses.
using mcpp::object_filename_for;

std::vector<std::string> dependency_name_candidates(
    const std::string& depName,
    const mcpp::manifest::DependencySpec& spec)
{
    std::vector<std::string> out;
    auto push = [&](std::string value) {
        if (value.empty()) return;
        if (std::find(out.begin(), out.end(), value) == out.end())
            out.push_back(std::move(value));
    };

    // A VARIANT IS NAMED AS ANOTHER PACKAGE (design 2026-11-02 §14.1): an edge
    // that carries patches reaches `<package>+p<digest>', and only that --- the
    // package without patches is another package, which this edge does not
    // reach.
    std::string variant;
    if (!spec.patches.empty()) {
        auto digest = spec.patchesDigest.empty() ? mcpp::pm::patch::set_digest(spec.patches)
                                                 : std::expected<std::string, std::string>(spec.patchesDigest);
        if (digest && !digest->empty()) variant = "+p" + digest->substr(0, 12);
        else return out;   // a patch that cannot be read reaches nothing; resolution said why
    }
    push(depName + variant);
    if (!spec.shortName.empty()) push(spec.shortName + variant);
    if (!spec.namespace_.empty() && !spec.shortName.empty()) {
        push(spec.namespace_ + "." + spec.shortName + variant);
    }
    return out;
}

// The naming this MACHINE would use for its own binaries. Correct only for a
// host-target build; passed to artifact_naming() as the fallback for an empty
// triple, and never consulted directly when a target triple is present.
mcpp::toolchain::triple::ArtifactNaming host_artifact_naming() {
    return {
        .exeSuffix            = mcpplibs::os::conventions().exe_suffix,
        .libPrefix            = mcpp::toolchain::platform::lib_prefix(),
        .staticLibExt         = mcpp::toolchain::platform::static_lib_ext(),
        .sharedLibExt         = mcpp::toolchain::platform::shared_lib_ext(),
        .sharedNeedsImportLib = (mcpplibs::os::host() == mcpplibs::os::platform::windows),
    };
}

mcpp::toolchain::triple::ArtifactNaming naming_for(const mcpp::toolchain::Toolchain& tc) {
    auto t = mcpp::toolchain::triple::parse(tc.targetTriple);
    return mcpp::toolchain::triple::artifact_naming(
        t ? *t : mcpp::toolchain::triple::Triple{}, host_artifact_naming());
}

// What the artifact is CALLED — a property of the target, not of this machine.
// Reading the host constants here made ninja declare an output the compiler
// never writes (Linux -> PE: declared `bin/foo`, produced `bin/foo.exe`), so
// the link edge could never be satisfied and reran on every build.
//
// `asSharedObject` (#622 A3) is set by the caller for an `Application` target
// exactly when `toolchain::triple::application_form(triple)` answered
// `SharedObject` — the file name derives from the link FORM, and this
// function has no triple of its own to ask, by design (it is called on the
// dependency-target axis too, where the naming has already been resolved).
// It is inert for every other kind.
std::filesystem::path target_output(const mcpp::manifest::Target& t,
                                    const mcpp::toolchain::triple::ArtifactNaming& n,
                                    bool asSharedObject = false) {
    if (t.kind == mcpp::manifest::Target::Library) {
        return std::filesystem::path("bin") /
               std::format("{}{}{}", n.libPrefix, t.name, n.staticLibExt);
    }
    if (t.kind == mcpp::manifest::Target::SharedLibrary
        || (t.kind == mcpp::manifest::Target::Application && asSharedObject)) {
        return std::filesystem::path("bin") /
               std::format("{}{}{}", n.sharedLibPrefixSet ? n.sharedLibPrefix : n.libPrefix,
                           t.library_word(), n.sharedLibExt);
    }
    return std::filesystem::path("bin") /
           std::format("{}{}", t.name, n.exeSuffix);
}

// Build and test select different targets, but share the product directory.
// Refused while planning (mcpp#1028): two products writing one file leave it
// to whichever command ran last. The message names what the user can rename:
// the test's file or directory, with an example, and the target's table.
std::optional<std::string> test_output_collision(
    const mcpp::manifest::Manifest& manifest,
    const mcpp::toolchain::triple::ArtifactNaming& naming,
    const std::filesystem::path& productDir,
    bool applicationsAreExecutables,
    bool foldCase,
    const auto& placeProgram) {
    using Target = mcpp::manifest::Target;
    std::map<std::string, const Target*> programs;
    for (const auto& t : manifest.targets) {
        if (t.kind == Target::Binary || (t.kind == Target::Application && applicationsAreExecutables))
            programs.emplace(output_key(placeProgram(target_output(t, naming)), foldCase), &t);
    }
    for (const auto& t : manifest.targets) {
        if (t.kind != Target::TestBinary) continue;
        const auto path = productDir / target_output(t, naming).lexically_relative("bin");
        const auto it = programs.find(output_key(path, foldCase));
        if (it == programs.end()) continue;
        // A test is named by its file (`tests/app.cpp`) or by its directory
        // (`tests/app/main.cpp`); the rename applies to that one.
        const std::filesystem::path main(t.main);
        auto stem = main;
        stem.replace_extension("");
        const bool byFile = stem.generic_string().ends_with(t.name);
        const auto named = byFile ? main : main.parent_path();
        auto renamed = named.parent_path() / (named.stem().string() + "_test" + named.extension().string());
        const auto& target = *it->second;
        const auto where = target.line > 0
            ? std::format("[targets.{}] in mcpp.toml, line {}", target.name, target.line)
            : std::format("the target inferred from {}, named after the package; [targets.<name>] in mcpp.toml names it", target.main);
        mcpp::build::refusal::record(mcpp::build::refusal::Code::TestOutputCollision);
        // Located at the target's table when the manifest states one: a reader
        // of the JSON diagnostic gets its `path` and `range` (docs/50 §2).
        const auto located = target.line > 0 && !manifest.sourcePath.empty()
            ? std::format("{}:{}: ", manifest.sourcePath.generic_string(), target.line) : std::string();
        return located + std::format(
            "[test-output-collision] package '{}': the test program '{}' and the executable target '{}' "
            "both write '{}'\n  help: rename the test's {} {}, e.g. to {}{}; or rename the target ({})",
            manifest.package.name, t.name, target.name, path.generic_string(),
            byFile ? "file" : "directory", named.generic_string() + (byFile ? "" : "/"),
            renamed.generic_string(), byFile ? "" : "/", where);
    }
    return std::nullopt;
}

// THE NAME A SHARED LIBRARY IS LOADED BY IN THIS BUILD'S FORM (design
// 2026-12-25, M20). A platform names its shared libraries (`[platform.link]
// shared`), and a `soname` written in ELF's form (`libx.so.1`) for a form that
// is not ELF's `.so` is not used: the library is loaded by the file's name.
bool foreign_soname(const mcpp::manifest::Target& t, const mcpp::toolchain::triple::ArtifactNaming& n) {
    if (t.soname.empty() || !n.sharedLibPrefixSet || n.sharedLibExt == ".so") return false;
    return t.soname.ends_with(".so") || t.soname.contains(".so.");
}

std::string soname_in_form(const mcpp::manifest::Target& t, const mcpp::toolchain::triple::ArtifactNaming& n) {
    return foreign_soname(t, n) ? std::string{} : t.soname;
}

// Said where the library's link is planned, naming the key and what stands.
void say_foreign_soname(const mcpp::manifest::Target& t,
                        const mcpp::toolchain::triple::ArtifactNaming& n,
                        const std::filesystem::path& output) {
    if (!foreign_soname(t, n)) return;
    mcpp::diag::warning("build/soname", std::format(
        "[targets.{}] soname = \"{}\" is an ELF .so name, and this target names its shared "
        "libraries `{}{{name}}{}`: the key is not used, and the library is loaded as `{}`",
        t.name, t.soname, n.sharedLibPrefix, n.sharedLibExt, output.filename().string()));
}

std::vector<std::filesystem::path> runtime_aliases_for_target(
    const mcpp::manifest::Target& t,
    const mcpp::toolchain::triple::ArtifactNaming& n) {
    std::vector<std::filesystem::path> aliases;
    const auto soname = soname_in_form(t, n);
    if (t.kind != mcpp::manifest::Target::SharedLibrary || soname.empty()) {
        return aliases;
    }

    auto output = target_output(t, n);
    if (soname != output.filename().string()) {
        aliases.push_back(output.parent_path() / soname);
    }
    return aliases;
}

// A unit whose object is linked because it CONTRIBUTES CODE, as opposed to a
// module interface (linked unconditionally, because its global initializers
// can matter even when no symbol of it is referenced).
//
// Kind-based rather than extension-based. One incidental fix comes with it:
// `.mm` (Objective-C++) was missing from the old list, so an Objective-C++
// object was compiled and then never linked.
bool is_implementation_source(mcpp::SourceKind kind) {
    return kind == mcpp::SourceKind::Cxx    || kind == mcpp::SourceKind::C
        || kind == mcpp::SourceKind::GasAsm || kind == mcpp::SourceKind::NasmAsm;
}

// The import library a PE shared target produces, and empty everywhere else.
//
// PE splits a shared library into two files: the `.dll` the loader opens and a
// small archive of stubs the LINKER consumes. Nothing else models that, so the
// name lives here — the link rule writes it, the consumer links it, and the
// packer ships it, all from this one answer.
//
// The two spellings are the toolchains' own conventions, not a choice:
//   mingw   lib<name>.dll.a   (ld --out-implib; keeps `.a` so -l finds it)
//   msvc    <name>.lib        (link /IMPLIB)
// The msvc spelling is the same as a static library's, which is fine because a
// target is `lib` OR `shared`, never both.
std::filesystem::path import_library_for(const mcpp::manifest::Target& t,
                                         const mcpp::toolchain::triple::ArtifactNaming& n) {
    if (t.kind != mcpp::manifest::Target::SharedLibrary || !n.sharedNeedsImportLib)
        return {};
    const bool msvc = n.libPrefix.empty();   // "" prefix + ".lib" is the msvc row
    return std::filesystem::path("bin") /
           (msvc ? std::format("{}{}", t.library_word(), n.staticLibExt)
                 : std::format("{}{}{}{}", n.libPrefix, t.library_word(),
                               n.sharedLibExt, n.staticLibExt));
}

// How a CONSUMER links against a shared library. Also a target property: PE has
// no rpath and wants an import library, Mach-O uses @loader_path, ELF uses
// $ORIGIN. Keying this on the host pointed it the wrong way under cross builds.
//
// PE now links the IMPORT LIBRARY rather than the `.dll` itself. Passing the
// `.dll` is something mingw's ld tolerates and MSVC's link.exe rejects outright,
// so the tolerant case was hiding the broken one — and "it works on the
// toolchain we happened to test" is the whole reason this path went unverified
// for so long.
//
// A PLATFORM THAT LINKS WITH THE LINKER ITSELF (`direct`, SPEC-013 §9) takes the
// file: `-Wl,` is a word of the driver's, `-l` looks for the names of ELF
// systems and not for the platform's own (`lib<name>.okso`), and its loader
// reads no run path. Measured: a shared library over another one of the same
// plan did not link.
std::vector<std::string> shared_library_link_flags(
    const mcpp::manifest::Target& t,
    const mcpp::toolchain::triple::ArtifactNaming& n,
    const mcpp::toolchain::triple::Triple& target, bool direct) {
    std::vector<std::string> flags;
    if (direct) return {target_output(t, n).generic_string()};
    const bool pe    = n.sharedNeedsImportLib;
    // WHICH RPATH SYNTAX, ASKED OF THE OBJECT FORMAT. `target.os == "macos"`
    // used to answer this and missed iOS, which links with the same ld64 and
    // wants the same `@loader_path` -- `os == "ios"` would otherwise take the
    // ELF branch below and hand `$ORIGIN` to a linker that has no such token.
    const bool macho = target.empty() ? (mcpplibs::os::host() == mcpplibs::os::platform::macos)
                                      : target.is_mach_o();
    if (pe) {
        flags.push_back(import_library_for(t, n).generic_string());
    } else {
        flags.push_back("-L" + target_output(t, n).parent_path().generic_string());
        flags.push_back(macho ? "-Wl,-rpath,@loader_path"
                              : "-Wl,-rpath,'$$ORIGIN'");
        flags.push_back("-l" + t.library_word());
    }
    return flags;
}

}  // namespace

// #249 consistency fix: expand include_dirs entries with the same
// `expand_dir_glob` the dep path (prepare.cppm) uses, so a main-manifest
// `include_dirs = ["*/include"]` glob works identically here. For a literal
// (wildcard-free) entry expand_dir_glob only returns EXISTING directories,
// whereas this helper historically joined unconditionally — keep the plain
// join as a fallback so an -I for a dir created later (e.g. by a build
// step) isn't silently dropped.
//
// Deliberately OUTSIDE the anonymous namespace: it is exported for its unit
// test (like modgraph's glob_literal_prefix), and the two
// local_include_dirs_*_for_manifest consumers below ride along so a single
// namespace split serves the whole trio.
std::vector<std::filesystem::path>
expand_manifest_include_entry(const std::filesystem::path& root,
                              const std::filesystem::path& inc)
{
    if (inc.is_absolute()) {
        // A TOML value like `C:/SDL2/include` keeps its `/` on MSVC — make
        // it native so the CDB's -I (via local_include_args) is uniform.
        auto n = inc;
        n.make_preferred();
        return { std::move(n) };
    }
    const auto glob = inc.generic_string();
    auto expanded = mcpp::modgraph::expand_dir_glob(root, glob);
    if (expanded.empty() && !mcpp::modgraph::has_wildcard(glob)) {
        // Same native-spelling rule for the bare join (see above): `root / p`
        // with a multi-segment `generated/inc` is MIXED on MSVC, and this
        // fallback exists precisely for dirs like `generated/` that a later
        // build step creates — the #390 shape.
        auto joined = root / inc;
        joined.make_preferred();
        expanded.push_back(std::move(joined));
    }
    return expanded;
}

// The other translation units of a test program of several files (`[test]
// programs = "directory"`): each compiled as the program's `main` unit is,
// with its own imports.
std::vector<CompileUnit> test_program_units(const CompileUnit& mainUnit, const mcpp::manifest::Target& t,
                                            const std::filesystem::path& root,
                                            const mcpp::ExtensionTable& extTable) {
    std::vector<CompileUnit> out;
    for (auto const& source : t.testSources) {
        CompileUnit cu = mainUnit;
        cu.source = root / source;
        cu.kind = mcpp::classify(cu.source, extTable);
        cu.object.clear();
        const auto scanned = mcpp::modgraph::scan_entry_file(cu.source, cu.packageName, extTable);
        cu.imports.clear();
        for (auto const& req : scanned.requires_) cu.imports.push_back(req.logicalName);
        cu.declaration = scanned.provides ? mcpp::modgraph::ModuleDeclaration::Unknown : scanned.declaration;
        out.push_back(std::move(cu));
    }
    return out;
}

// A test unit sees its package's own usage and then its dev-dependencies'
// (`PackageRoot::testBuild`); the package's other units see the first only.
void with_test_usage(CompileUnit& cu, const mcpp::modgraph::PackageRoot& pkg) {
    auto add = [](auto& to, auto const& from) {
        for (auto const& x : from)
            if (std::ranges::find(to, x) == to.end()) to.push_back(x);
    };
    add(cu.localIncludeDirs, pkg.testBuild.includeDirs);
    add(cu.localIncludeDirsAfter, pkg.testBuild.includeDirsAfter);
    add(cu.localIncludeDirsSystem, pkg.testBuild.includeDirsSystem);
    add(cu.packageCflags, pkg.testBuild.cflags);
    add(cu.packageCxxflags, pkg.testBuild.cxxflags);
}

std::vector<std::filesystem::path>
local_include_dirs_for_manifest(const std::filesystem::path& root,
                                const mcpp::manifest::Manifest& manifest)
{
    std::vector<std::filesystem::path> dirs;
    for (auto const& inc : manifest.buildConfig.includeDirs) {
        for (auto& d : expand_manifest_include_entry(root, inc))
            dirs.push_back(std::move(d));
    }
    return dirs;
}

// #249: same, for the -idirafter channel.
std::vector<std::filesystem::path>
local_include_dirs_after_for_manifest(const std::filesystem::path& root,
                                      const mcpp::manifest::Manifest& manifest)
{
    std::vector<std::filesystem::path> dirs;
    for (auto const& inc : manifest.buildConfig.includeDirsAfter) {
        for (auto& d : expand_manifest_include_entry(root, inc))
            dirs.push_back(std::move(d));
    }
    return dirs;
}

namespace {

// A deploy path with a wildcard of the engine's one glob dialect, which
// `glob_literal_prefix` reads the same way.
bool has_wildcard(std::string_view path) {
    return path.find_first_of("*?{[") != std::string_view::npos;
}

void append_unique_path(std::vector<std::filesystem::path>& out,
                        std::filesystem::path path)
{
    if (path.empty()) return;
    if (std::find(out.begin(), out.end(), path) == out.end())
        out.push_back(std::move(path));
}

} // namespace

std::expected<std::vector<mcpp::manifest::DeployEntry>, std::string>
expand_deploy_entry(const std::filesystem::path& root, const mcpp::manifest::DeployEntry& entry) {
    const std::string pattern = entry.from.generic_string();
    const std::string to = entry.to.empty() ? std::string(".") : entry.to;
    if (entry.from.is_absolute() || !has_wildcard(pattern))
        return std::vector<mcpp::manifest::DeployEntry>{{entry.from, to, entry.name}};
    std::vector<mcpp::manifest::DeployEntry> out;
    std::set<std::filesystem::path> seen;
    for (auto const& branch : mcpp::modgraph::expand_braces(pattern)) {
        const auto base = (root / mcpp::modgraph::glob_literal_prefix(branch)).lexically_normal();
        for (auto const& file : mcpp::modgraph::expand_glob(root, branch)) {
            if (!seen.insert(file.lexically_normal()).second) continue;
            const auto rel = file.lexically_normal().lexically_relative(base);
            auto dir = std::filesystem::path(to);
            if (rel.has_parent_path()) dir /= rel.parent_path();
            auto dirText = dir.lexically_normal().generic_string();
            if (dirText.empty()) dirText = ".";
            if (dirText.size() > 1 && dirText.ends_with('/')) dirText.pop_back();
            out.push_back({file.lexically_relative(root), dirText, entry.name});
        }
    }
    if (out.empty())
        return std::unexpected(std::format("`{}` matches no file under {}", pattern, root.generic_string()));
    if (!entry.name.empty() && out.size() != 1)
        return std::unexpected(std::format("`name` renames one file, and `{}` matches {}", pattern, out.size()));
    std::ranges::sort(out, {}, [](auto const& e) { return e.from; });
    return out;
}

ResolvedRuntimeContract resolve_runtime_contract(
    const std::vector<mcpp::modgraph::PackageRoot>& packages)
{
    ResolvedRuntimeContract out;
    auto append_string = [](std::vector<std::string>& values, std::string value) {
        if (!value.empty() && std::ranges::find(values, value) == values.end())
            values.push_back(std::move(value));
    };
    auto absolute_from = [](const std::filesystem::path& root,
                            const std::filesystem::path& value) {
        return (value.is_absolute() ? value : root / value).lexically_normal();
    };
    auto append_requirement = [&](mcpp::manifest::RuntimeRequirement value) {
        const bool duplicate = std::ranges::any_of(out.requirements,
            [&](auto const& existing) {
                return existing.kind == value.kind
                    && existing.value == value.value
                    && existing.phase == value.phase
                    && existing.requester == value.requester
                    && existing.required == value.required;
            });
        if (!duplicate) out.requirements.push_back(std::move(value));
    };

    // The libraries named, each with the height of the package that names it, and whether it stays where it is.
    struct Named { std::size_t height; std::string library; bool stays; };
    std::vector<Named> libraries;
    for (auto const& package : packages) {
        const auto id = mcpp::manifest::package_id(package.manifest.package);
        auto const& runtime = package.manifest.runtimeConfig;

        for (auto requirement : runtime.requirements) {
            requirement.requester = id;
            append_requirement(std::move(requirement));
        }
        // One compatibility train: old soname/capability lists are normalized
        // into the structured requirement shape.  They do NOT imply provider
        // ownership; only `provides` below creates a provider fact.
        for (auto const& soname : runtime.dlopenLibs) {
            append_requirement({
                .kind = "soname", .value = soname, .phase = "run",
                .requester = id, .required = true,
            });
        }
        for (auto const& capability : runtime.capabilities) {
            append_requirement({
                .kind = "capability", .value = capability, .phase = "run",
                .requester = id, .required = true,
            });
        }

        for (auto artifact : runtime.artifacts) {
            artifact.provider = id;
            artifact.path = absolute_from(package.root, artifact.path);
            const bool duplicate = std::ranges::any_of(out.artifacts,
                [&](auto const& existing) {
                    return existing.role == artifact.role
                        && existing.provider == artifact.provider
                        && existing.path == artifact.path
                        && existing.provenance == artifact.provenance
                        && existing.abi == artifact.abi
                        && existing.digest == artifact.digest
                        && existing.hostFingerprint == artifact.hostFingerprint;
                });
            if (!duplicate) out.artifacts.push_back(std::move(artifact));
        }

        for (auto const& capability : runtime.provides) {
            const bool duplicate = std::ranges::any_of(out.providers,
                [&](auto const& existing) {
                    return existing.capability == capability
                        && existing.provider == id;
                });
            if (!duplicate) out.providers.push_back({capability, id});
        }

        // A WORD OF THE LINKER'S SAYS HOW IT TAKES WHAT FOLLOWS (`-Wl,--start-group`, `--whole-archive`,
        // `-Bstatic`), so from the first of them on a package's list is one piece.
        bool stays = false;
        for (auto const& library : runtime.linkIntent.libraries) {
            stays = stays || library.starts_with('-');
            const std::filesystem::path asPath(library);
            const bool explicitPath = !library.starts_with('-')
                && (asPath.is_absolute() || asPath.has_parent_path()
                    || asPath.has_extension());
            if (!library.empty())
                libraries.push_back({package.linkHeight, explicitPath ? absolute_from(package.root, asPath).string()
                                                                      : library, stays});
        }
        for (auto const& framework : runtime.linkIntent.frameworks)
            append_string(out.linkIntent.frameworks, framework);
        auto append_paths = [&](auto const& input, auto& output) {
            for (auto const& path : input)
                append_unique_path(output, absolute_from(package.root, path));
        };
        append_paths(runtime.linkIntent.linkLibraryDirs,
                     out.linkIntent.linkLibraryDirs);
        append_paths(runtime.linkIntent.transitiveNeededDirs,
                     out.linkIntent.transitiveNeededDirs);
        append_paths(runtime.linkIntent.runtimeSearchDirs,
                     out.linkIntent.runtimeSearchDirs);
        // The package's required `dlopen` sonames, with the directories its own
        // shared objects are linked from and found in.
        {
            std::vector<std::filesystem::path> dirs;
            append_paths(runtime.linkIntent.linkLibraryDirs, dirs);
            append_paths(runtime.linkIntent.runtimeSearchDirs, dirs);
            for (auto const& r : out.requirements) {
                if (r.kind != "soname" || !r.required || r.phase != "run" || !(r.requester == id)) continue;
                const bool listed = std::ranges::any_of(out.dlopen, [&](auto const& d) {
                    return d.soname == r.value && d.requester == id.canonical();
                });
                if (!listed) out.dlopen.push_back({ r.value, id.canonical(), dirs });
            }
        }
        // A `deploy_files` entry is the string form of a `deploy` entry: a glob
        // is expanded by the same rule; a literal path keeps its own list.
        std::vector<mcpp::manifest::DeployEntry> entries;
        for (std::size_t i = 0; i < runtime.linkIntent.deployFiles.size(); ++i) {
            auto const& f = runtime.linkIntent.deployFiles[i];
            if (f.is_absolute() || !has_wildcard(f.generic_string())) {
                append_unique_path(out.linkIntent.deployFiles, absolute_from(package.root, f));
                continue;
            }
            auto expanded = expand_deploy_entry(package.root, {f, ".", {}});
            if (!expanded) {
                out.errors.push_back(std::format("{}: runtime.deploy_files[{}]: {}", package.manifest.package.name, i + 1, expanded.error()));
                continue;
            }
            entries.insert(entries.end(), expanded->begin(), expanded->end());
        }
        // `runtime.deploy` (#615): the source resolves against the package that
        // declared it; the destination stays relative, because it is relative
        // to an executable this package has not seen.
        //
        // `absolute_from` ALREADY DOES NOT RE-ROOT AN ABSOLUTE PATH (see its
        // definition above): `value.is_absolute() ? value : root / value`. A
        // manifest-sourced `entry.from` is never absolute — the TOML reader's
        // `deploy_path_problem("from", from, false)` refuses one — but a
        // `mcpp::deploy()` directive's `from` (#622 A4) is resolved to an
        // absolute path by the directive table before it ever reaches this
        // manifest, because it may be an action's own declared output. Both
        // shapes pass through this one line correctly without it knowing
        // which one it was handed.
        for (std::size_t i = 0; i < runtime.linkIntent.deploy.size(); ++i) {
            auto expanded = expand_deploy_entry(package.root, runtime.linkIntent.deploy[i]);
            if (!expanded) {
                out.errors.push_back(std::format("{}: runtime.deploy[{}]: {}", package.manifest.package.name, i + 1, expanded.error()));
                continue;
            }
            entries.insert(entries.end(), expanded->begin(), expanded->end());
        }
        for (auto& entry : entries) {
            mcpp::manifest::DeployEntry resolved{
                absolute_from(package.root, entry.from), entry.to, entry.name};
            const bool seen = std::ranges::any_of(out.linkIntent.deploy,
                [&](auto const& e) {
                    return e.from == resolved.from && e.to == resolved.to && e.name == resolved.name;
                });
            if (!seen) out.linkIntent.deploy.push_back(std::move(resolved));
        }
        // Legacy library_dirs means run-time discovery only.  It deliberately
        // does not enter linkLibraryDirs; callers that need -L must opt into
        // the structured field.
        append_paths(runtime.libraryDirs, out.linkIntent.runtimeSearchDirs);
    }
    // A static library answers what stands before it on the line: the libraries of a package come before
    // those of the packages it depends on, and one that several name stands where the last of them names it.
    std::ranges::stable_sort(libraries, std::ranges::greater{}, [](auto const& named) { return named.height; });
    for (std::size_t i = 0; i < libraries.size(); ++i) {
        auto const& named = libraries[i];
        const bool again = !named.stays && std::ranges::any_of(libraries | std::views::drop(i + 1),
            [&](auto const& later) { return later.library == named.library; });
        if (!again) out.linkIntent.libraries.push_back(named.library);
    }
    return out;
}

// The run-time search closure of everything this plan will link, in the order
// the loader will consult it, tagged with where each directory came from.
//
// ONE assembly, three producers. Payload directories come from the toolchain
// link model, package directories from the resolved LinkIntent, and the SubOS
// farm from the RuntimeBinding — and the farm is the addition that closes the
// gap this whole change exists for: mcpp already passes `--sysroot=<subos>` on
// the compile AND link lines, so `-lGL` resolves out of `<subos>/lib` with no
// flags from the user, while the RUN-time path was derived from payload
// directories alone. Link succeeded, the artifact could not start.
//
// FARM LAST, and it is the only invariant here. `<subos>/lib` is a symlink
// view rewritten by every `xlings install`; payload directories are written
// once and never touched. Payload-first keeps libc / libm / libstdc++ resolving
// from the pinned payload and leaves the farm to supply only what nothing else
// does. Farm-first would let a later install silently change which libc an
// ALREADY LINKED artifact loads. `search::ordered` is what enforces it, and
// e2e 219 asserts it on the produced ELF rather than on this code.
std::vector<mcpp::runtime::search::Dir> runtime_search_closure(
    const BuildPlan& plan,
    const mcpp::runtime::RuntimeBinding& binding) {
    using mcpp::runtime::search::Dir;
    using mcpp::runtime::search::Origin;

    // PAYLOAD DIRECTORIES COME FROM THE SAME FUNCTION THAT EMITS THEM.
    //
    // `resolve_link_model` is a pure function of the toolchain and is what
    // `flags.cppm` renders as `-L`/`-Wl,-rpath` for the C runtime; asking it
    // here is how the record and the artifact stay the same list. Deriving
    // them a second way is what made the first version of this record show a
    // one-entry closure while the artifact carried three — `linkRuntimeDirs`
    // is populated for CLANG ONLY, so on GCC it is simply empty and the
    // payloads arrive through the link model instead.
    //
    // Both are read, in the order `flags.cppm` concatenates them.
    std::vector<Dir> closure;
    for (auto const& dir : mcpp::toolchain::resolve_link_model(plan.toolchain).libDirs)
        closure.push_back({dir, Origin::Payload});
    for (auto const& dir : plan.toolchain.linkRuntimeDirs)
        closure.push_back({dir, Origin::Payload});
    for (auto const& dir : plan.linkIntent.runtimeSearchDirs)
        closure.push_back({dir, Origin::Package});

    // TWO GUARDS, both about "will this artifact ever run here".
    //
    //   format   DT_RPATH exists on ELF only. Mach-O and PE get nothing rather
    //            than a branch in every consumer — the same shape
    //            `loader_contract` uses for the tag half of this contract.
    //   host     The farm belongs to THIS host's SubOS, and a SubOS is a
    //            (os, arch, libc) triple's worth of libraries. A cross target
    //            must match all three or the path is inert at best and points
    //            at the wrong architecture's — or the wrong C library's —
    //            objects at worst. `x86_64-linux-musl` is the case that makes
    //            the libc axis load-bearing: same OS, same arch, and a glibc
    //            farm on a musl program's search path is exactly the payload
    //            mixing rule B exists to prevent. (Today that target is also
    //            `linkage = "static"`, so the flag is inert — measured: no
    //            dynamic section at all. The guard is for the day it is not.)
    const auto triple = [&] {
        auto t = mcpp::toolchain::triple::parse(plan.toolchain.targetTriple);
        return t ? *t : mcpp::toolchain::triple::Triple{};
    }();
    // `!= "macos" && != "windows"` READ AS "ELF" BY EXCLUSION, WHICH IS THE
    // ONE ANSWER THAT MUST NEVER BE REACHED BY EXCLUDING EVERYTHING ELSE:
    // iOS and wasm32-emscripten both satisfy that double negative (their `os`
    // is `ios` / `emscripten`, neither string), so this line called an iOS
    // Mach-O and a wasm module ELF and would have handed both a DT_RPATH
    // mechanism neither format has. Asked of `object_format()` directly, the
    // single derivation, instead.
    const bool elfTarget = triple.empty()
        ? (mcpplibs::os::host() == mcpplibs::os::platform::linux)
        : (triple.object_format() == mcpp::toolchain::triple::ObjectFormat::Elf);

    // THE ARTIFACT'S OWN DIRECTORY — `$ORIGIN` (#415).
    //
    // It is emitted onto the link line by `shared_library_link_flags`, on a
    // per-unit channel that never came through here, so the record and the
    // artifact's DT_RPATH were STRUCTURALLY not comparable: e2e 219 had to
    // special-case `$ORIGIN` to compare them at all, and that exception was
    // the shape of the gap rather than a detail of the test.
    //
    // Recorded, not emitted: the link flag still comes from the same place it
    // did. This closes the record, not the producer — making the closure the
    // sole rpath producer means teaching it per-unit scope, which is a much
    // larger change for a much smaller gain.
    //
    // ELF only, matching the guard below: `$ORIGIN` is the ELF spelling, and a
    // format that gets no DT_RPATH gets no entry either.
    //
    // AND ONLY WHEN SOMETHING ACTUALLY EMITS IT. `$ORIGIN` comes from
    // `shared_library_link_flags`, i.e. per CONSUMER of a shared library — a
    // project with no shared library never gets one. Recording it
    // unconditionally would swap this issue's asymmetry for its mirror image:
    // the record would carry an entry the artifact does not, and e2e 219 would
    // still need an exception to compare them. The point is that no exception
    // is needed in either direction.
    const bool buildsSharedLib = std::ranges::any_of(
        plan.linkUnits, [](const LinkUnit& lu) {
            return lu.kind == LinkUnit::SharedLibrary;
        });
    if (elfTarget && buildsSharedLib && !plan.outputDir.empty())
        closure.push_back({plan.outputDir / "bin", Origin::Artifact});
    // The binding names its libc as `<family>@<version>`; the triple names it
    // as an ABI env (`gnu` ⇒ glibc). A MISMATCH must be PROVEN, not assumed:
    // an undeclared SubOS has no runtime identity at all, and refusing its own
    // library view because it did not describe itself would be the same
    // absence-read-as-contradiction this change exists to remove. Unknown on
    // either side ⇒ no evidence of a mismatch ⇒ the os/arch guards decide.
    const auto bindingLibcFamily =
        binding.runtimeId.substr(0, binding.runtimeId.find('@'));
    const auto targetLibcFamily = triple.env.empty()
        ? std::string{} : (triple.env == "gnu" ? "glibc" : triple.env);
    const bool libcMismatch = !bindingLibcFamily.empty()
        && !targetLibcFamily.empty()
        && targetLibcFamily != bindingLibcFamily;
    const bool hostTarget = binding.platform == "linux"
        && !libcMismatch
        && (triple.empty()
            || (triple.os == "linux"
                && (triple.arch.empty() || triple.arch == binding.arch)));
    if (elfTarget && hostTarget)
        for (auto const& dir : binding.searchDirs)
            closure.push_back({dir, Origin::SubosFarm});

    return mcpp::runtime::search::ordered(std::move(closure));
}

void merge_runtime_binding_contract(
    BuildPlan& plan,
    const mcpp::runtime::RuntimeBinding& binding) {
    auto package_id = [](const mcpp::provider::runtime_info::PackageIdentity& value) {
        return mcpp::manifest::PackageId{
            .namespace_ = value.namespace_,
            .name = value.name,
            .version = value.version,
            .sourceProvenance = value.source,
        };
    };

    std::vector<RuntimeCapabilityProvider> selected;
    for (auto const& provider : binding.runtimeProviders) {
        RuntimeCapabilityProvider value{
            .capability = provider.capability,
            .provider = package_id(provider.provider),
        };
        if (std::ranges::none_of(selected, [&](auto const& existing) {
                return existing.capability == value.capability
                    && existing.provider == value.provider;
            }))
            selected.push_back(std::move(value));
    }
    // xlings' selected providers are authoritative and therefore precede
    // descriptor-declared fallback/provider facts.
    for (auto it = selected.rbegin(); it != selected.rend(); ++it) {
        if (std::ranges::none_of(plan.runtimeProviders, [&](auto const& existing) {
                return existing.capability == it->capability
                    && existing.provider == it->provider;
            }))
            plan.runtimeProviders.insert(plan.runtimeProviders.begin(), *it);
    }

    for (auto const& artifact : binding.runtimeArtifacts) {
        mcpp::manifest::RuntimeArtifact value{
            .role = artifact.role,
            .provider = package_id(artifact.provider),
            .path = artifact.path.lexically_normal(),
            .provenance = artifact.provenance,
            .abi = artifact.abi,
            .digest = artifact.digest,
            .hostFingerprint = artifact.hostFingerprint,
        };
        if (std::ranges::none_of(plan.runtimeArtifacts, [&](auto const& existing) {
                return existing.role == value.role
                    && existing.provider == value.provider
                    && existing.path == value.path
                    && existing.provenance == value.provenance
                    && existing.abi == value.abi
                    && existing.digest == value.digest
                    && existing.hostFingerprint == value.hostFingerprint;
            }))
            plan.runtimeArtifacts.push_back(std::move(value));
    }

    plan.runtimeSearch = runtime_search_closure(plan, binding);
}

// True if `src` defines a top-level `int main(` / `auto main(` entry point.
// Comments and string/char/raw-string literals are stripped first, so test
// fixtures that embed `"int main() {...}"` or R"(int main(){})" don't
// false-positive (that misfire chose archive linking for a no-main test →
// gtest_main.o not pulled by MSVC lld-link → LNK1561). Heuristic but robust;
// worst case is a sub-optimal archive-vs-inline choice, never a miscompile.
bool path_is_under_any(const std::filesystem::path&              p,
                       const std::vector<std::filesystem::path>& roots)
{
    // Empty = unrelated (different roots/drives). ".." or a "../" prefix =
    // outside. Everything else — including "." for the root itself — is in.
    auto inside = [](const std::filesystem::path& a,
                     const std::filesystem::path& b) {
        auto s = a.lexically_normal()
                  .lexically_relative(b.lexically_normal())
                  .generic_string();
        return !s.empty() && s != ".." && !s.starts_with("../");
    };
    for (auto const& root : roots) {
        if (root.empty()) continue;
        if (inside(p, root)) return true;
        // Retry as objects (SPEC-020). Lexical is the PRIMARY answer (it is
        // the only one that survives a symlinked store), but it also requires
        // the two paths to be spelled the same way, and mcpp's home is reached
        // through more than one spelling on Windows (HOME vs USERPROFILE, drive
        // letter case, 8.3 names). Both comparisons answer the same question
        // under different equivalence relations, and either "yes" is sufficient
        // evidence that the payload was installed into a store — so a spelling
        // difference degrades to a slower build, never to a wrong one.
        if (mcpp::libs::path_identity::within(p, root)) return true;
    }
    return false;
}

// A preprocessor condition's value as far as a source's text decides it: true,
// false, or unknown (nullopt). A name the compiler or the platform predefines
// (one beginning with `_`) is unknown; every other name is not defined, as no
// command defines the switches a library guards its own tools with (zlib's
// MAKECRCH, QuickJS's TEST).
namespace main_scan {

struct Expr {
    std::string_view text;
    std::size_t at = 0;
    bool failed = false;

    void blank() { while (at < text.size() && (text[at] == ' ' || text[at] == '\t')) ++at; }
    bool take(std::string_view op) {
        blank();
        if (text.substr(at, op.size()) != op) return false;
        at += op.size();
        return true;
    }
    std::string name() {
        blank();
        std::size_t from = at;
        while (at < text.size() && (std::isalnum(static_cast<unsigned char>(text[at])) || text[at] == '_')) ++at;
        return std::string(text.substr(from, at - from));
    }
    static bool reserved(std::string_view n) { return !n.empty() && n.front() == '_'; }

    std::optional<long long> primary() {
        blank();
        if (take("(")) {
            auto v = ternary();
            if (!take(")")) failed = true;
            return v;
        }
        if (take("!")) {
            auto v = primary();
            return v ? std::optional<long long>(!*v) : std::nullopt;
        }
        if (take("-")) {
            auto v = primary();
            return v ? std::optional<long long>(-*v) : std::nullopt;
        }
        if (at < text.size() && std::isdigit(static_cast<unsigned char>(text[at]))) {
            long long v = 0;
            const bool hex = text.substr(at, 2) == "0x" || text.substr(at, 2) == "0X";
            if (hex) at += 2;
            const auto from = at;
            while (at < text.size() && std::isxdigit(static_cast<unsigned char>(text[at]))) ++at;
            std::from_chars(text.data() + from, text.data() + at, v, hex ? 16 : 10);
            while (at < text.size() && std::isalpha(static_cast<unsigned char>(text[at]))) ++at;   // 1L, 2u
            return v;
        }
        const auto n = name();
        if (n.empty()) { failed = true; return std::nullopt; }
        if (n == "defined") {
            const bool paren = take("(");
            const auto m = name();
            if (paren && !take(")")) failed = true;
            return reserved(m) ? std::nullopt : std::optional<long long>(0);
        }
        blank();
        if (at < text.size() && text[at] == '(') {   // a function-like macro: its value is the macro's
            int depth = 0;
            do {
                depth += text[at] == '(' ? 1 : text[at] == ')' ? -1 : 0;
                ++at;
            } while (at < text.size() && depth > 0);
            return std::nullopt;
        }
        return reserved(n) ? std::nullopt : std::optional<long long>(0);
    }
    template <class Next, class Apply>
    std::optional<long long> binary(Next next, std::initializer_list<std::string_view> ops, Apply apply) {
        auto lhs = next();
        for (bool more = true; more && !failed;) {
            more = false;
            for (auto op : ops) {
                blank();
                // `&&` is not `&`, `<=` is not `<`: the longer operators are listed first.
                if (!take(op)) continue;
                lhs = apply(op, lhs, next());
                more = true;
                break;
            }
        }
        return lhs;
    }
    static std::optional<long long> arith(std::string_view op, std::optional<long long> a, std::optional<long long> b) {
        if (!a || !b) return std::nullopt;
        if (op == "*") return *a * *b;
        if (op == "/") return *b ? std::optional<long long>(*a / *b) : std::nullopt;
        if (op == "+") return *a + *b;
        if (op == "-") return *a - *b;
        if (op == "<=") return *a <= *b;
        if (op == ">=") return *a >= *b;
        if (op == "<") return *a < *b;
        if (op == ">") return *a > *b;
        if (op == "==") return *a == *b;
        return *a != *b;
    }
    std::optional<long long> product() { return binary([&] { return primary(); }, {"*", "/"}, arith); }
    std::optional<long long> sum() { return binary([&] { return product(); }, {"+", "-"}, arith); }
    std::optional<long long> relation() { return binary([&] { return sum(); }, {"<=", ">=", "<", ">"}, arith); }
    std::optional<long long> equality() { return binary([&] { return relation(); }, {"==", "!="}, arith); }
    std::optional<long long> conjunction() {
        return binary([&] { return equality(); }, {"&&"}, [](auto, auto a, auto b) -> std::optional<long long> {
            if ((a && !*a) || (b && !*b)) return 0;
            if (a && b) return 1;
            return std::nullopt;
        });
    }
    std::optional<long long> disjunction() {
        return binary([&] { return conjunction(); }, {"||"}, [](auto, auto a, auto b) -> std::optional<long long> {
            if ((a && *a) || (b && *b)) return 1;
            if (a && b) return 0;
            return std::nullopt;
        });
    }
    std::optional<long long> ternary() {
        auto c = disjunction();
        if (!take("?")) return c;
        auto t = ternary();
        if (!take(":")) failed = true;
        auto f = ternary();
        if (!c) return t == f ? t : std::nullopt;
        return *c ? t : f;
    }
};

// The value of `#if <text>`; unknown when the text is not an expression this reads.
std::optional<bool> condition(std::string_view text) {
    Expr e{text};
    auto v = e.ternary();
    e.blank();
    if (e.failed || e.at != text.size() || !v) return std::nullopt;
    return *v != 0;
}

// One `#if` group: whether its enclosing region may be compiled, whether a
// branch of it was taken for certain, and whether one may have been.
struct Group {
    bool parent = true;
    bool certainlyTaken = false;
    bool current = true;   // the current branch may be compiled
};

// The code of a source the preprocessor may compile: the lines of branches
// whose conditions are not false, directives dropped.
std::string compiled_lines(std::string_view code) {
    std::string out;
    std::vector<Group> groups;
    auto active = [&] { return groups.empty() || (groups.back().parent && groups.back().current); };
    auto open = [&](std::optional<bool> c) {
        const bool parent = active();
        groups.push_back({parent, c.value_or(false), c.value_or(true)});
    };
    auto next_branch = [&](std::optional<bool> c) {
        if (groups.empty()) return;
        auto& g = groups.back();
        g.current = !g.certainlyTaken && c.value_or(true);
        g.certainlyTaken = g.certainlyTaken || c.value_or(false);
    };
    std::size_t at = 0;
    while (at < code.size()) {
        auto end = code.find('\n', at);
        if (end == std::string_view::npos) end = code.size();
        std::string line(code.substr(at, end - at));
        at = end + 1;
        while (!line.empty() && line.back() == '\\' && at < code.size()) {   // a continued directive
            line.pop_back();
            end = code.find('\n', at);
            if (end == std::string_view::npos) end = code.size();
            line += code.substr(at, end - at);
            at = end + 1;
        }
        const auto first = line.find_first_not_of(" \t");
        if (first == std::string::npos || line[first] != '#') {
            if (active()) out += line + '\n';
            continue;
        }
        Expr d{std::string_view(line).substr(first + 1)};
        const auto word = d.name();
        const auto rest = std::string_view(line).substr(first + 1 + d.at);
        if (word == "if") open(condition(rest));
        else if (word == "ifdef" || word == "ifndef") {
            Expr n{rest};
            const auto m = n.name();
            std::optional<bool> isDefined = Expr::reserved(m) ? std::nullopt : std::optional<bool>(false);
            open(word == "ifdef" ? isDefined : (isDefined ? std::optional<bool>(!*isDefined) : std::nullopt));
        } else if (word == "elif") next_branch(condition(rest));
        else if (word == "else") next_branch(true);
        else if (word == "endif" && !groups.empty()) groups.pop_back();
    }
    return out;
}

}  // namespace main_scan

bool source_defines_main(const std::filesystem::path& src) {
    std::ifstream is(src);
    if (!is) return false;
    const std::string raw = mcpp::libs::contents(is);
    std::string code;
    code.reserve(raw.size());
    enum State { Normal, Line, Block, Str, Chr, RawStr } st = Normal;
    std::string rawEnd;  // ")delim\"" terminator for the active raw string
    for (std::size_t i = 0; i < raw.size(); ++i) {
        char c = raw[i];
        char n = (i + 1 < raw.size()) ? raw[i + 1] : '\0';
        switch (st) {
        case Normal:
            if (c == 'R' && n == '"') {
                std::size_t j = i + 2;
                std::string delim;
                while (j < raw.size() && raw[j] != '(') delim.push_back(raw[j++]);
                rawEnd = ")" + delim + "\"";
                st = RawStr;
                i = j;  // sit on '(' ; loop ++ moves past
            } else if (c == '/' && n == '/') { st = Line; ++i; }
            else if (c == '/' && n == '*') { st = Block; ++i; }
            else if (c == '"')  { st = Str; }
            else if (c == '\'') { st = Chr; }
            else { code.push_back(c); }
            break;
        case Line:  if (c == '\n') { st = Normal; code.push_back(c); } break;
        case Block: if (c == '*' && n == '/') { st = Normal; ++i; } break;
        case Str:   if (c == '\\') ++i; else if (c == '"')  st = Normal; break;
        case Chr:   if (c == '\\') ++i; else if (c == '\'') st = Normal; break;
        case RawStr:
            if (raw.compare(i, rawEnd.size(), rawEnd) == 0) {
                st = Normal;
                i += rawEnd.size() - 1;
            }
            break;
        }
    }
    code = main_scan::compiled_lines(code);
    auto isws = [](char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
    };
    for (std::size_t i = 0; i + 4 <= code.size(); ++i) {
        if (code.compare(i, 4, "main") != 0) continue;
        std::size_t p = i;
        bool sawWs = false;
        while (p > 0 && isws(code[p - 1])) { --p; sawWs = true; }
        bool prevOk = sawWs && (
            (p >= 3 && code.compare(p - 3, 3, "int") == 0) ||
            (p >= 4 && code.compare(p - 4, 4, "auto") == 0));
        std::size_t q = i + 4;
        while (q < code.size() && isws(code[q])) ++q;
        bool nextOk = q < code.size() && code[q] == '(';
        if (prevOk && nextOk) return true;
    }
    return false;
}

// On the MSVC ABI `exports` narrows the symbols discovery found, so a target
// that turns discovery off has nothing for its patterns to narrow. The same
// manifest is valid on ELF and Mach-O, where `exports` acts on its own, so this
// is refused when an MSVC-ABI row is planned and not when the manifest loads.
std::string exports_without_discovery(const mcpp::manifest::Target& t,
                                      std::string_view package) {
    return std::format(
        "target '{}' of '{}' sets `exports` and `windows_auto_export = false`: on the "
        "MSVC ABI `exports` narrows the symbols that automatic discovery finds, and "
        "discovery is off. Declare the exports in the source (__declspec(dllexport)), "
        "or remove `windows_auto_export = false`",
        t.name, package);
}

// The `trim_paths` map (see `BuildPlan::trimMap`). A package's identity is
// its name and version -- the root package's too, so a crash report names
// `app@1.2.0/src/main.cpp` wherever it was built, and two checkouts of one
// tree embed the same paths.
std::vector<std::pair<std::filesystem::path, std::string>>
trim_map(const std::vector<mcpp::modgraph::PackageRoot>& packages,
         const mcpp::toolchain::Toolchain& tc,
         const std::filesystem::path& outputDir,
         const std::vector<std::filesystem::path>& storeRoots,
         const std::vector<char>& keep) {
    // A store is renamed under the spelling it was given: the second one of a store behind a link is what a path is
    // compared with, and the graph does not name a home by where its link leads (SPEC-020 §2).
    std::vector<std::filesystem::path> given;
    std::set<std::filesystem::path> led;
    for (auto const& store : storeRoots) {
        if (!led.contains(store)) given.push_back(store);
        if (auto real = mcpp::libs::path_identity::resolved(store); real != store) led.insert(std::move(real));
    }
    std::vector<std::pair<std::filesystem::path, std::string>> out;
    for (auto& r : mcpp::build::roots::of_build(packages, tc, outputDir, given, keep))
        out.emplace_back(std::move(r.path), std::move(r.name));
    std::ranges::stable_sort(out, {}, [](auto const& e) { return e.first.native().size(); });
    return out;
}

// A PACKAGE'S OWN UNITS ARE COMPILED AT THE STANDARD IT STATES (SPEC-004 §20), over every unit of
// the plan, the entries synthesized for its images among them. A unit that provides or imports a
// module (`import std` included), or is part of one, reads or writes a BMI, and stays at the graph's
// level. The level's word is appended to the unit's own flags, which the compile edge, the scan
// edge, compile_commands.json and the build database all read after the graph's, so one value
// reaches every command that names the unit and the later `-std=` is the one the driver takes.
//
// COMPAT(std-in-file-flags): a unit whose file flags carry a `-std=` keeps that one, the only way a
// package had to state a level before.
static void apply_own_standards(BuildPlan& plan, const std::vector<mcpp::modgraph::PackageRoot>& packages,
                                const mcpp::toolchain::Toolchain& tc) {
    std::map<std::string, mcpp::manifest::CppStandardConfig, std::less<>> own;
    for (auto const& p : packages)
        if (auto level = mcpp::manifest::implementation_standard(p.manifest); level && level->canonical != plan.cppStandard)
            own.emplace(qualified_package_name(p.manifest), std::move(*level));
    if (own.empty()) return;
    for (auto& cu : plan.compileUnits) {
        const auto it = own.find(cu.packageName);
        if (it == own.end() || !mcpp::is_cxx_like(cu.kind)) continue;
        cu.ownStandard = it->second.canonical;
        if (cu.kind != mcpp::SourceKind::Cxx || !cu.providesModule.empty() || !cu.imports.empty()
            || cu.declaration != mcpp::modgraph::ModuleDeclaration::None
            || std::ranges::any_of(cu.packageCxxflags, mcpp::manifest::starts_with_std_flag))
            continue;
        cu.atOwnStandard = true;
        cu.packageCxxflags.append_range(mcpp::toolchain::cppfly::own_level_flags(
            tc, it->second.canonical, it->second.level, plan.dialectFlags));
    }
}

// Whether the link words of `flags` decide what becomes of the debug information.
bool states_program_database(const std::vector<std::string>& flags) {
    for (auto const& flag : flags) {
        std::string words = flag;
        for (auto& c : words) c = c == ',' ? ' ' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        std::istringstream in(words);
        for (std::string word; in >> word;)
            if ((word.front() == '/' || word.front() == '-')
                && (word.substr(1) == "DEBUG" || word.substr(1).starts_with("DEBUG:") || word.substr(1).starts_with("PDB:")))
                return true;
    }
    return false;
}

// The program databases of the images of the MSVC ABI (mcpp#1144). A profile with
// debug information keeps it: `<name>.pdb` beside the image, where a debugger
// looks for it, and `<file>.pdb` where another image of the directory has that
// name (`tool.exe` beside `tool.dll`). Link words that decide it themselves
// (`/DEBUG...`, `/PDB:...`) are the project's own, and the link is left to them.
void state_program_databases(BuildPlan& plan) {
    const auto& config = plan.manifest.buildConfig;
    if (!config.debug || config.strip || states_program_database(config.ldflags)) return;
    std::set<std::filesystem::path> taken;
    for (auto& lu : plan.linkUnits) {
        if (lu.kind == LinkUnit::StaticLibrary || states_program_database(lu.linkFlags)) continue;
        lu.programDatabase = lu.output;
        lu.programDatabase.replace_extension(".pdb");
        if (!taken.insert(lu.programDatabase).second) {
            lu.programDatabase = lu.output;
            lu.programDatabase += ".pdb";
        }
    }
}

std::expected<BuildPlan, std::string>
make_plan(const mcpp::manifest::Manifest&         manifest,
         const mcpp::toolchain::Toolchain&       tc,
         const mcpp::toolchain::Fingerprint&     fp,
         const mcpp::modgraph::Graph&            graph,
         const std::vector<std::size_t>&         topoOrder,
         const std::vector<mcpp::modgraph::PackageRoot>& packages,
         const std::filesystem::path&            projectRoot,
         const std::filesystem::path&            outputDir,
         const std::filesystem::path&            stdBmiPath,
         const std::filesystem::path&            stdObjectPath,
         const std::vector<std::filesystem::path>& storeRoots,
         const mcpp::platform::Resolved*         platform)
{
    BuildPlan plan;
    // The artifacts' own compiles of shared sources (mcpp#911 G9), joined to
    // the plan's units after every link unit is formed.
    std::vector<CompileUnit> artifactVariants;
    plan.manifest         = manifest;
    plan.toolchain        = tc;
    plan.fingerprint      = fp;
    for (auto const& p : packages) plan.packageRoots.push_back(p.root);
    for (auto const& p : packages) {
        auto const& pkg = p.manifest.package;
        // A package the build program alone uses (a tool) is no part of what is packed.
        if (pkg.virtualRoot || p.buildTimeOnly) continue;
        plan.licenseSources.push_back({
            pkg.namespace_.empty() ? pkg.name : pkg.namespace_ + "." + pkg.name, p.root,
            pkg.licenseFiles.value_or(mcpp::manifest::default_license_files()),
            pkg.licenseFiles.has_value()});
    }
    plan.roots = mcpp::build::roots::of_build(packages, tc, outputDir, storeRoots);
    if (manifest.buildConfig.trimPaths)
        plan.trimMap = trim_map(packages, tc, outputDir, storeRoots);

    // The ROOT package's extension table. Only the synthesized entry main
    // needs it — every scanned unit arrives with its kind already set by the
    // scanner, using its OWN package's table.
    const auto rootExtTable =
        mcpp::extension_table_for(manifest.buildConfig.moduleExtensions,
                                  manifest.buildConfig.deviceExtensions);

    // Artifact naming and shared-library link shape are properties of the
    // TARGET. Resolved once here from tc.targetTriple (empty = host target, in
    // which case the host constants ARE the right answer) and threaded down,
    // so nothing below reaches for the host to describe an output.
    const auto targetTriple = [&] {
        auto t = mcpp::toolchain::triple::parse(tc.targetTriple);
        return t ? *t : mcpp::toolchain::triple::Triple{};
    }();
    auto naming = naming_for(tc);
    // A ROW WHOSE SUFFIX IS PART OF LOADING (N48): the template decides what
    // precedes the row's suffix, and the suffix ends the name once. Owned
    // here, since `naming` holds views and the joined suffix is new text.
    const std::string_view rowExeSuffix = naming.exeSuffix;
    const bool exeSuffixFixed = [&] {
        auto const* row = targetTriple.empty() ? nullptr
                        : mcpp::toolchain::target::find_row(targetTriple.str());
        return row && row->exeSuffixFixed;
    }();
    std::string joinedExeSuffix;
    // A PLATFORM NAMES ITS ARTIFACTS (`[platform.link] exe`, `shared`): an
    // ok image is `<name>.oke`, an image another loads `lib<name>.okso`.
    // The patterns were checked where they were read.
    // `ArtifactNaming` holds views; these are views into the platform's own
    // strings, which outlive the plan's construction.
    //
    // THE STATEMENT NAMES THEM ON EVERY ROW (design 2026-11-15 N9), with a
    // platform or without: a build program, this machine or the project that
    // names a program `{name}` is followed on a built-in row as on a
    // platform's. The row's own suffix (`.exe` of a Windows row) was appended
    // regardless where no platform was selected, and a program the project
    // named `cmd.exe` was `cmd.exe.exe` on x86_64-windows-gnu and `cmd.exe` on
    // x86_64-windows-musl. A platform's own suffix still stands against a
    // build program (`keep_platform_naming`).
    if (platform) {
        constexpr std::string_view kName = "{name}";
        auto const& l = platform->fields.link;
        if (l.exe.set && mcpp::platform::split_name_pattern(l.exe.value)) {
            const std::string_view v = l.exe.value;
            if (v.starts_with(kName)) {
                const std::string_view tail = v.substr(kName.size());
                if (exeSuffixFixed && !rowExeSuffix.empty() && !tail.ends_with(rowExeSuffix)) {
                    joinedExeSuffix = std::string(tail) + std::string(rowExeSuffix);
                    naming.exeSuffix = joinedExeSuffix;
                } else {
                    naming.exeSuffix = tail;
                }
            }
        }
        if (l.shared.set && mcpp::platform::split_name_pattern(l.shared.value)) {
            const std::string_view v = l.shared.value;
            const auto at = v.find(kName);
            naming.sharedLibPrefix    = v.substr(0, at);
            naming.sharedLibPrefixSet = true;
            naming.sharedLibExt       = v.substr(at + kName.size());
        }
    }

    // The loader-tag contract exists only where DT_RPATH/DT_RUNPATH do.
    // Mach-O and PE have neither, so they get no flag rather than a branch in
    // every consumer. Asked of `object_format()`: the exclusion form this
    // used to be (`!= "macos" && != "windows"`) answers "ELF" for any `os` it
    // does not name, which is wrong the same way for iOS and for
    // wasm32-emscripten — see the sibling derivation earlier in this file.
    const bool elfTarget = targetTriple.empty()
        ? (mcpplibs::os::host() == mcpplibs::os::platform::linux)
        : (targetTriple.object_format() == mcpp::toolchain::triple::ObjectFormat::Elf);
    auto loader_tag_flag = [&](LinkUnit::Kind kind) -> std::string {
        if (!elfTarget) return {};
        using mcpp::build::loader::Form;
        Form form;
        switch (kind) {
            case LinkUnit::Binary:
            case LinkUnit::TestBinary:    form = Form::Executable; break;
            case LinkUnit::SharedLibrary: form = Form::SharedLibrary; break;
            // An archive has no dynamic section; whoever links it gets the
            // tag for their own form.
            case LinkUnit::StaticLibrary: return {};
        }
        auto flag = mcpp::build::loader::link_flag(
            mcpp::build::loader::required_tag(form));
        return flag ? std::string(*flag) : std::string{};
    };

    // `kind = "shared"` is supported on every format mcpp targets.
    //
    // ELF gets its SONAME, Mach-O an `@rpath/<file>` install name, PE an import
    // library — and on the MSVC ABI, a GENERATED `.def`.
    //
    // The MSVC case is the one that used to be refused, and the reason was never
    // the linker (`link /DLL /IMPLIB:` has been in the rule table all along). It
    // is symbol export: MSVC exports nothing from a DLL without
    // `__declspec(dllexport)` or a `.def`, so the import library came out EMPTY
    // and consumers failed with unresolved externals naming symbols that are
    // plainly in the objects. MinGW's linker auto-exports and hides the whole
    // problem; lld-link's MSVC flavour does not, deliberately, because PE caps
    // exports at 65535.
    //
    // So mcpp writes the `.def` (`msvc_needs_def` below → a def-gen edge in the
    // backend → `/DEF:`). Two limits survive that no tool can remove, and they
    // are documented rather than discovered: a consumer still needs
    // `__declspec(dllimport)` to read exported DATA, and a class whose vtable is
    // referenced must be marked whole. Both are CMake's documented limits for
    // the same mechanism, and the answer to both is annotation.
    const bool msvcTarget = [&] {
        const std::string targetOs = targetTriple.empty()
            ? ((mcpplibs::os::host() == mcpplibs::os::platform::macos)   ? "macos"
             : (mcpplibs::os::host() == mcpplibs::os::platform::windows) ? "windows" : "linux")
            : targetTriple.os;
        // The ABI, from the toolchain rather than from `naming`: on a native
        // Windows build the host naming constants are the MSVC ones whatever the
        // toolchain is (lib_prefix is "" and static_lib_ext is ".lib" for mingw
        // too), so asking `naming` would treat MinGW as MSVC. `is_msvc_target`
        // reads the compiler's own -dumpmachine answer, which distinguishes them
        // and also covers clang driving the MSVC ABI — clang auto-exports no more
        // than link.exe does, so "which compiler binary" is the wrong question.
        return targetOs == "windows" && mcpp::toolchain::is_msvc_target(tc);
    }();
    // A TEST KEEPS WHAT IT REACHES (design 2026-11-09 §17.2): every object of
    // the package is on its link line, and a test of one module used to carry
    // all of them -- 32 MB for each of mcpp's 166 unit tests. The linker drops
    // the sections nothing references; static constructors are its roots, so
    // a case that registers itself stays. `[test] link = "objects"` keeps
    // every object whole. ELF and Mach-O through the compiler driver; MSVC's
    // link.exe, a freestanding image, a platform's ld.lld and wasm keep their
    // own link lines.
    auto keep_what_tests_reach = [&](LinkUnit& lu, const mcpp::manifest::Manifest& owner) {
        if (owner.testLink == "objects" || msvcTarget || targetTriple.is_freestanding()) return;
        // A platform that links with ld.lld itself states its own link line
        // (an ok image collects its sections there already).
        if (platform && platform->active && platform->fields.link.driver.value == "lld") return;
        if (!targetTriple.empty() && targetTriple.str().starts_with("wasm")) return;
        const bool macho = targetTriple.empty() ? (mcpplibs::os::host() == mcpplibs::os::platform::macos) : targetTriple.is_mach_o();
        lu.linkFlags.push_back(macho ? "-Wl,-dead_strip" : "-Wl,--gc-sections");
    };

    bool experimentalStd = false;
    if (auto stdCfg = mcpp::manifest::normalize_cpp_standard(manifest.package.standard)) {
        plan.cppStandard = stdCfg->canonical;
        experimentalStd  = stdCfg->experimental;
        // Spelled per-dialect ("-std=c++26" gnu vs "/std:c++latest" msvc) AND
        // per-toolchain-latest for c++latest/c++fly (raw canonical is not a
        // valid -std= spelling on GNU).
        plan.cppStandardFlag = mcpp::toolchain::cppfly::std_flag(
            tc, stdCfg->canonical, stdCfg->level);
    }
    // Graph-global dialect flags: manifest-declared ∪ c++fly gates — the same
    // merge prepare.cppm feeds the scan/std-BMI with (single source, #210).
    for (auto& f : mcpp::toolchain::cppfly::effective_dialect_flags(
             tc, experimentalStd,
             mcpp::manifest::dialect_flags(manifest.buildConfig))) {
        plan.dialectFlags += ' ';
        plan.dialectFlags += f;
    }
    // Object extension is dialect-spelled (.o vs .obj).
    const std::string_view objExt = mcpp::toolchain::dialect_for(tc).objExt;
    plan.projectRoot     = projectRoot;
    plan.outputDir       = outputDir;
    plan.stdBmiPath     = stdBmiPath;
    plan.stdObjectPath  = stdObjectPath;

    // What the runtime needs beside and around the artifacts of a set of
    // packages: the plan's, over every package, and a workspace member's,
    // over the member's closure, placed in its product directory (workspace
    // design 2026-09-29 §15). `out` is the plan or a link group; both carry
    // the same fields.
    std::vector<std::string> runtimeErrors;
    auto derive_runtime = [&](const std::vector<mcpp::modgraph::PackageRoot>& pkgs,
                              const std::filesystem::path& binDir, auto& out) {
        auto runtimeContract = resolve_runtime_contract(pkgs);
        if (runtimeErrors.empty()) runtimeErrors = runtimeContract.errors;
        out.runtimeRequirements = std::move(runtimeContract.requirements);
        out.runtimeArtifacts = std::move(runtimeContract.artifacts);
        out.linkIntent = std::move(runtimeContract.linkIntent);
        out.runtimeProviders = std::move(runtimeContract.providers);
        out.runtimeDlopenLibs = std::move(runtimeContract.dlopen);

        for (auto const& dir : out.linkIntent.runtimeSearchDirs) {
            append_unique_path(out.runtimeLibraryDirs, dir);
            append_unique_path(out.depRuntimeLibraryDirs, dir);
        }
        for (auto const& requirement : out.runtimeRequirements) {
            // Optional requirements remain first-class provenance in
            // resolution.json, but they cannot become hard ABI/doctor inputs.
            if (!requirement.required) continue;
            if (requirement.kind == "soname") {
                // Taken with the dirs the contract states for its requester below.
            } else if (requirement.kind == "capability") {
                if (std::ranges::find(out.runtimeCapabilities, requirement.value)
                    == out.runtimeCapabilities.end())
                    out.runtimeCapabilities.push_back(requirement.value);
            }
        }

        // `toDir` is a `runtime.deploy` destination, relative to the executable's
        // directory; empty and "." both mean that directory itself, which is where
        // every `deploy_files` entry goes. The check keys on the full relative
        // destination, so two files of one name in two directories do not
        // collide.
        //
        // Two sources for one destination are no longer refused HERE (SPEC-007
        // R4.2, #723): at planning time a generated source may not exist yet, so
        // its content cannot be compared. Both stay as inputs of the one
        // `stage_file` edge this destination becomes (ninja_backend.cppm), and
        // `mcpp stage` (mcpp.build.stage) is where the invariant — one
        // destination, one content — is actually checked, once the sources exist.
        // A source already listed for this destination (the ordinary case: the
        // same file reached through two graph edges) is not duplicated.
        // On a PE target a destination is compared without case
        // (DeployFile::is_destination).
        const bool peTarget = targetTriple.empty() ? (mcpplibs::os::host() == mcpplibs::os::platform::windows)
                                                   : targetTriple.is_pe();
        auto add_deploy = [&](const std::filesystem::path& source,
                              std::string_view toDir = {}, std::string_view name = {}) {
            const auto normalized = source.lexically_normal();
            auto destDir = binDir;
            if (!toDir.empty() && toDir != ".") destDir /= std::filesystem::path(toDir);
            const auto dest = destDir / (name.empty() ? source.filename() : std::filesystem::path(name));
            auto existing = std::ranges::find_if(out.runtimeDeployFiles,
                [&](auto const& value) { return value.is_destination(dest, peTarget); });
            if (existing != out.runtimeDeployFiles.end()) {
                if (std::ranges::find(existing->sources, normalized)
                    == existing->sources.end())
                    existing->sources.push_back(normalized);
                return;
            }
            out.runtimeDeployFiles.push_back({{normalized}, dest});
        };
        // Structured deploy files are explicit and platform-neutral.  Legacy
        // library_dirs keeps its one-train DLL discovery behavior below.
        for (auto const& source : out.linkIntent.deployFiles) {
            add_deploy(source);
        }
        for (auto const& entry : out.linkIntent.deploy) {
            add_deploy(entry.from, entry.to, entry.name);
        }
        // A SHARED IMAGE A PACKAGE CARRIES (design 2026-12-25, M19). The seal
        // checks an image against every image it needs, and a platform that
        // links with ld.lld itself writes no run path, so the loader finds
        // such an image beside the program. Placed under the name the image
        // is needed by.
        const bool directLink = platform && platform->active
                             && platform->fields.link.driver.value == "lld";
        const bool sealed = platform && platform->active && !platform->fields.link.seal.empty();
        if ((directLink || sealed) && naming.sharedLibPrefixSet) {
            for (auto const& pkg : pkgs) {
                if (pkg.buildTimeOnly) continue;
                for (auto const& file : mcpp::build::linked_files(pkg.manifest, pkg.root)) {
                    if (!file.filename().string().ends_with(naming.sharedLibExt)) continue;
                    if (std::ranges::find(out.carriedImages, file) != out.carriedImages.end())
                        continue;
                    out.carriedImages.push_back(file);
                    if (!directLink) continue;
                    const auto facts = mcpp::runtime::elf::inspect_elf_runtime(file);
                    add_deploy(file, {}, facts ? std::string_view(facts->soname)
                                               : std::string_view{});
                }
            }
        }
        // A DLL found in a runtime search directory is a DERIVED candidate
        // (SPEC-007 R4.3). The plan lists it and does not decide: which file sits
        // beside the program -- a declaration, the toolset's C++ runtime, or this
        // one -- is mcpp.build.runtime_placement's answer, read through
        // `CompileFlags::runtimeDeploy`. A difference between a declared file and
        // a search directory's copy is stated by the post-link placement edge,
        // once, through the edge-advice channel (mcpp.build.advice).
        //
        // Sorted within each directory: directory order is not a stable input, and
        // this list reaches build.ninja.
        for (auto const& dir : out.linkIntent.runtimeSearchDirs) {
            std::error_code dirEc;
            if (!std::filesystem::is_directory(dir, dirEc)) continue;
            std::vector<std::filesystem::path> dlls;
            for (auto const& entry : std::filesystem::directory_iterator(dir, dirEc)) {
                if (!entry.is_regular_file()) continue;
                auto ext = entry.path().extension().string();
                std::ranges::transform(ext, ext.begin(),
                    [](unsigned char c){ return std::tolower(c); });
                if (ext == ".dll") dlls.push_back(entry.path().lexically_normal());
            }
            std::ranges::sort(dlls);
            for (auto const& dll : dlls)
                out.runtimeDeployFiles.push_back(
                    {{dll}, binDir / dll.filename(),
                     BuildPlan::DeployFile::Origin::Derived});
        }
        // The same private runtime directories embedded as executable RUNPATH are
        // also needed in the process environment for libraries reached only via
        // dlopen(), because their own DT_NEEDED closure does not consult the main
        // executable's RUNPATH.
        for (auto const& dir : tc.linkRuntimeDirs) {
            append_unique_path(out.runtimeLibraryDirs, dir);
        }
        // The MSVC toolset's own redistributable CRT (#718), on the `mcpp run`/
        // `mcpp test` search path exactly as the staged copy is beside the
        // artifact (`flags.cppm`'s toolchain-coupled staging) — the two are the
        // same directory for both the cl.exe row (already inside
        // `linkRuntimeDirs` above, so this is a harmless duplicate there) and the
        // LLVM row (where `linkRuntimeDirs` holds LLVM's own directories instead
        // and would otherwise never mention it).
        if (!tc.base.msvc.redistDir.empty())
            append_unique_path(out.runtimeLibraryDirs, tc.base.msvc.redistDir);
        // The private glibc payload exists here for ONE reason: a dlopen()'d
        // library, whose own DT_NEEDED closure never consults the main
        // executable's RUNPATH, must still resolve the same libc the executable
        // was linked against. So it is only published when this build actually has
        // such a library.
        //
        // It is published through the ARTIFACT — the link model already emits
        // `-Wl,-rpath,<glibc>` alongside --dynamic-linker wherever a payload
        // exists — and never through the environment.
        // LD_LIBRARY_PATH is inherited by the whole process subtree, and a child
        // that is a HOST binary (/bin/sh, reached via popen()) loads the HOST
        // loader — PT_INTERP is baked in and no environment variable overrides it
        // — while the variable hands it the payload libc.so.6. libc and ld.so are
        // version-locked through GLIBC_PRIVATE, so the shell dies during
        // relocation, before main: glibc 2.44's libc.so.6 needs
        // `__pointer_chk_guard` from its own loader (mcpp#401), and older payloads
        // segfault in the linker instead (mcpp#291). It does NOT reproduce when
        // host and payload glibc happen to match, which is how it survived.
        //
        // process.cppm's strip_private_glibc already removes this entry from
        // mcpp's OWN children. It cannot help one hop further out — what the
        // target spawns is beyond mcpp's reach. Putting the directory in the
        // artifact's RUNPATH instead is: DT_RUNPATH reaches the object that
        // carries it and the dlopen() it performs, and nothing else.
        if constexpr (mcpp::runtime::publishes_via_environment(
                          mcpp::runtime::kPrivateLibcSearchScope)) {
            if (tc.base.payload && !out.depRuntimeLibraryDirs.empty()) {
                append_unique_path(out.runtimeLibraryDirs,
                                   tc.base.payload->glibcLib);
            }
        }
    };
    derive_runtime(packages, std::filesystem::path("bin"), plan);
    plan.packagedCxxLibrary = std::ranges::any_of(packages, [&](auto const& pkg) {
        return links_a_shared_cxx_library(pkg, targetTriple);
    });
    if (!runtimeErrors.empty()) {
        std::string text = "a runtime file cannot be placed:";
        for (auto const& e : runtimeErrors) text += "\n  " + e;
        return std::unexpected(text);
    }

    // 1a. Object addressing.
    //
    //     TWO addresses come out of one derivation here, and keeping it ONE
    //     derivation is the point (mcpp#344):
    //
    //       cu.object           where this build writes the object
    //       cu.packageObjectRel where the global cache stores it, if cacheable
    //
    //     The rule that makes them safe:
    //
    //       **A package's object layout may depend on that package and nothing
    //       else.**
    //
    //     It used to depend on the whole build. Basename disambiguation
    //     (mcpp#233) was driven by a census over EVERY unit in the graph, so
    //     `compat.zlib`'s compress.o was `obj/compress.o` in a project that
    //     pulled zlib alone and `obj/compat_zlib/zlib-1.3.2/compress.o` in one
    //     that also pulled `compat.bzip2` (which ships its own compress.c).
    //     The global cache key deliberately excludes the consumer — that is
    //     what makes cross-project sharing sound — so both layouts landed under
    //     one key and whichever project ran SECOND asked the entry for a file
    //     the first had never written. ninja rejects that at graph load with
    //     "missing and no known rule to make it", before any command runs.
    //
    //     #233 (compile edges collided), #240 (link inputs didn't follow the
    //     rename) and #344 are three products of the same machine: a layout
    //     decided by a global census. So the fix is not another place to keep
    //     in sync — it is to take dependencies out of the census entirely.
    //
    //       root package (never cached):
    //           obj/<name>.o                                  (historical)
    //           obj/<root-slug>/<mirrored relDir>/<name>.o    when the ROOT's
    //                                                         own sources
    //                                                         collide
    //       dependency package:
    //           obj/<pkg-slug>/<mirrored relDir>/<name>.o     unconditionally
    //
    //     Dependencies get no census at all. A conditional layout is exactly
    //     the state that generated this bug family, and all it buys is shorter
    //     paths; the mirrored relDir is unique by construction (two distinct
    //     files under one package root cannot share both relPath and basename),
    //     which is what the L1b assertion below still backstops.
    //
    //     The root keeps its flat layout because it is never cached and because
    //     `obj/main.o` is what every project has looked like since 0.0.1.
    //     Its census now spans only root-owned units, which is both correct
    //     (a dependency can no longer force the root to disambiguate) and
    //     sufficient (dependencies live in their own subtrees).

    // Owning package of a source. Longest matching root wins: package roots
    // nest (a workspace member lives under the workspace root) and the first
    // match would file the member's sources under the outer package. Index 0 is
    // the root project; `packages.size()` means "outside every known root",
    // which is treated as root-owned and never cached.
    //
    // `container_of` keeps the distinction `owner_of` folds away: no package
    // contains the source at all. The object address of a source outside its
    // declaring package needs it (see `outside_prefix` below).
    mcpp::libs::path_identity::Relatives places;
    auto container_of = [&](const std::filesystem::path& src)
        -> std::optional<std::size_t> {
        std::size_t best = 0;
        std::size_t bestLen = 0;
        bool found = false;
        for (std::size_t p = 0; p < packages.size(); ++p) {
            if (!places.beneath(src, packages[p].root)) continue;
            auto len = packages[p].root.generic_string().size();
            // Equal roots are a workspace plan's virtual root and the rooted
            // workspace's own package, which owns the sources (§15).
            if (!found || len > bestLen || (len == bestLen && best == 0)) {
                best = p; bestLen = len; found = true;
            }
        }
        if (!found) return std::nullopt;
        return best;
    };
    auto owner_of = [&](const std::filesystem::path& src) -> std::size_t {
        return container_of(src).value_or(0);
    };

    std::set<std::filesystem::path> scannedSources;
    std::map<std::string, int> rootBasenameCount;
    std::vector<std::size_t> unitOwner(graph.units.size(), 0);
    // A WORKSPACE PLAN'S ROOT OWNS NO SOURCE (pack drive and selection design
    // 2026-10-01, B1). Its directory is the workspace's, so a file no member
    // contains (`3rdParty/boost.ixx`, listed by a member as `../3rdParty/...`)
    // is inside it, and owning it would put the file in the root's basename
    // census: flat under `-p` of one member that lists it, below a package
    // directory under `--workspace` once a second member lists it too, and a
    // recompile at every switch (#751, GalTranslPP 3.1.3). Such a unit belongs
    // to the member that declares it, whose object addresses do not depend on
    // the rest of the graph.
    std::map<std::string, std::size_t, std::less<>> packageIndex;
    if (manifest.package.virtualRoot)
        for (std::size_t p = 1; p < packages.size(); ++p)
            packageIndex.emplace(qualified_package_name(packages[p].manifest), p);
    for (auto idx : topoOrder) {
        unitOwner[idx] = owner_of(graph.units[idx].path);
        if (unitOwner[idx] == 0 && manifest.package.virtualRoot)
            if (auto it = packageIndex.find(graph.units[idx].packageName); it != packageIndex.end())
                unitOwner[idx] = it->second;
        scannedSources.insert(graph.units[idx].path);
        if (unitOwner[idx] == 0)
            rootBasenameCount[object_filename_for(graph.units[idx].path, objExt)]++;
    }
    // mcpp#240: entry `main` sources are synthesized into compile units later
    // (during link assembly), NOT part of topoOrder — but they still occupy an
    // object path and must share ONE disambiguation census with everything
    // else root-owned. Count each root target's entry that isn't already
    // scanned (a globbed main IS scanned, so counting it again would falsely
    // disambiguate the common single-binary project).
    for (auto& t : manifest.targets) {
        if (t.main.empty()) continue;
        // `is_program()` (#622 A3): an `app` also has an entry `main` --
        // compiled as an ordinary executable entry on every row but Android,
        // and as a translation unit of the shared library there -- so it
        // occupies an object address in this census exactly as `bin` does.
        if (!t.is_program() && t.kind != mcpp::manifest::Target::Entry
            && t.kind != mcpp::manifest::Target::TestBinary) continue;
        auto entry = projectRoot / t.main;
        if (!scannedSources.contains(entry)) rootBasenameCount[object_filename_for(entry, objExt)]++;
        // A test program's other files (`[test] programs`) are compiled as its
        // entry is, and a package's program holds files of several directories
        // (`tests/b.cpp`, `tests/unit/b.cpp`): they take part in the census.
        for (auto const& source : t.testSources)
            if (!scannedSources.contains(projectRoot / source))
                rootBasenameCount[object_filename_for(projectRoot / source, objExt)]++;
    }
    // mcpp#239: fold a source's package-relative directory into an object
    // subdir that is ALWAYS downward AND shell-safe. relPath may be absolute or
    // carry `..` when the source lives outside its package root (e.g. a
    // dependency build.mcpp's OUT_DIR-generated source under
    // `.../<name>@<ver>/out/`) — pasting it straight into `obj/` both climbs
    // out of the build tree AND drags shell-hostile chars (the `@` in the deps
    // dir) into the object path, which ninja then single-quotes, breaking the
    // #235 `"$out.d"` depfile redirect. Map each component: drop the root
    // (`/`, drive) and `.`, turn `..` into `__up`, and replace any char outside
    // the portable set `[A-Za-z0-9._+-]` with `_`. The mapping is injective
    // enough to preserve the uniqueness the relPath-mirroring scheme (mcpp#233)
    // relies on (the L1b assertion backstops the residual).
    auto safe_component = [](std::string s) {
        if (s == "..") return std::string("__up");
        for (auto& c : s) {
            const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                         || (c >= '0' && c <= '9')
                         || c == '.' || c == '_' || c == '+' || c == '-';
            if (!ok) c = '_';
        }
        return s;
    };
    auto safe_object_prefix = [&](const std::string& pkg,
                                  const std::filesystem::path& relDir)
        -> std::filesystem::path {
        std::filesystem::path safe;
        for (auto const& comp : relDir) {
            if (comp.has_root_name() || comp.has_root_directory()) continue;
            auto s = comp.string();
            if (s.empty() || s == ".") continue;
            safe /= safe_component(s);
        }
        return pkg.empty() ? safe
                           : std::filesystem::path(name_in_path(pkg)) / safe;
    };
    // A SOURCE OUTSIDE ITS DECLARING PACKAGE IS ADDRESSED BY WHERE IT IS, NOT
    // BY HOW FAR IT IS FROM THAT PACKAGE (mcpp#641, item 3).
    //
    // `relPath` is relative to the package whose manifest or build program
    // named the source. When a build program names a file under another
    // package's root, mirroring that relPath spells one `__up` per directory
    // between the two roots, so the address grew with a distance that has
    // nothing to do with the file. Reported on windows-2022: a host tool's
    // `.ddi` reached 271 characters, 90 of them this mirror, and `mcpp dyndep`
    // could not open it.
    //
    // The address is instead the owning package's slug under a `__pkg`
    // component, followed by the path inside that package; a source that no
    // package contains is filed under `__ext/<hash of its directory>`. Both
    // are downward and shell-safe by construction, and the marker components
    // keep them apart from the declaring package's own mirrored directories.
    // A source inside its declaring package does not reach this function, so
    // its address is unchanged.
    auto escapes_declaring_package = [](const std::filesystem::path& relPath) {
        if (relPath.empty()) return false;
        if (relPath.is_absolute() || relPath.has_root_name()) return true;
        return *relPath.begin() == "..";
    };
    auto outside_prefix = [&](const std::filesystem::path& src)
        -> std::filesystem::path {
        // IN A WORKSPACE PLAN, BY ITS PLACE IN THE WORKSPACE (pack drive and
        // selection design 2026-10-01, B1). The package that contains the file
        // may be a member the selection does not hold, and then the virtual
        // root contains it instead: a member that lists a file of another
        // member's directory had one address under `-p` and another under
        // `--workspace`. The workspace's directory is the same in every
        // selection.
        if (manifest.package.virtualRoot)
            if (auto rel = places.beneath(src, projectRoot))
                return std::filesystem::path("__ws") / safe_object_prefix({}, rel->parent_path());
        if (auto c = container_of(src)) {
            if (auto rel = places.relative(src, packages[*c].root); !rel.empty())
                return std::filesystem::path("__pkg")
                     / name_in_path(qualified_package_name(packages[*c].manifest))
                     / safe_object_prefix({}, rel.parent_path());
        }
        // The identity of a directory, not its spelling on this code page
        // (see the path narrowing rule in mcpp-contributing).
        const auto dir = src.parent_path().lexically_normal().generic_u8string();
        const auto digest = mcpp::toolchain::hash_string(std::string_view(
            reinterpret_cast<const char*>(dir.data()), dir.size()));
        return std::filesystem::path("__ext") / digest.substr(0, 8);
    };

    // mcpp#233/#240/#344: the single source of truth for a compile unit's
    // object addresses — scanned units AND the synthesized entry main go
    // through here, so neither the link input nor the cache address can
    // diverge from the compile edge.
    struct ObjectAddress {
        std::filesystem::path object;      // relative to outputDir
        std::filesystem::path packageRel;  // inside a cache entry; empty = uncacheable
    };
    auto object_for = [&](const std::filesystem::path& src,
                          const std::string& pkg,
                          const std::filesystem::path& relPath,
                          std::size_t owner) -> ObjectAddress
    {
        const auto fname = object_filename_for(src, objExt);
        const bool escapes = escapes_declaring_package(relPath);
        if (owner == 0) {
            // Root project: never cached, historical layout preserved.
            if (rootBasenameCount[fname] > 1) {
                if (escapes)
                    return { std::filesystem::path("obj")
                           / (pkg.empty() ? std::filesystem::path{}
                                          : std::filesystem::path(name_in_path(pkg)))
                           / outside_prefix(src) / fname,
                             {} };
                return { std::filesystem::path("obj")
                       / safe_object_prefix(pkg, relPath.parent_path()) / fname,
                         {} };
            }
            return { std::filesystem::path("obj") / fname, {} };
        }

        auto slug = name_in_path(pkg.empty()
            ? qualified_package_name(packages[owner].manifest)
            : pkg);
        auto mirrored = safe_object_prefix({}, relPath.parent_path()) / fname;

        ObjectAddress addr;
        addr.object = std::filesystem::path("obj") / slug
                    / (escapes ? outside_prefix(src) / fname : mirrored);

        // The cache address additionally has to be MACHINE-independent: another
        // machine computes the same key and reads the same entry. A relPath
        // that stays inside the package root already is. One that escapes (a
        // build.mcpp OUT_DIR product living beside the payload) is re-anchored
        // at the xpkgs store root — the same `<store>`-relative trick
        // cache_key.cppm uses for include dirs — and when even that fails the
        // unit gets no address at all rather than one carrying this machine's
        // absolute paths.
        auto rels = relPath.generic_string();
        if (!relPath.empty() && !relPath.is_absolute() && !rels.starts_with("..")) {
            addr.packageRel = mirrored;
        } else {
            // Lexically — see path_is_under_any: a store built out of symlinks
            // is ordinary, and canonicalizing here would answer a different
            // question than the cacheability gate does.
            auto norm = src.lexically_normal();
            for (auto const& storeRoot : storeRoots) {
                if (storeRoot.empty()) continue;
                auto sr  = norm.lexically_relative(storeRoot.lexically_normal());
                auto srs = sr.generic_string();
                if (srs.empty() || srs == ".." || srs.starts_with("../")) continue;
                addr.packageRel = std::filesystem::path("__store")
                                / safe_object_prefix({}, sr.parent_path()) / fname;
                break;
            }
            // A file of another package that this one compiles (`embed`) is
            // addressed by that package, wherever its tree is.
            if (addr.packageRel.empty())
                if (auto by = outside_prefix(src); *by.begin() == "__pkg") addr.packageRel = by / fname;
        }
        return addr;
    };

    // EVERY PACKAGE'S C UNITS COMPILE AT THAT PACKAGE'S OWN C STANDARD (#695).
    //
    // The file-level `$cflags` carries `kDefaultCStandard`. A package whose
    // effective standard differs gets the dialect's spelling appended to its C
    // units' own flags, which the `c_object` rule reads after `$cflags`, so the
    // later `-std=` is the one the driver takes. The root is one of `packages`,
    // so its value reaches its own units and no one else's. A package's own
    // C++ standard is applied in the same way (`apply_own_standards`).
    //
    // cl.exe has a level for C11 and for C17 and otherwise its default mode,
    // which a package that declares none keeps (`msvc_c_level_words`). A level
    // it does not have is recorded here and reported once by the backend,
    // rather than dropped in silence.
    std::map<std::string, std::vector<std::string>, std::less<>> cStandardFlag;
    std::map<std::string, std::string, std::less<>> cStandardNotApplied;
    {
        const auto& cd = mcpp::toolchain::dialect_for(tc);
        const bool clDialect = cd.id == "msvc";
        for (auto const& p : packages) {
            const auto& declared = p.manifest.buildConfig.cStandard;
            if (clDialect) {
                auto words = mcpp::toolchain::msvc_c_level_words(declared);
                if (!words.empty()) cStandardFlag[qualified_package_name(p.manifest)] = std::move(words);
                else if (!declared.empty()) cStandardNotApplied[qualified_package_name(p.manifest)] = declared;
                continue;
            }
            const auto own = mcpp::manifest::effective_c_standard(declared);
            if (own == mcpp::manifest::kDefaultCStandard) continue;
            cStandardFlag[qualified_package_name(p.manifest)] = {std::format("{}{}", cd.stdPrefix, own)};
        }
    }
    std::set<std::string, std::less<>> cStandardNotAppliedSeen;
    // One application for every C unit, the scanned ones below and the entry
    // `main` a target synthesizes further down: a C entry is a unit of its
    // package like any other.
    auto apply_c_standard = [&](CompileUnit& cu) {
        if (cu.kind != mcpp::SourceKind::C) return;
        if (auto it = cStandardFlag.find(cu.packageName); it != cStandardFlag.end())
            cu.packageCflags.append_range(it->second);
        if (auto it = cStandardNotApplied.find(cu.packageName);
            it != cStandardNotApplied.end()
            && cStandardNotAppliedSeen.insert(it->first).second)
            plan.cStandardsNotApplied.push_back(
                std::format("{} ({})", it->first, it->second));
    };

    // 1. Compile units in topological order
    //
    // A device-kind source (`SourceKind::Device`) is not one of them. The
    // engine has no compile rule for it — it is compiled, if at all, by the
    // package's build program through an action (`mcpp::action`), never by a
    // `cxx_object`/`c_object` edge — so turning it into a `CompileUnit` here
    // gave every consumer of `plan.compileUnits` a unit nothing runs: a dead
    // `cxx_object` edge in `build.ninja` with no consumer, and an entry in
    // `compile_commands.json` and the S1 document naming a compiler that never
    // ran on the file (design 2026-09-27 §4.1, mcpp#724). Fixed at the source,
    // once, so ninja, the compile database and S1 agree without each needing
    // its own filter for this kind. The file itself still reaches `watch`
    // (build_database.cppm expands the sources glob directly, not through
    // `plan.compileUnits`), and it still reaches the package's build program
    // through `MCPP_DEVICE_SOURCES` (features.cpp), which is the one thing
    // that does compile it.
    for (auto idx : topoOrder) {
        auto& u = graph.units[idx];
        if (u.kind == mcpp::SourceKind::Device) continue;
        CompileUnit cu;
        cu.source = u.path;
        cu.packageName = u.packageName;
        cu.kind        = u.kind;
        cu.localIncludeDirs = u.localIncludeDirs;
        cu.localIncludeDirsAfter = u.localIncludeDirsAfter;
        cu.localIncludeDirsSystem = u.localIncludeDirsSystem;
        cu.packageCflags = u.packageCflags;
        cu.packageCxxflags = u.packageCxxflags;
        cu.packageAsmflags = u.packageAsmflags;
        {
            auto addr = object_for(u.path, u.packageName, u.relPath, unitOwner[idx]);
            cu.object           = std::move(addr.object);
            cu.packageObjectRel = std::move(addr.packageRel);
        }
        if (u.provides) {
            cu.providesModule = u.provides->logicalName;
        }
        for (auto& req : u.requires_) cu.imports.push_back(req.logicalName);
        cu.scanOverridden = u.scanOverridden;
        cu.writtenAs = u.writtenAs;
        cu.declaration    = u.declaration;
        apply_c_standard(cu);
        plan.compileUnits.push_back(std::move(cu));
    }

    // 1b. mcpp#233: uniqueness assertion. The relDir-mirroring prefix above
    // is unique by construction for any two distinct source files (see the
    // reasoning in 1a), so this should never fire — it is a defensive
    // backstop turning a would-be ninja "multiple rules generate X" hard
    // stop into a diagnosable mcpp error that names the colliding sources,
    // for any input the reasoning above didn't anticipate.
    {
        std::map<std::string, std::vector<std::filesystem::path>> byObject;
        for (auto& cu : plan.compileUnits) {
            byObject[cu.object.generic_string()].push_back(cu.source);
        }
        std::string collisions;
        for (auto& [obj, srcs] : byObject) {
            if (srcs.size() < 2) continue;
            if (!collisions.empty()) collisions += "; ";
            collisions += obj + " <- ";
            for (std::size_t i = 0; i < srcs.size(); ++i) {
                if (i) collisions += ", ";
                collisions += srcs[i].string();
            }
        }
        if (!collisions.empty()) {
            return std::unexpected(std::format(
                "internal error: object path collision after uniqueness "
                "pass (please report): {}", collisions));
        }
    }

    // 3. Compute the set of all targets' entry .cpp files. Each entry is
    //    exclusive to its target — when assembling another target's link
    //    image we must NOT pull in foreign entries (they each define
    //    `int main(...)`, causing multiple-definition link errors).
    //    A file a target names as `main` on another row is a beginning too
    //    (design 2026-10-26 §24.3): it is in no image of this row.
    std::set<std::filesystem::path> entryFilesAcrossTargets;
    // A test program's other files are its own as well (`[test] programs`).
    auto own_files = [&](const std::filesystem::path& root, const mcpp::manifest::Target& t) {
        if (!t.main.empty()) entryFilesAcrossTargets.insert(root / t.main);
        for (auto const& other : t.otherMains) entryFilesAcrossTargets.insert(root / other);
        for (auto const& source : t.testSources) entryFilesAcrossTargets.insert(root / source);
    };
    for (auto& t : manifest.targets) own_files(projectRoot, t);
    // HOW MANY TARGETS OF THE ROOT PACKAGE BEGIN AT EACH FILE (design 2026-11-10
    // E2). An entry two targets name is compiled once for the targets that give
    // it no flags of their own, and once more for each target that does, under
    // `obj/_entry/<target>/`: a target's `defines`, `cflags`, `cxxflags` and
    // `[targets.<name>.build]` reach its own beginning and no other target's.
    std::map<std::filesystem::path, std::size_t> entryUses;
    for (auto const& t : manifest.targets)
        if (!t.main.empty()) ++entryUses[projectRoot / t.main];
    auto shared_entry = [&](const std::filesystem::path& f) {
        auto it = entryUses.find(f);
        return it != entryUses.end() && it->second > 1;
    };
    for (auto const& p : packages)
        for (auto const& t : p.manifest.targets) own_files(p.root, t);

    struct SharedDepTarget {
        std::size_t                   packageIndex = 0;
        std::string                   packageName;
        // The target as its files are named (`library_word`).
        mcpp::manifest::Target        target;
        std::filesystem::path         output;
    };
    std::vector<SharedDepTarget> sharedDepTargets;
    std::set<std::string> sharedDepPackages;
    std::map<std::size_t, std::vector<std::size_t>> sharedTargetsByPackage;
    std::map<std::string, std::size_t, std::less<>> packageIndexByName;
    // #646 F1: static packages linked into a dependency's shared image instead
    // of the root's, by name and by the shared package that takes them.
    std::set<std::string> placedInImage;
    std::map<std::size_t, std::vector<std::size_t>> staticsByImagePackage;
    // A package is found by its qualified name, and by its bare name only where
    // that name is no other package's: `foo` and `ns.foo` are two packages, and
    // the bare `foo` of the second used to replace the first, so an edge to
    // `foo` reached `ns.foo` and `foo`'s objects were left out of the link
    // (mcpp#896).
    for (std::size_t i = 0; i < packages.size(); ++i)
        packageIndexByName[qualified_package_name(packages[i].manifest)] = i;
    {
        std::map<std::string, std::vector<std::size_t>, std::less<>> byBareName;
        for (std::size_t i = 0; i < packages.size(); ++i)
            byBareName[packages[i].manifest.package.name].push_back(i);
        for (auto const& [bare, holders] : byBareName)
            if (holders.size() == 1) packageIndexByName.emplace(bare, holders.front());
    }

    for (std::size_t i = 1; i < packages.size(); ++i) {
        auto const& p = packages[i];
        auto qname = qualified_package_name(p.manifest);
        // Host-only packages are built by their own sub-build. Clearing their
        // source globs does not remove the declared shared targets.
        if (p.buildTimeOnly) continue;
        // A DISTRIBUTION PACKAGE's shared target is already built — that is what
        // the package IS. Creating a link unit for it made ninja fail outright
        // with `multiple rules generate bin/libmathkit.dll`: this loop declared
        // an edge that relinks the library, and the deploy machinery declared
        // another that stages the shipped one.
        //
        // Rebuilding it would be wrong even without the collision: a
        // distribution package's `sources` are its published INTERFACE only, so
        // the relink would quietly produce a library missing every
        // implementation unit the publisher withheld.
        if (mcpp::pack::is_distribution_package(p.manifest)) continue;
        for (auto const& t : p.manifest.targets) {
            if (t.kind != mcpp::manifest::Target::SharedLibrary) continue;
            sharedDepPackages.insert(qname);
            const auto targetIndex = sharedDepTargets.size();
            // A DEPENDENCY'S SHARED LIBRARY IS NAMED BY ITS PACKAGE
            // (`library_word`). A selected member's library is the build's own
            // product and keeps its target's name; a stated `soname` is the
            // name it is loaded by either way.
            auto named = t;
            if (!p.selectedMember) named.libraryWord = library_word(p.manifest, t);
            say_foreign_soname(t, naming, target_output(named, naming));
            named.soname = soname_in_form(named, naming);
            sharedDepTargets.push_back(SharedDepTarget{
                .packageIndex = i,
                .packageName = qname,
                .target      = named,
                .output      = target_output(named, naming),
            });
            sharedTargetsByPackage[i].push_back(targetIndex);
        }
    }
    // Two libraries loaded by one name are one library to the loader: the
    // second a program finds is never loaded (`soname-collision`).
    {
        std::map<std::string, std::string> bySoname;
        for (auto const& dep : sharedDepTargets) {
            const auto name = dep.target.soname.empty() ? dep.output.filename().string() : dep.target.soname;
            auto [it, fresh] = bySoname.try_emplace(name, dep.packageName);
            if (fresh || it->second == dep.packageName) continue;
            mcpp::build::refusal::record(mcpp::build::refusal::Code::SonameCollision);
            return std::unexpected(std::format(
                "'{}' and '{}' both make a shared library loaded as '{}', and a loader loads one file "
                "by one name.\n"
                "       help: give one of the targets another `soname`, or link one of the packages "
                "statically (`linkage = \"static\"` on its dependency)",
                it->second, dep.packageName, name));
        }
    }

    // Dependency-provided optional entry objects (e.g. gtest's gtest_main.cc,
    // which defines its own `main`). A consumer must link such an object ONLY
    // when it has no `main` of its own — otherwise `duplicate symbol: main`.
    //
    // We keep ALL dependency objects INLINED (the long-standing model) and just
    // drop these specific entry objects from self-main consumers. An earlier
    // attempt linked kind="lib" deps as static archives instead, but that is not
    // viable on Windows/MSVC lld-link: (1) it won't pull an archive member just
    // to satisfy the entry point (LNK1561), and (2) archiving regular libs broke
    // transitive symbol resolution order (libarchive→lzma LNK2019 in xlings).
    // Inlining + dropping only the entry object is portable and minimal — it
    // leaves every other dependency's linkage byte-for-byte unchanged.
    //
    // SCOPE: DEV-dependencies, and what a package offers. Test frameworks (gtest, future
    // mcpplibs/native frameworks) are dev-deps; regular deps (libarchive, lzma,
    // …) must NEVER be touched — a false-positive there would drop a needed
    // object (e.g. archive_entry.o) and break normal binaries like xlings. Dev-
    // deps are absent from `mcpp build` (includeDevDeps=false) entirely, so plain
    // builds are unaffected by construction.
    //
    // Detected by scanning each dev-dep implementation source for a top-level
    // main (gtest_main.cc has one; gtest-all.cc does not). Generic: no per-
    // framework knowledge — any framework's main-providing object is handled the
    // same way.
    std::set<std::string> devDepPackages;
    for (auto const& [depName, spec] : manifest.devDependencies) {
        for (auto const& candidate : dependency_name_candidates(depName, spec)) {
            auto it = packageIndexByName.find(candidate);
            if (it != packageIndexByName.end()) {
                devDepPackages.insert(qualified_package_name(packages[it->second].manifest));
                break;
            }
        }
    }
    std::set<std::filesystem::path> depEntryMainSources;
    // Every source beneath the dev-dependencies that defines `main`, a direct
    // dev-dependency's or one beneath it (gtest_main.cc of compat.gtest beneath
    // a GoogleTest adapter): none is linked into a program that has a beginning
    // of its own. Only the tests' packages: a C library's start-up file names
    // `main` and belongs to every program.
    std::set<std::string> devOnlyPackages;
    for (auto const& p : packages)
        if (p.devOnly) devOnlyPackages.insert(qualified_package_name(p.manifest));
    std::set<std::string> testPackages = devDepPackages;
    testPackages.insert(devOnlyPackages.begin(), devOnlyPackages.end());
    // With them the mains the packages offer behind an inactive feature, of an
    // ordinary dependency too: a test-support library that depends on gtest
    // makes it one, and the tests beside it still begin where they did.
    std::set<std::filesystem::path> depMainSources;
    for (auto const& p : packages) depMainSources.insert_range(p.offeredMains);
    auto has_tests = [](const mcpp::manifest::Manifest& m) {
        return std::ranges::any_of(m.targets, [](auto const& t) {
            return t.kind == mcpp::manifest::Target::TestBinary;
        });
    };
    const bool testPlan = has_tests(manifest) || std::ranges::any_of(packages, [&](auto const& p) {
        return p.selectedMember && has_tests(p.manifest);
    });
    for (auto& cu : plan.compileUnits) {
        if (!testPlan || !testPackages.contains(cu.packageName) || !is_implementation_source(cu.kind)) continue;
        if (!source_defines_main(cu.source)) continue;
        depMainSources.insert(cu.source);
        if (devDepPackages.contains(cu.packageName)) depEntryMainSources.insert(cu.source);
    }

    std::map<std::size_t, std::vector<std::size_t>> directPackageDeps;
    for (std::size_t i = 0; i < packages.size(); ++i) {
        // THE ROOT'S EDGES LIVE IN `manifest`, NOT IN `packages[0]`.
        // `packages[0]` is snapshotted before `[feature-deps]` is folded into
        // the root's dependency map, so a dependency the root acquired through
        // an active feature is absent from it. Reading the snapshot here meant
        // a feature-activated dependency was resolved, fetched and COMPILED --
        // and then its shared library was neither linked nor named as an input,
        // so the build succeeded and the consumer failed at link with the
        // dependency's own symbols undefined. Two other readers already take
        // this branch for the same reason (see checkVersionFloors in
        // prepare.cppm).
        //
        // THE RULE, AND THE ENUMERATION BEHIND IT. Every reader of a root
        // package's dependency EDGES must read `*m`, never `packages[0]`; the
        // snapshot is for what the scan and the fingerprint need, which is
        // sources and flags. The four readers in this build were checked, not
        // sampled: prepare.cppm's linkage request already reads `m->` for the
        // root and `packages[i]` only for i >= 1, execute.cppm reads
        // `ctx.manifest` (which IS the merged root), publisher.cppm reads
        // whatever its caller hands it and wants the UNMERGED edges, because a
        // published descriptor states feature deps under the feature. This
        // site was the only one taking the snapshot for a question about
        // edges.
        auto const& edges = i == 0 ? manifest.dependencies
                                   : packages[i].manifest.dependencies;
        auto add_edges = [&](const std::map<std::string, mcpp::manifest::DependencySpec>& table) {
            for (auto const& [depName, spec] : table) {
                auto const names = dependency_name_candidates(depName, spec);
                auto hit = std::ranges::find_if(names, [&](auto const& n) {
                    auto it = packageIndexByName.find(n);
                    return it != packageIndexByName.end() && it->second != i;
                });
                if (hit == names.end()) continue;
                auto& deps = directPackageDeps[i];
                const auto depIndex = packageIndexByName.at(*hit);
                if (std::find(deps.begin(), deps.end(), depIndex) == deps.end()) deps.push_back(depIndex);
            }
        };
        add_edges(edges);
        // A test links its package's dev-dependencies: a shared one by its
        // library, as a dependency is (mcpplibs.mtest.capi's libmtest).
        if (testPlan && (i == 0 || packages[i].selectedMember))
            add_edges(i == 0 ? manifest.devDependencies : packages[i].manifest.devDependencies);
    }

    // THE PACKAGES THAT SUPPLY A LAYER OF THE TARGET are beneath every image. A
    // distribution package's library is already built.
    //
    // A KERNEL-ABI PACKAGE UNDER NO C LIBRARY OF THE GRAPH IS NOT A LAYER.
    // When the C library is the platform's (glibc, libSystem, the Windows
    // CRT), openkal-linux (-macos, -windows) is a static library over it
    // that a package (`mcpplibs.os`) depends on like any other. Treated as
    // a layer, it went into the programs only, and a shared image that
    // reached it was left with `kal_*` undefined: ELF linked it, and a
    // host that had not linked the package -- CPython importing an
    // extension module -- refused to load it (`undefined symbol:
    // kal_process_close`); Mach-O and PE refuse the link. It is beneath
    // every image when a C library of the graph (`mcpp:c-abi`, openkal-
    // musl) sits on it, and placed like any static package otherwise.
    const bool graphHasCLibrary = std::ranges::any_of(packages, [](const auto& pkg) {
        return !pkg.buildTimeOnly && std::ranges::any_of(pkg.manifest.provides, [](const std::string& p) {
            return p.starts_with("mcpp:c-abi");
        });
    });
    std::set<std::size_t> layerPackages;
    for (std::size_t i = 1; i < packages.size(); ++i)
        if (std::ranges::any_of(packages[i].manifest.provides, [&](const std::string& p) {
                if (p.starts_with("mcpp:kernel-abi")) return graphHasCLibrary;
                return p.starts_with("mcpp:") || p == "hosted-standard-library";
            }))
            layerPackages.insert(i);
    // AND OF EVERY PACKAGE'S IMAGES, WHETHER OR NOT AN EDGE NAMES THEM. The
    // root declares them, or the platform does for it (`step4b_apply_platform`);
    // the package of a program shipped through `artifacts`, or of a shared
    // library, depends on the packages it was written against. Its image was
    // linked without the C library: `undefined symbol: strlen` on an openkal
    // row (design 2026-12-25, M79).
    if (graphHasCLibrary)
        for (std::size_t i = 1; i < packages.size(); ++i) {
            if (packages[i].buildTimeOnly || layerPackages.contains(i)) continue;
            auto& deps = directPackageDeps[i];
            for (auto layer : layerPackages)
                if (!packages[layer].buildTimeOnly && !std::ranges::contains(deps, layer)) deps.push_back(layer);
        }

    // A REQUIREMENT IS AN EDGE TO THE PACKAGE THAT MEETS IT, whoever chose that
    // package. `requires = ["mcpp:kernel-abi=openkal"]` names no package, and the
    // requirer's `[defaults]` make a dependency only where nothing of the graph
    // provides the capability. Where the consumer had chosen the supplier, the
    // program such a package ships through `artifacts`, and its shared library,
    // were linked without it: every `kal_*` undefined.
    const auto met_by = [&](std::size_t i, std::size_t j) {
        return i != j && !packages[j].buildTimeOnly
            && std::ranges::any_of(packages[i].manifest.requires_, [&](const std::string& wanted) {
                   return std::ranges::contains(packages[j].manifest.provides, wanted);
               });
    };
    for (std::size_t i = 1; i < packages.size(); ++i) {
        if (packages[i].buildTimeOnly || layerPackages.contains(i)) continue;
        for (std::size_t j = 1; j < packages.size(); ++j) {
            if (!met_by(i, j)) continue;
            auto& deps = directPackageDeps[i];
            if (!std::ranges::contains(deps, j)) deps.push_back(j);
        }
    }

    // WHERE A STATIC PACKAGE UNDER A SHARED LIBRARY IS LINKED (#646 F1).
    //
    // A dependency's shared library used to be linked from its own package's
    // objects only, and every static package went into the root's images. A
    // static package reachable only through the library then lived in the
    // program, and the library bound to the program's copy at run time. ELF
    // allows that, and only for a consumer that linked the package itself:
    // measured on Linux, the same library refused `-Wl,-z,defs`, and a
    // program that did not link the package could not `dlopen` it
    // (`undefined symbol: x_answer`). Mach-O and PE resolve at link time, and
    // Android's Java host loads the library before the application.
    //
    // So a static package in exactly one shared image's closure, which the
    // root does not reach itself, is linked into that image. One that several
    // images reach has no single home and is recorded; prepare refuses it
    // where the link or load cannot succeed and reports it on ELF, where the
    // build proceeds as it always did. The root's edges include its
    // dev-dependencies: a test program that links a package directly keeps it.
    {
        auto placementEdges = directPackageDeps;
        for (auto const& [depName, spec] : manifest.devDependencies) {
            for (auto const& candidate : dependency_name_candidates(depName, spec)) {
                auto it = packageIndexByName.find(candidate);
                if (it == packageIndexByName.end() || it->second == 0) continue;
                auto& deps = placementEdges[0];
                if (std::ranges::find(deps, it->second) == deps.end())
                    deps.push_back(it->second);
                break;
            }
        }
        std::map<std::size_t, std::size_t> sharedImages;
        for (auto const& [i, targets] : sharedTargetsByPackage)
            sharedImages[i] = targets.size();
        // Two kinds of package are neither placed nor walked through. A
        // distribution package's library is already built. A package that
        // supplies a layer is beneath every image (`layerPackages`), and where
        // its objects go is the runtime contract's decision, which #641 made
        // (`cxx_runtime = { shared = "self-contained" }`).
        auto boundaries = layerPackages;
        for (std::size_t i = 1; i < packages.size(); ++i)
            if (mcpp::pack::is_distribution_package(packages[i].manifest)) boundaries.insert(i);
        auto placement = place_static_packages(placementEdges, sharedImages, boundaries);
        for (auto const& [staticIndex, sharedIndex] : placement.intoImage) {
            placedInImage.insert(qualified_package_name(packages[staticIndex].manifest));
            staticsByImagePackage[sharedIndex].push_back(staticIndex);
        }
        for (auto const& conflict : placement.conflicts) {
            StaticPlacementConflict c;
            c.package = qualified_package_name(packages[conflict.package].manifest);
            c.program = conflict.root;
            for (auto sharedIndex : conflict.images)
                for (auto targetIndex : sharedTargetsByPackage[sharedIndex])
                    c.images.push_back(sharedDepTargets[targetIndex].target.library_word());
            plan.staticPlacementConflicts.push_back(std::move(c));
        }
    }

    // One dependency's shared images on a link unit's line. `followed`: the
    // package reached the unit by its interface rather than by an edge of the
    // package linked, so an image already on the line, or the unit's own, is
    // not added again.
    auto append_shared_image = [&](LinkUnit& lu, std::size_t depIndex, bool followed, std::size_t of) {
            auto targetsIt = sharedTargetsByPackage.find(depIndex);
            if (targetsIt == sharedTargetsByPackage.end()) return;
            for (auto targetIndex : targetsIt->second) {
                auto const& dep = sharedDepTargets[targetIndex];
                if (followed && (dep.output == lu.output || std::ranges::contains(lu.implicitInputs, dep.output)))
                    continue;
                lu.implicitInputs.push_back(dep.output);
                const auto ofName = of < packages.size() ? qualified_package_name(packages[of].manifest) : std::string{};
                lu.sharedImages.push_back({dep.output, followed
                    ? std::format("its interface reaches a compile of {}", ofName)
                    : std::format("a direct dependency of {}", ofName)});
                // On PE what the consumer actually LINKS is the import library,
                // so that is the file the edge has to wait for — the `.dll`
                // above is still a prerequisite because it must exist beside the
                // exe to run, but it is not what resolves the symbols.
                if (auto imp = import_library_for(dep.target, naming); !imp.empty())
                    lu.implicitInputs.push_back(imp);
                // The SONAME alias is a prerequisite too, not a by-product: the
                // library is written as bin/libX11.so but records SONAME
                // libX11.so.6, so both the linker (resolving a transitive
                // NEEDED) and the loader look for the alias, never for the
                // plain name. Hanging it off the consumer keeps it correct
                // under explicit ninja goals — `mcpp test` names the test
                // binaries, and an alias edge that nothing depends on is
                // reachable only through `default`, so it was silently skipped
                // (0.0.104-0.0.106). The failure surfaced far away, as
                // `libX11.so: undefined reference to xcb_connect` or a test
                // exiting 127.
                for (auto const& alias : runtime_aliases_for_target(dep.target, naming))
                    lu.implicitInputs.push_back(alias);
                const bool direct = platform && platform->active && platform->fields.link.driver.value == "lld";
                auto flags = shared_library_link_flags(dep.target, naming, targetTriple, direct);
                lu.linkFlags.insert(lu.linkFlags.end(), flags.begin(), flags.end());
                // A CONSUMER IN ANOTHER DIRECTORY NEEDS THE WAY BACK. The
                // search path above is the consumer's own directory, which is
                // where the library is for a program in `bin/` and is not for
                // a test built from a subdirectory of `tests/`
                // (`bin/tests/sub/`): measured, such a test could not load a
                // graph-built shared library and exited 127. The relative
                // path from the consumer's directory to the library's is
                // added for that case only, so every consumer that shares the
                // library's directory keeps its link line.
                const auto libDir = dep.output.parent_path().lexically_normal();
                const auto unitDir = lu.output.parent_path().lexically_normal();
                if (!direct && !naming.sharedNeedsImportLib && !unitDir.empty() && libDir != unitDir) {
                    const auto rel = libDir.lexically_relative(unitDir).generic_string();
                    const bool macho = targetTriple.empty() ? (mcpplibs::os::host() == mcpplibs::os::platform::macos)
                                                            : targetTriple.is_mach_o();
                    if (!rel.empty() && rel != ".")
                        lu.linkFlags.push_back(macho
                            ? "-Wl,-rpath,@loader_path/" + rel
                            : "-Wl,-rpath,'$$ORIGIN/" + rel + "'");
                }
            }
    };

    // LINK FOLLOWS COMPILE (design 2026-11-27 §3.2.1, mcpp#1031). A package
    // whose interface reaches the compile of a unit of `packageIndex` -- a
    // module the unit imports, directly or through another module, or include
    // directories its usage requirements hand it -- is referenced by that
    // unit's object directly (a re-exported module, an inline function, a
    // template), whether or not it is a direct dependency. Under shared
    // linking only a direct dependency's library was on the line, and such a
    // reference was left undefined. The usage requirements stop at a private
    // edge, so these are the public closure and the import closure, not the
    // whole graph.
    // Asked when a link is formed, of the units planned by then: a program's
    // own main unit is planned just before its link.
    std::map<std::string, std::size_t> provider;   // module -> the first unit that provides it
    std::size_t unitsRead = 0;                      // of the units, which are only ever appended
    auto import_providers = [&](std::size_t packageIndex, std::set<std::size_t>& out) {
        for (; unitsRead < plan.compileUnits.size(); ++unitsRead)
            if (auto const& module = plan.compileUnits[unitsRead].providesModule; !module.empty())
                provider.emplace(module, unitsRead);
        const auto name = qualified_package_name(packages[packageIndex].manifest);
        std::set<std::string> seen;
        std::vector<std::string> work;
        for (auto const& cu : plan.compileUnits)
            if (cu.packageName == name) work.insert(work.end(), cu.imports.begin(), cu.imports.end());
        while (!work.empty()) {
            const auto module = std::move(work.back());
            work.pop_back();
            const auto it = provider.find(module);
            if (!seen.insert(module).second || it == provider.end()) continue;
            auto const& unit = plan.compileUnits[it->second];
            if (auto p = packageIndexByName.find(unit.packageName); p != packageIndexByName.end())
                out.insert(p->second);
            work.insert(work.end(), unit.imports.begin(), unit.imports.end());
        }
    };
    // Kept while no unit is planned beside them: a workspace's test programs
    // are hundreds of links over the same packages.
    std::map<std::size_t, std::pair<std::size_t, std::vector<std::size_t>>> interfaceOf;
    auto interface_packages_of = [&](std::size_t packageIndex) {
        if (packageIndex >= packages.size()) return std::vector<std::size_t>{};
        if (auto it = interfaceOf.find(packageIndex);
            it != interfaceOf.end() && it->second.first == plan.compileUnits.size())
            return it->second.second;
        std::set<std::size_t> reached;
        for (auto const& name : packages[packageIndex].privateBuild.interfacePackages)
            if (auto p = packageIndexByName.find(name); p != packageIndexByName.end()) reached.insert(p->second);
        import_providers(packageIndex, reached);
        reached.erase(packageIndex);
        std::vector<std::size_t> out(reached.begin(), reached.end());
        interfaceOf[packageIndex] = {plan.compileUnits.size(), out};
        return out;
    };

    // The shared images a unit that links the objects of `packageIndex`
    // needs: its direct dependencies', then those its interface reached, in
    // the dependency slot after them.
    auto append_direct_shared_deps = [&](LinkUnit& lu, std::size_t packageIndex) {
        if (auto depsIt = directPackageDeps.find(packageIndex); depsIt != directPackageDeps.end())
            for (auto depIndex : depsIt->second) append_shared_image(lu, depIndex, false, packageIndex);
        for (auto depIndex : interface_packages_of(packageIndex)) append_shared_image(lu, depIndex, true, packageIndex);
    };

    auto append_shared_deps_for_linked_objects = [&](LinkUnit& lu) {
        std::set<std::size_t> linkedPackages;
        linkedPackages.insert(0);
        for (auto& cu : plan.compileUnits) {
            if (sharedDepPackages.contains(cu.packageName)) continue;
            if (placedInImage.contains(cu.packageName)) continue;
            auto it = packageIndexByName.find(cu.packageName);
            if (it == packageIndexByName.end()) continue;
            linkedPackages.insert(it->second);
        }

        for (auto packageIndex : linkedPackages) {
            append_direct_shared_deps(lu, packageIndex);
        }
    };

    // WHOSE OBJECTS A PROGRAM OF PACKAGE `ownerIndex` LINKS ITSELF (#761,
    // #766). Its own package's, even when that package also produces a shared
    // image: an executable is an independent program of its package. Those of
    // the statics placed in its own image (#646 F1), for the same reason. Not
    // another shared package's, nor those of the statics placed in another
    // package's image: that image's library supplies them by link. A package
    // whose objects a unit links also contributes its direct shared
    // dependencies to that unit's link, which is how a static placed in the
    // owner's image brings the library it calls.
    auto links_objects_of = [&](const std::string& packageName, std::size_t ownerIndex) {
        if (packageName == qualified_package_name(packages[ownerIndex].manifest)) return true;
        if (sharedDepPackages.contains(packageName)) return false;
        if (!placedInImage.contains(packageName)) return true;
        auto it = staticsByImagePackage.find(ownerIndex);
        return it != staticsByImagePackage.end()
            && std::ranges::any_of(it->second, [&](std::size_t s) {
                   return qualified_package_name(packages[s].manifest) == packageName;
               });
    };

    auto append_package_objects = [&](LinkUnit& lu, const std::string& packageName) {
        for (auto& cu : plan.compileUnits) {
            if (cu.packageName != packageName) continue;
            if (mcpp::links_unconditionally(cu.kind)) {
                lu.objects.push_back(cu.object);
            }
        }
        for (auto& cu : plan.compileUnits) {
            if (cu.packageName != packageName) continue;
            if (!is_implementation_source(cu.kind)) continue;
            if (lu.entryMain && cu.source == *lu.entryMain) continue;
            if (entryFilesAcrossTargets.contains(cu.source)) continue;
            lu.objects.push_back(cu.object);
        }
    };

    // THE PROGRAMS A CONSUMER SHIPS FROM ITS DEPENDENCIES (mcpp#711).
    //
    // An edge `x = { ..., artifacts = ["updater"] }` asks for the dependency's
    // `bin` target built for THIS plan's target and profile, as a link unit of
    // this plan -- not a host tool, which is built for the build machine by a
    // nested sub-build. Collected here, before the root's link units, because
    // the same edges also decide what the root must NOT link: an artifact edge
    // takes the dependency's program and none of its code, so a package the
    // root reaches only through artifact edges stays out of the root's images.
    struct ArtifactRequest {
        std::size_t            packageIndex = 0;
        mcpp::manifest::Target target;
    };
    std::vector<ArtifactRequest> artifactRequests;
    std::set<std::pair<std::size_t, std::size_t>> artifactEdges;   // (consumer, dependency)
    for (std::size_t i = 0; i < packages.size(); ++i) {
        auto const& deps = i == 0 ? manifest.dependencies : packages[i].manifest.dependencies;
        for (auto const& [depName, spec] : deps) {
            if (spec.artifacts.empty()) continue;
            std::optional<std::size_t> j;
            for (auto const& candidate : dependency_name_candidates(depName, spec))
                if (auto it = packageIndexByName.find(candidate);
                    it != packageIndexByName.end() && it->second != i) { j = it->second; break; }
            if (!j) continue;
            artifactEdges.insert({i, *j});
            auto const& dm = packages[*j].manifest;
            for (auto const& name : spec.artifacts) {
                auto t = std::ranges::find_if(dm.targets, [&](const mcpp::manifest::Target& x) {
                    return x.name == name;
                });
                if (t == dm.targets.end() || t->kind != mcpp::manifest::Target::Binary) {
                    std::string bins;
                    for (auto const& x : dm.targets)
                        if (x.kind == mcpp::manifest::Target::Binary)
                            bins += (bins.empty() ? "" : ", ") + x.name;
                    return std::unexpected(std::format(
                        "dependency '{}' names the artifact '{}', which is not a "
                        "`kind = \"bin\"` target of '{}' (its bin targets: {})",
                        depName, name, qualified_package_name(dm),
                        bins.empty() ? std::string("none") : bins));
                }
                const bool seen = std::ranges::any_of(artifactRequests,
                    [&](const ArtifactRequest& r) {
                        return r.packageIndex == *j && r.target.name == name;
                    });
                if (!seen) artifactRequests.push_back({*j, *t});
            }
        }
    }
    // THE LINK LINE OF AN IMAGE THAT IS NOT THE ROOT'S (2026.10.5.2, #771).
    //
    // A dependency's shared library linked with the plan's line, which pools
    // every package's `ldflags` and the root's own. Two defects followed. In a
    // workspace plan a member's `build.mcpp` output was not on that line, so
    // its DLL lost the libraries it declared (`LNK2019` on the symbol); and in
    // every plan the root's private flags, and an unrelated member's, reached a
    // dependency's image, which SPEC-004 §9.6 forbids. Such an image now links
    // with the graph's flags (`graphLdflags`: the profile, the ABI words) and
    // the flags of the packages its owner reaches, which is the rule a member's
    // program already followed. Artifact edges and build-time-only packages
    // contribute nothing to an image, so they are not walked.
    auto image_closure = [&](std::size_t owner) {
        std::set<std::size_t> closure{owner};
        std::vector<std::size_t> work{owner};
        while (!work.empty()) {
            const auto i = work.back(); work.pop_back();
            if (auto it = directPackageDeps.find(i); it != directPackageDeps.end())
                for (auto j : it->second) {
                    if (artifactEdges.contains({i, j}) || packages[j].buildTimeOnly) continue;
                    if (closure.insert(j).second) work.push_back(j);
                }
        }
        return closure;
    };
    // The owner's flags first, then those of the packages it reaches, in
    // discovery order.
    auto closure_ldflags = [&](std::size_t owner, const std::set<std::size_t>& closure) {
        std::vector<std::string> out = manifest.buildConfig.graphLdflags;
        auto add = [&](std::size_t i) {
            for (auto const& f : packages[i].linkUsage.ldflags) out.push_back(f);
        };
        add(owner);
        for (auto i : closure) if (i != owner) add(i);
        return out;
    };
    std::map<std::size_t, int> sharedLinkGroups;   // package index → group
    auto shared_link_group = [&](std::size_t owner, const std::filesystem::path& productDir) {
        if (auto it = sharedLinkGroups.find(owner); it != sharedLinkGroups.end())
            return it->second;
        const auto closure = image_closure(owner);
        BuildPlan::LinkGroup group;
        group.linkOnly   = true;
        group.productDir = productDir;
        group.ldflags    = closure_ldflags(owner, closure);
        std::vector<mcpp::modgraph::PackageRoot> closurePackages;
        for (auto i : closure) closurePackages.push_back(packages[i]);
        derive_runtime(closurePackages, group.productDir, group);
        const int index = static_cast<int>(plan.linkGroups.size());
        plan.linkGroups.push_back(std::move(group));
        sharedLinkGroups[owner] = index;
        return index;
    };

    for (auto const& dep : sharedDepTargets) {
        LinkUnit lu;
        lu.targetName = dep.target.name;
        lu.libraryWord = dep.target.library_word();
        lu.package    = dep.packageName;
        lu.kind       = LinkUnit::SharedLibrary;
        lu.dependencyOwned = true;
        lu.output     = dep.output;
        lu.importLibrary = import_library_for(dep.target, naming);
        if (msvcTarget && !dep.target.windows_auto_export() && !dep.target.exportPatterns.empty())
            return std::unexpected(exports_without_discovery(dep.target, dep.packageName));
        if (msvcTarget && dep.target.windows_auto_export() && !lu.importLibrary.empty())
            lu.defFile = std::filesystem::path("bin") / (dep.target.library_word() + ".def");
        lu.autoExportStated = dep.target.windowsAutoExportDeclared;
        lu.soname     = dep.target.soname;
        lu.exportPatterns = dep.target.exportPatterns;
        lu.runtimeAliases = runtime_aliases_for_target(dep.target, naming);
        lu.loaderTagFlag = loader_tag_flag(lu.kind);
        lu.linkGroup = shared_link_group(dep.packageIndex, lu.output.parent_path());
        append_package_objects(lu, dep.packageName);
        append_direct_shared_deps(lu, dep.packageIndex);
        if (auto it = staticsByImagePackage.find(dep.packageIndex);
            it != staticsByImagePackage.end()) {
            for (auto staticIndex : it->second) {
                append_package_objects(
                    lu, qualified_package_name(packages[staticIndex].manifest));
                append_direct_shared_deps(lu, staticIndex);
            }
        }
        plan.linkUnits.push_back(std::move(lu));
    }

    // Reached through a non-artifact edge from the root (its dependencies,
    // dev- and build-dependencies included), versus reached only through an
    // artifact edge. Only the second set is withheld from the root's images,
    // so every package this plan linked before keeps being linked.
    std::set<std::string> artifactOnlyPackages;
    if (!artifactRequests.empty()) {
        std::set<std::size_t> viaCode{0}, viaArtifact;
        std::vector<std::size_t> work{0};
        auto seed = [&](const auto& m) {
            for (auto const& [depName, spec] : m)
                for (auto const& candidate : dependency_name_candidates(depName, spec))
                    if (auto it = packageIndexByName.find(candidate);
                        it != packageIndexByName.end() && it->second != 0) {
                        if (!spec.artifacts.empty()) break;
                        if (viaCode.insert(it->second).second) work.push_back(it->second);
                        break;
                    }
        };
        seed(manifest.devDependencies);
        seed(manifest.buildDependencies);
        while (!work.empty()) {
            const auto i = work.back(); work.pop_back();
            if (auto it = directPackageDeps.find(i); it != directPackageDeps.end())
                for (auto j : it->second) {
                    if (artifactEdges.contains({i, j})) continue;
                    if (viaCode.insert(j).second) work.push_back(j);
                }
        }
        for (auto const& r : artifactRequests)
            if (viaArtifact.insert(r.packageIndex).second) work.push_back(r.packageIndex);
        while (!work.empty()) {
            const auto i = work.back(); work.pop_back();
            if (auto it = directPackageDeps.find(i); it != directPackageDeps.end())
                for (auto j : it->second)
                    if (viaArtifact.insert(j).second) work.push_back(j);
        }
        for (auto i : viaArtifact)
            if (i != 0 && !viaCode.contains(i))
                artifactOnlyPackages.insert(qualified_package_name(packages[i].manifest));
    }

    // ── Program beginnings and image entries (design 2026-10-26 §24) ──────
    //
    // ONE PLACE COMPILES A BEGINNING THAT BELONGS TO ANOTHER PACKAGE. A
    // program's beginning may be a dependency's `kind = "entry"` target; its
    // translation unit is compiled in THAT package's context -- its include
    // directories, its module interfaces, its flags and the entry target's own
    // `cflags`/`cxxflags`/`defines` -- once per configuration, and linked
    // into every program that selects it. It is in `entryFilesAcrossTargets`
    // (its target has a `main`), so no other image links it.
    std::set<std::filesystem::path> entryFlagsApplied;
    auto entry_object = [&](std::size_t pkgIdx, const std::filesystem::path& entry,
                            const mcpp::manifest::Target& flagsOf) -> std::filesystem::path {
        auto const& pkgManifest = pkgIdx == 0 ? manifest : packages[pkgIdx].manifest;
        const auto pkgRoot = pkgIdx == 0 ? projectRoot : packages[pkgIdx].root;
        const auto owner = qualified_package_name(pkgManifest);
        std::optional<std::filesystem::path> object;
        for (auto const& cu : plan.compileUnits)
            if (cu.source == entry) { object = cu.object; break; }
        if (!object) {
            const auto extTable = pkgIdx == 0 ? rootExtTable
                : mcpp::extension_table_for(pkgManifest.buildConfig.moduleExtensions,
                                            pkgManifest.buildConfig.deviceExtensions);
            CompileUnit cu;
            cu.source      = entry;
            cu.packageName = owner;
            cu.kind        = mcpp::classify(entry, extTable);
            if (pkgIdx < packages.size() && packages[pkgIdx].usageResolved) {
                auto attributed = mcpp::modgraph::unit_include_dirs(packages[pkgIdx]);
                cu.localIncludeDirs      = std::move(attributed.local);
                cu.localIncludeDirsAfter = packages[pkgIdx].privateBuild.includeDirsAfter;
                cu.localIncludeDirsSystem = std::move(attributed.system);
                cu.packageCflags         = packages[pkgIdx].privateBuild.cflags;
                cu.packageCxxflags       = packages[pkgIdx].privateBuild.cxxflags;
            } else {
                cu.localIncludeDirs      = local_include_dirs_for_manifest(pkgRoot, pkgManifest);
                cu.localIncludeDirsAfter = local_include_dirs_after_for_manifest(pkgRoot, pkgManifest);
                cu.packageCflags         = pkgManifest.buildConfig.cflags;
                cu.packageCxxflags       = pkgManifest.buildConfig.cxxflags;
            }
            mcpp::modgraph::normalize_include_flags(pkgRoot, cu.packageCflags);
            mcpp::modgraph::normalize_include_flags(pkgRoot, cu.packageCxxflags);
            apply_c_standard(cu);
            const auto scanned = mcpp::modgraph::scan_entry_file(entry, owner, extTable);
            for (auto const& req : scanned.requires_) cu.imports.push_back(req.logicalName);
            cu.declaration = scanned.provides ? mcpp::modgraph::ModuleDeclaration::Unknown
                                              : scanned.declaration;
            cu.object = object_for(entry, owner, std::filesystem::relative(entry, pkgRoot),
                                   pkgIdx).object;
            cu.entryUnit = true;
            plan.compileUnits.push_back(cu);
            object = cu.object;
        }
        if (entryFlagsApplied.insert(entry).second
            && (!flagsOf.defines.empty() || !flagsOf.cflags.empty() || !flagsOf.cxxflags.empty())) {
            for (auto& cu : plan.compileUnits) {
                if (cu.source != entry) continue;
                for (auto const& d : flagsOf.defines) {
                    const auto element = mcpp::manifest::flag_element("-D" + d);
                    cu.packageCflags.push_back(element);
                    cu.packageCxxflags.push_back(element);
                }
                for (auto const& f : flagsOf.cflags)   cu.packageCflags.push_back(f);
                for (auto const& f : flagsOf.cxxflags) cu.packageCxxflags.push_back(f);
                break;
            }
        }
        return *object;
    };

    // An entry's translation unit carries its target's flags wherever the
    // package's sources compile it, selected by a program or not: it is
    // checked by every build of its package, with the flags it is built with.
    {
        auto with_flags = [&](const std::filesystem::path& root, const mcpp::manifest::Target& t) {
            if (t.kind != mcpp::manifest::Target::Entry || t.main.empty()) return;
            if (t.defines.empty() && t.cflags.empty() && t.cxxflags.empty()) return;
            const auto entry = root / t.main;
            if (root == projectRoot && shared_entry(entry)) return;   // E2: per target, below
            if (!std::ranges::any_of(plan.compileUnits,
                                     [&](const CompileUnit& cu) { return cu.source == entry; }))
                return;
            if (!entryFlagsApplied.insert(entry).second) return;
            for (auto& cu : plan.compileUnits) {
                if (cu.source != entry) continue;
                for (auto const& d : t.defines) {
                    const auto element = mcpp::manifest::flag_element("-D" + d);
                    cu.packageCflags.push_back(element);
                    cu.packageCxxflags.push_back(element);
                }
                for (auto const& f : t.cflags)   cu.packageCflags.push_back(f);
                for (auto const& f : t.cxxflags) cu.packageCxxflags.push_back(f);
                break;
            }
        };
        for (auto const& t : manifest.targets) with_flags(projectRoot, t);
        for (std::size_t i = 1; i < packages.size(); ++i)
            for (auto const& t : packages[i].manifest.targets) with_flags(packages[i].root, t);
    }

    // `main = { from = "<dependency>/<entry>" }`: the dependency is a key of
    // the consumer's own dependency tables (its dev-dependencies too, for a
    // test), or the consumer's own name; the entry is a `kind = "entry"`
    // target of that package whose required features are active.
    struct EntrySelection {
        std::size_t                   packageIndex = 0;
        const mcpp::manifest::Target* target = nullptr;
        std::string                   name;   // `<dependency>/<entry>`, as the program wrote it
    };
    auto select_entry = [&](std::size_t consumerIdx, const mcpp::manifest::Manifest& consumer,
                            const mcpp::manifest::Target& t)
        -> std::expected<EntrySelection, std::string> {
        const auto slash = t.mainFrom.rfind('/');
        const std::string depKey = t.mainFrom.substr(0, slash);
        const std::string entryName = t.mainFrom.substr(slash + 1);
        const std::string statement = std::format("{} = {{ from = \"{}\" }}",
            t.mainDeclaredBy.empty() ? std::format("[targets.{}] main", t.name) : t.mainDeclaredBy,
            t.mainFrom);
        std::optional<std::size_t> idx;
        if (depKey == consumer.package.name || depKey == qualified_package_name(consumer))
            idx = consumerIdx;
        std::vector<std::string> keys;
        auto look = [&](const std::map<std::string, mcpp::manifest::DependencySpec>& deps) {
            for (auto const& [depName, spec] : deps) {
                keys.push_back(depName);
                if (idx || depName != depKey) continue;
                for (auto const& candidate : dependency_name_candidates(depName, spec))
                    if (auto it = packageIndexByName.find(candidate); it != packageIndexByName.end()) {
                        idx = it->second;
                        break;
                    }
            }
        };
        look(consumer.dependencies);
        if (t.kind == mcpp::manifest::Target::TestBinary) look(consumer.devDependencies);
        if (!idx) {
            std::string list;
            for (auto const& k : keys) list += (list.empty() ? "" : ", ") + k;
            return std::unexpected(std::format(
                "{}: '{}' is neither a dependency of '{}' nor its own name (its dependencies: {})",
                statement, depKey, qualified_package_name(consumer),
                list.empty() ? std::string("none") : list));
        }
        auto const& provider = *idx == 0 ? manifest : packages[*idx].manifest;
        const mcpp::manifest::Target* entry = nullptr;
        std::string entries;
        for (auto const& candidate : provider.targets) {
            if (candidate.kind != mcpp::manifest::Target::Entry) continue;
            entries += (entries.empty() ? "" : ", ") + candidate.name;
            if (candidate.name == entryName) entry = &candidate;
        }
        if (!entry)
            return std::unexpected(std::format(
                "{}: '{}' declares no entry target '{}' (its `kind = \"entry\"` targets: {})",
                statement, qualified_package_name(provider), entryName,
                entries.empty() ? std::string("none") : entries));
        if (!entry->inactiveFeatures.empty()) {
            std::string feats;
            for (auto const& f : entry->inactiveFeatures)
                feats += (feats.empty() ? "" : ", ") + std::format("\"{}\"", f);
            return std::unexpected(std::format(
                "{}: the entry '{}' of '{}' requires the feature{} {} of that package, which "
                "{} not active in this build. Enable {} on the dependency:\n"
                "    {} = {{ ..., features = [{}] }}",
                statement, entryName, qualified_package_name(provider),
                entry->inactiveFeatures.size() == 1 ? "" : "s", feats,
                entry->inactiveFeatures.size() == 1 ? "is" : "are",
                entry->inactiveFeatures.size() == 1 ? "it" : "them", depKey, feats));
        }
        return EntrySelection{ *idx, entry, t.mainFrom };
    };

    // THE DEFAULT BEGINNING OF A TEST (docs/08): a test whose file defines no
    // `main`, of a package that states no `[test] main`, begins at the entry
    // a dependency (or the package itself) offers with `test-main = true`. An
    // offer whose package provides modules none of which the test imports is
    // not this test's framework and is set aside, so a file of mtest's cases
    // and a file of GoogleTest's begin each at its own. A dev-dependency's
    // source that defines `main` (gtest_main.cc) begins a test as it always
    // has; two beginnings left for one test are refused, naming them.
    struct offer { std::string spelling; std::size_t idx; };
    std::set<std::filesystem::path> entryMainFiles;   // an entry's own file is no such source
    auto test_main_entries = [&](std::size_t idx, const std::string& depKey,
                                 std::vector<offer>& offers) {
        auto const& provider = idx == 0 ? manifest : packages[idx].manifest;
        auto const& providerRoot = idx == 0 ? projectRoot : packages[idx].root;
        for (auto const& candidate : provider.targets) {
            if (candidate.kind != mcpp::manifest::Target::Entry) continue;
            entryMainFiles.insert(providerRoot / candidate.main);
            if (candidate.testMain) offers.push_back({depKey + "/" + candidate.name, idx});
        }
    };
    // How an offer fits the test: the file imports a module its package
    // provides (decisive), its package provides none (a header framework's),
    // or it provides modules the file does not import (not this test's).
    enum class fit { imported, headers, other };
    auto offer_fits = [&](const offer& o, const std::vector<std::string>& imports) {
        const auto owner = qualified_package_name(o.idx == 0 ? manifest : packages[o.idx].manifest);
        bool provides = false;
        for (auto const& cu : plan.compileUnits) {
            if (cu.packageName != owner || cu.providesModule.empty()) continue;
            provides = true;
            if (std::ranges::contains(imports, cu.providesModule)) return fit::imported;
        }
        return provides ? fit::other : fit::headers;
    };
    auto test_main_default = [&](std::size_t consumerIdx, const mcpp::manifest::Manifest& consumer,
                                 const mcpp::manifest::Target& t, const LinkUnit& lu,
                                 const std::set<std::filesystem::path>& mainSources)
        -> std::expected<std::optional<mcpp::manifest::Target>, std::string> {
        if (t.kind != mcpp::manifest::Target::TestBinary || !t.mainFrom.empty() || !lu.entryMain
            || source_defines_main(*lu.entryMain))
            return std::nullopt;
        std::vector<offer> offers;
        // A package is one provider however many tables name it (a dependency that is also a
        // dev-dependency offers its beginning once).
        std::set<std::size_t> providers{consumerIdx};
        auto look = [&](const std::map<std::string, mcpp::manifest::DependencySpec>& deps) {
            for (auto const& [depName, spec] : deps) {
                auto const names = dependency_name_candidates(depName, spec);
                auto hit = std::ranges::find_if(names, [&](auto const& n) { return packageIndexByName.contains(n); });
                if (hit != names.end() && providers.insert(packageIndexByName.at(*hit)).second)
                    test_main_entries(packageIndexByName.at(*hit), depName, offers);
            }
        };
        test_main_entries(consumerIdx, consumer.package.name, offers);
        look(consumer.devDependencies);
        look(consumer.dependencies);
        if (offers.empty()) return std::nullopt;
        // The program's imports: its `main` file's, and its other files' (`[test] programs`).
        std::vector<std::string> imports;
        auto const& consumerRoot = consumerIdx == 0 ? projectRoot : packages[consumerIdx].root;
        std::vector<std::filesystem::path> files{*lu.entryMain};
        for (auto const& source : t.testSources) files.push_back(consumerRoot / source);
        for (auto const& file : files)
            for (auto const& req : mcpp::modgraph::scan_entry_file(file, qualified_package_name(consumer),
                                                                  rootExtTable).requires_)
                imports.push_back(req.logicalName);
        std::erase_if(offers, [&](const offer& o) { return offer_fits(o, imports) == fit::other; });
        // An offer the file imports from decides; else every remaining
        // beginning competes.
        const auto imported = std::ranges::count_if(offers, [&](const offer& o) {
            return offer_fits(o, imports) == fit::imported;
        });
        if (imported == 1)
            std::erase_if(offers, [&](const offer& o) { return offer_fits(o, imports) != fit::imported; });
        std::vector<std::string> beginnings;
        for (auto const& o : offers) beginnings.push_back(std::format("the entry '{}' (test-main)", o.spelling));
        if (imported != 1)
            for (auto const& source : mainSources)
                if (!entryMainFiles.contains(source))
                    beginnings.push_back(std::format("{} (a dev-dependency's source that defines `main`)",
                                                     source.filename().generic_string()));
        if (offers.empty()) return std::nullopt;
        if (beginnings.size() > 1) {
            std::string list;
            for (auto const& b : beginnings) list += (list.empty() ? "" : "; ") + b;
            return std::unexpected(std::format(
                "the test '{}' defines no `main`, and {} could begin it: {}. State one with "
                "[test] main = {{ from = \"{}\" }}, define `main` in the test, or remove the "
                "dependency whose beginning it does not use",
                t.name, beginnings.size(), list, offers.front().spelling));
        }
        auto withEntry = t;
        withEntry.mainFrom = offers.front().spelling;
        withEntry.mainDeclaredBy = std::format("the test-main entry '{}'", offers.front().spelling);
        return withEntry;
    };

    // Apply a selected entry to a link unit: its object, the PE entry
    // function its translation unit defines (inherited unless the program
    // states another, which is refused), and where it came from.
    auto begin_with_entry = [&](LinkUnit& lu, const mcpp::manifest::Target& t,
                                const EntrySelection& sel) -> std::expected<std::filesystem::path, std::string> {
        auto const& providerRoot = sel.packageIndex == 0 ? projectRoot : packages[sel.packageIndex].root;
        const auto entry = providerRoot / sel.target->main;
        if (!sel.target->windowsEntry.empty()) {
            if (!lu.windowsEntry.empty() && lu.windowsEntry != sel.target->windowsEntry)
                return std::unexpected(std::format(
                    "[targets.{}] windows_entry = \"{}\", and its beginning '{}' defines "
                    "`{}` ([targets.{}] windows_entry of that package). The entry function is "
                    "the one the translation unit defines; remove the program's statement, or "
                    "select an entry that defines `{}`",
                    t.name, lu.windowsEntry, sel.name, sel.target->windowsEntry,
                    sel.target->name, lu.windowsEntry));
            lu.windowsEntry = sel.target->windowsEntry;
        }
        lu.entryFrom = sel.name;
        lu.testProtocol = sel.target->testProtocol;
        lu.testFramework = qualified_package_name(sel.packageIndex == 0 ? manifest : packages[sel.packageIndex].manifest);
        return entry_object(sel.packageIndex, entry, *sel.target);
    };

    // THE SYMBOL AN IMAGE IS ENTERED AT, AND WHO SAID SO (§24.4 items 7-8).
    // The program (or `[test]`), its selected entry and every package whose
    // objects it links may state one; they must agree, and only an image with
    // no C runtime -- a freestanding target -- has one to state.
    auto settle_start = [&](LinkUnit& lu, const mcpp::manifest::Target& t,
                            const EntrySelection* sel,
                            const std::vector<std::size_t>& linkedPackages)
        -> std::expected<void, std::string> {
        std::vector<std::pair<std::string, std::string>> statements;   // symbol, statement
        if (!t.start.empty())
            statements.emplace_back(t.start, t.startDeclaredBy.empty()
                ? std::format("[targets.{}] start = \"{}\"", t.name, t.start) : t.startDeclaredBy);
        if (sel && !sel->target->start.empty())
            statements.emplace_back(sel->target->start, std::format(
                "[targets.{}] start = \"{}\" of '{}' (the entry this program begins with)",
                sel->target->name, sel->target->start,
                qualified_package_name(sel->packageIndex == 0 ? manifest
                                                              : packages[sel->packageIndex].manifest)));
        for (auto i : linkedPackages) {
            auto const& pm = i == 0 ? manifest : packages[i].manifest;
            auto const& symbol = pm.runtimeConfig.linkIntent.start;
            if (!symbol.empty())
                statements.emplace_back(symbol, std::format(
                    "`mcpp:link-start={}` from the build program of '{}'",
                    symbol, qualified_package_name(pm)));
        }
        if (statements.empty()) return {};
        for (auto const& [symbol, statement] : statements)
            if (symbol != statements.front().first) {
                std::string all;
                for (auto const& [sym, st] : statements) all += "\n    " + st;
                return std::unexpected(std::format(
                    "target '{}' is entered at one symbol, and the statements disagree:{}",
                    t.name, all));
            }
        if (!targetTriple.is_freestanding()) {
            const std::string owner = targetTriple.loader_supplies_os()
                    ? std::string("its loader, at the entry its platform states "
                                  "(`[platform.link] start`), which the image's C library defines")
                : targetTriple.is_android()
                    ? std::string("the Android runtime, through the exports the platform names")
                    : std::string("the C runtime (`_start`, `mainCRTStartup`), which initialises "
                                  "the program and calls `main`; entering elsewhere skips it");
            return std::unexpected(std::format(
                "{}: `start` names the symbol an image with no C runtime is entered at, and "
                "on {} the image is entered by {}. It applies to a freestanding target "
                "(`--target <arch>-none-elf`)",
                statements.front().second, targetTriple.str(), owner));
        }
        lu.start = statements.front().first;
        lu.startFrom = statements.front().second;
        return {};
    };

    // AN IMAGE WITH NO PROGRAM START (mcpp#981, SPEC-004 §14 item 6). The row's
    // data states how an executable without one is linked (`link-without-main`:
    // `--no-entry` on wasm32-emscripten); a row that states nothing starts its
    // executables through a program start, and `main = false` is refused there,
    // naming what enters the image.
    const std::vector<std::string> linkWithoutMain = [&] {
        std::vector<std::string> words;
        if (auto const* row = targetTriple.empty() ? nullptr
                            : mcpp::toolchain::target::find_row(targetTriple.str()))
            for (auto w : row->linkWithoutMain) words.emplace_back(w);
        return words;
    }();
    auto no_program_start_refused = [&](const mcpp::manifest::Target& t) {
        const std::string starter = targetTriple.is_freestanding()
                ? std::string("at the symbol its link names (`start`, or the linker script's "
                              "`ENTRY()`), which a translation unit of the program defines")
            : targetTriple.loader_supplies_os()
                ? std::string("by its loader, at the entry its platform states, which calls `main`")
                : std::string("by the C runtime (`_start`, `mainCRTStartup`), which initialises "
                              "the program and calls `main`");
        return std::format(
            "{} = false: on {} an executable image is entered {}. Name the file the program "
            "begins in, or select an entry with `main = {{ from = \"<dependency>/<entry>\" }}`; "
            "`main = false` applies where the image has no program start (an application on "
            "Android, a module on the Web)",
            t.mainDeclaredBy.empty() ? std::format("[targets.{}] main", t.name) : t.mainDeclaredBy,
            targetTriple.str(), starter);
    };

    // The test frameworks of the graph: each package's entry that states its
    // guide, its protocol or that it begins a test (docs/08).
    for (std::size_t i = 0; i < std::max<std::size_t>(packages.size(), 1); ++i)
        collect_test_frameworks(i == 0 ? manifest : packages[i].manifest,
                                i == 0 ? projectRoot : packages[i].root, plan.testFrameworks);

    // 4. Link units (one per [targets.X])
    // When any TestBinary target exists, skip Binary/Library/SharedLibrary
    // targets — `mcpp test` only cares about the test binaries, and pulling
    // dev-deps' .o (e.g. gtest_main.cc with its own main()) into the
    // project's regular bin would cause `multiple definition of 'main'`.
    bool inTestMode = false;
    for (auto& t : manifest.targets) {
        if (t.kind == mcpp::manifest::Target::TestBinary) { inTestMode = true; break; }
    }
    const bool applicationsAreExecutables = mcpp::toolchain::triple::application_form(targetTriple)
        == mcpp::toolchain::triple::ApplicationForm::Executable;
    if (inTestMode)
        if (auto why = test_output_collision(manifest, naming, "bin", applicationsAreExecutables,
                                             folds_case(outputDir), std::identity{}))
            return std::unexpected(*why);
    for (auto& t : manifest.targets) {
        if (inTestMode && t.kind != mcpp::manifest::Target::TestBinary) continue;
        // An entry target is the beginning of other programs, linked into
        // each that selects it, and no link unit of its own (§24.3).
        if (t.kind == mcpp::manifest::Target::Entry) continue;
        LinkUnit lu;
        lu.targetName = t.name;
        lu.package    = qualified_package_name(manifest);
        if (t.kind == mcpp::manifest::Target::Library) {
            lu.kind   = LinkUnit::StaticLibrary;
            lu.output = target_output(t, naming);
            lu.libraryWord = t.name;
        } else if (t.kind == mcpp::manifest::Target::SharedLibrary) {
            lu.kind   = LinkUnit::SharedLibrary;
            lu.output = target_output(t, naming);
            lu.libraryWord = t.library_word();
            lu.importLibrary = import_library_for(t, naming);
            // MSVC only: MinGW's linker auto-exports, and generating a second
            // source of truth for what a DLL exports is how the two disagree.
            if (msvcTarget && !t.windows_auto_export() && !t.exportPatterns.empty())
                return std::unexpected(exports_without_discovery(t, qualified_package_name(manifest)));
            if (msvcTarget && t.windows_auto_export() && !lu.importLibrary.empty())
                lu.defFile = std::filesystem::path("bin") / (t.name + ".def");
            lu.autoExportStated = t.windowsAutoExportDeclared;
            say_foreign_soname(t, naming, lu.output);
            lu.soname = soname_in_form(t, naming);
            lu.exportPatterns = t.exportPatterns;
            lu.runtimeAliases = runtime_aliases_for_target(t, naming);
        } else if (t.kind == mcpp::manifest::Target::TestBinary) {
            lu.kind   = LinkUnit::TestBinary;
            lu.output = target_output(t, naming);
            if (!t.main.empty()) lu.entryMain = projectRoot / t.main;
            keep_what_tests_reach(lu, manifest);
        } else if (t.kind == mcpp::manifest::Target::Application
                   && mcpp::toolchain::triple::application_form(targetTriple)
                      == mcpp::toolchain::triple::ApplicationForm::SharedObject) {
            // #622 A3: on `*-linux-android` an `app` links as `shared` does --
            // this row is the one case the form function answers
            // `SharedObject` for. `main` still names the file compiled INTO
            // the library (its actual entry is the platform's JNI/
            // NativeActivity contract, not mcpp's), so it is synthesized the
            // same way a `Binary`'s entry is, below.
            lu.kind   = LinkUnit::SharedLibrary;
            lu.output = target_output(t, naming, /*asSharedObject=*/true);
            lu.importLibrary = import_library_for(t, naming);
            lu.soname = soname_in_form(t, naming);
            lu.exportPatterns = t.exportPatterns;
            lu.runtimeAliases = runtime_aliases_for_target(t, naming);
            if (!t.main.empty()) lu.entryMain = projectRoot / t.main;
            // A shared object has no program start of its own: the Java
            // process enters it through the names it exports (mcpp#981).
            lu.noProgramStart = t.mainNone;
        } else {
            // `Binary`, or an `Application` whose row form is `Executable`
            // (every row this record verifies except Android) -- identical
            // to `bin` in every respect, which is the point of the kind.
            lu.kind   = LinkUnit::Binary;
            lu.output = target_output(t, naming);
            if (!t.main.empty()) lu.entryMain = projectRoot / t.main;
            lu.windowsSubsystem = t.windowsSubsystem;
            lu.windowsEntry     = t.windowsEntry;
            if (!t.linkageDefault.empty()) lu.holdsCLibrary = t.linkageDeclaredBy;
            // An executable with no program start exists only where the row's
            // data states how one is linked (mcpp#981); elsewhere the image's
            // starter calls `main`, and the statement is refused naming it.
            if (t.mainNone) {
                if (linkWithoutMain.empty())
                    return std::unexpected(no_program_start_refused(t));
                lu.linkFlags.insert(lu.linkFlags.end(), linkWithoutMain.begin(), linkWithoutMain.end());
                lu.noProgramStart = true;
            }
        }
        lu.loaderTagFlag = loader_tag_flag(lu.kind);

        // Include all module units' objects (they may be needed at runtime via global init).
        // For binary target, also include main.cpp's object if main is present.
        for (auto& cu : plan.compileUnits) {
            if (sharedDepPackages.contains(cu.packageName)) continue;
            if (placedInImage.contains(cu.packageName)) continue;
            if (artifactOnlyPackages.contains(cu.packageName)) continue;
            if (mcpp::links_unconditionally(cu.kind)) {
                lu.objects.push_back(cu.object);
            }
        }

        // The beginning a dependency's entry target supplies (§24.3).
        std::optional<EntrySelection> selectedEntry;
        bool sharedEntry = false;   // E2: this program's entry is another target's too
        auto defaulted = test_main_default(0, manifest, t, lu, depEntryMainSources);
        if (!defaulted) return std::unexpected(defaulted.error());
        const auto& begins = *defaulted ? **defaulted : t;
        if (!begins.mainFrom.empty() && lu.kind != LinkUnit::StaticLibrary) {
            auto sel = select_entry(0, manifest, begins);
            if (!sel) return std::unexpected(sel.error());
            selectedEntry = *sel;
        }

        // Whether this consumer's own entry source defines `main`. Decides how
        // kind="lib" dependencies are linked (archive vs inline) so the
        // gtest_main-style optional entry works on EVERY linker — see the
        // dependency-linking block further below. Can't tell (no entry) →
        // false → inline (the pre-archive behavior, always provides the entry).
        // A selected entry is the program's beginning, so a dev-dependency's
        // own main-providing object is not linked beside it.
        bool entryDefinesMain = selectedEntry.has_value()
            || (lu.entryMain && source_defines_main(*lu.entryMain));

        // #622 A3: a `SharedLibrary` unit only ever carries `entryMain` when
        // it is an `app` on the Android row (an ordinary `kind = "shared"`
        // target never sets it) -- so this condition widens to synthesize
        // that translation unit exactly as `Binary`'s is, without touching
        // an ordinary shared library's compile set.
        if ((lu.kind == LinkUnit::Binary || lu.kind == LinkUnit::TestBinary
             || lu.kind == LinkUnit::SharedLibrary) && lu.entryMain) {
            // Synthesize the entry main's compile unit. Its object path is
            // NOT computed here — it comes from the shared `object_for`
            // disambiguator below, so the link input matches the compile edge
            // even when the entry collides with a dependency's same-named
            // source (mcpp#240).
            CompileUnit main_cu;
            main_cu.source = *lu.entryMain;
            main_cu.packageName = qualified_package_name(manifest);
            main_cu.testUnit = lu.kind == LinkUnit::TestBinary;
            // Synthesized outside the scanner, so it has no SourceUnit to copy
            // from — classify it here with the ROOT package's table (an entry
            // main is resolved against projectRoot by definition).
            main_cu.kind = mcpp::classify(main_cu.source, rootExtTable);
            if (!packages.empty() && packages[0].usageResolved) {
                auto attributed = mcpp::modgraph::unit_include_dirs(packages[0]);
                main_cu.localIncludeDirs = std::move(attributed.local);
                main_cu.localIncludeDirsAfter = packages[0].privateBuild.includeDirsAfter;
                main_cu.localIncludeDirsSystem = std::move(attributed.system);
                main_cu.packageCflags = packages[0].privateBuild.cflags;
                main_cu.packageCxxflags = packages[0].privateBuild.cxxflags;
                if (lu.kind == LinkUnit::TestBinary) with_test_usage(main_cu, packages[0]);
            } else {
                main_cu.localIncludeDirs = local_include_dirs_for_manifest(projectRoot, manifest);
                main_cu.localIncludeDirsAfter =
                    local_include_dirs_after_for_manifest(projectRoot, manifest);
                main_cu.packageCflags = manifest.buildConfig.cflags;
                main_cu.packageCxxflags = manifest.buildConfig.cxxflags;
            }
            // Root-relative -I flags → absolute (G8b), mirroring the scanner's
            // treatment of every scanned unit.
            mcpp::modgraph::normalize_include_flags(projectRoot, main_cu.packageCflags);
            mcpp::modgraph::normalize_include_flags(projectRoot, main_cu.packageCxxflags);
            apply_c_standard(main_cu);

            // The entry is in the package scan only when a `sources` glob
            // matched it; otherwise it is scanned here. The unit is built as one
            // that provides nothing, so a declaration the scanner reads as
            // providing a module is recorded as undecided rather than as a
            // role the plan does not build.
            const auto entry = mcpp::modgraph::scan_entry_file(
                *lu.entryMain, main_cu.packageName, rootExtTable);
            for (auto const& req : entry.requires_) main_cu.imports.push_back(req.logicalName);
            main_cu.declaration = entry.provides ? mcpp::modgraph::ModuleDeclaration::Unknown
                                                 : entry.declaration;

            // mcpp#240: the entry main may ALSO have been scanned (globbed into
            // [modules].sources — the near-universal `src/**/*.cpp`). When it
            // was, reuse THAT compile unit's already-disambiguated object; the
            // synthesized main_cu is a duplicate and must not be linked under a
            // divergent (flat) path. When it wasn't scanned, route the
            // synthesized unit through the same `object_for` census so it, too,
            // disambiguates against any same-named dependency source.
            std::filesystem::path entryObject;
            bool already = false;
            for (auto& cu : plan.compileUnits) {
                if (cu.source == main_cu.source) {
                    already = true;
                    entryObject = cu.object;
                    break;
                }
            }
            if (!already) {
                // Entry mains belong to the root project (`t.main` is resolved
                // against projectRoot), which is owner 0 and never cached.
                main_cu.object = object_for(
                    main_cu.source, main_cu.packageName,
                    std::filesystem::relative(main_cu.source, projectRoot),
                    /*owner=*/0).object;
                plan.compileUnits.push_back(main_cu);
                entryObject = main_cu.object;
            }
            sharedEntry = shared_entry(main_cu.source);
            const bool ownEntryFlags = !t.defines.empty() || !t.cflags.empty()
                || !t.cxxflags.empty() || t.has_build_variant();
            if (sharedEntry && ownEntryFlags) {
                auto base = std::ranges::find_if(plan.compileUnits,
                    [&](const CompileUnit& cu) { return cu.object == entryObject; });
                CompileUnit own = base != plan.compileUnits.end() ? *base : main_cu;
                own.object = std::filesystem::path("obj") / "_entry" / name_in_path(t.name)
                           / entryObject.lexically_relative("obj");
                auto add = [&](const std::vector<std::string>& defines,
                               const std::vector<std::string>& cflags,
                               const std::vector<std::string>& cxxflags) {
                    for (auto const& d : defines) {
                        const auto element = mcpp::manifest::flag_element("-D" + d);
                        own.packageCflags.push_back(element);
                        own.packageCxxflags.push_back(element);
                    }
                    for (auto const& f : cflags)   own.packageCflags.push_back(f);
                    for (auto const& f : cxxflags) own.packageCxxflags.push_back(f);
                };
                add(t.buildDefines, t.buildCflags, t.buildCxxflags);
                add(t.defines, t.cflags, t.cxxflags);
                entryObject = own.object;
                artifactVariants.push_back(std::move(own));
            }
            lu.objects.push_back(entryObject);
            if (lu.kind == LinkUnit::TestBinary) lu.ownSources.push_back(main_cu.source);
            for (auto& extra : test_program_units(main_cu, t, projectRoot, rootExtTable)) {
                lu.ownSources.push_back(extra.source);
                extra.object = object_for(extra.source, extra.packageName,
                                          std::filesystem::relative(extra.source, projectRoot),
                                          /*owner=*/0).object;
                lu.objects.push_back(extra.object);
                plan.compileUnits.push_back(std::move(extra));
            }

            // Per-target entry-scoped flags (issue #131). Applied to the compile
            // unit that actually builds this target's entry — which may be the
            // one just inserted, or a unit the source scan already produced when
            // main was globbed into [build].sources. SCOPE: a target's entry is
            // exclusive to it (distinct `main` per target, and foreign entries
            // are excluded from every other target's object set below), so these
            // flags never color a shared module/impl object. `defines` desugar
            // to -D on both the C and C++ entry compile.
            if (!sharedEntry && (!t.defines.empty() || !t.cflags.empty() || !t.cxxflags.empty())) {
                for (auto& cu : plan.compileUnits) {
                    if (cu.source != main_cu.source
                        && std::ranges::none_of(t.testSources, [&](auto const& s) { return cu.source == projectRoot / s; }))
                        continue;
                    for (auto const& d : t.defines) {
                        const auto element = mcpp::manifest::flag_element("-D" + d);
                        cu.packageCflags.push_back(element);
                        cu.packageCxxflags.push_back(element);
                    }
                    for (auto const& f : t.cflags)   cu.packageCflags.push_back(f);
                    for (auto const& f : t.cxxflags) cu.packageCxxflags.push_back(f);
                }
            }
        }

        // A dependency's entry as this program's beginning: its object, and
        // for a program with no file of its own, `entryMain` naming it, which
        // keeps the implementation loop below from linking it twice. A test
        // keeps its own file as `entryMain`; the entry joins beside it.
        if (selectedEntry) {
            auto object = begin_with_entry(lu, t, *selectedEntry);
            if (!object) return std::unexpected(object.error());
            lu.objects.push_back(*object);
            if (!lu.entryMain) {
                auto const& providerRoot = selectedEntry->packageIndex == 0
                    ? projectRoot : packages[selectedEntry->packageIndex].root;
                lu.entryMain = providerRoot / selectedEntry->target->main;
            }
        }
        if (lu.kind != LinkUnit::StaticLibrary) {
            std::vector<std::size_t> linked;
            for (std::size_t i = 0; i < std::max<std::size_t>(packages.size(), 1); ++i) {
                const auto name = i == 0 ? qualified_package_name(manifest)
                                         : qualified_package_name(packages[i].manifest);
                if (i != 0 && (sharedDepPackages.contains(name) || placedInImage.contains(name)
                               || artifactOnlyPackages.contains(name)))
                    continue;
                linked.push_back(i);
            }
            if (auto r = settle_start(lu, t, selectedEntry ? &*selectedEntry : nullptr, linked); !r)
                return std::unexpected(r.error());
        }

        // Also include implementation .cpp/.cc/.cxx/.c units, but EXCLUDE any
        // file registered as another target's entryMain (each binary's main()
        // is exclusive to that binary).
        // THE ARTIFACT'S OWN COMPILE (mcpp#911 G9): `[targets.<name>.build]`
        // makes a variant of each of the package's implementation units this
        // artifact links, under `obj/_variant/<target>/`, with the artifact's flags
        // after the package's; the entry takes them in place. Module
        // interfaces are one per package and are not varied.
        const auto rootPackage = qualified_package_name(manifest);
        auto vary = [&](CompileUnit& cu) {
            for (auto const& d : t.buildDefines) {
                const auto element = mcpp::manifest::flag_element("-D" + d);
                cu.packageCflags.push_back(element);
                cu.packageCxxflags.push_back(element);
            }
            for (auto const& f : t.buildCflags)   cu.packageCflags.push_back(f);
            for (auto const& f : t.buildCxxflags) cu.packageCxxflags.push_back(f);
        };
        std::vector<CompileUnit> variants;
        if (t.has_build_variant() && lu.entryMain && !sharedEntry)
            for (auto& cu : plan.compileUnits)
                if (cu.source == *lu.entryMain && cu.packageName == rootPackage) vary(cu);
        for (auto& cu : plan.compileUnits) {
            if (sharedDepPackages.contains(cu.packageName)) continue;
            if (placedInImage.contains(cu.packageName)) continue;
            if (artifactOnlyPackages.contains(cu.packageName)) continue;
            if (!is_implementation_source(cu.kind)) continue;
            if (lu.entryMain && cu.source == *lu.entryMain) continue;     // own entry: already added above
            if (entryFilesAcrossTargets.contains(cu.source)) continue;     // foreign entry: skip
            // A dependency's own main-providing object (e.g. gtest_main.o): link
            // it ONLY when this consumer has no main of its own. With its own
            // main, including it would be `duplicate symbol: main`; without one,
            // it supplies the entry (gtest-style). Works on every linker — the
            // object is linked directly, never relying on archive member pulling.
            if (entryDefinesMain && depMainSources.contains(cu.source)) continue;
            if (t.has_build_variant() && cu.packageName == rootPackage && cu.providesModule.empty()) {
                CompileUnit v = cu;
                v.object = std::filesystem::path("obj") / "_variant" / name_in_path(t.name)
                         / cu.object.lexically_relative("obj");
                vary(v);
                lu.objects.push_back(v.object);
                variants.push_back(std::move(v));
                continue;
            }
            lu.objects.push_back(cu.object);
        }
        // Added once every link unit is formed: no other artifact links them.
        for (auto& v : variants) artifactVariants.push_back(std::move(v));

        if (lu.kind == LinkUnit::Binary || lu.kind == LinkUnit::TestBinary
            || lu.kind == LinkUnit::SharedLibrary) {
            append_shared_deps_for_linked_objects(lu);
        }

        plan.linkUnits.push_back(std::move(lu));
    }

    // 5. The dependency programs requested with `artifacts` (mcpp#711).
    //
    // Each is the dependency's own `bin` target, linked the way the package's
    // own build links it: its objects and those of every package it reaches,
    // and its entry. Built in THIS plan, so it follows the consumer's target,
    // profile and toolchain -- a cross build ships a program for the machine
    // the consumer runs on, and nothing is built twice. Its output is
    // `bin/<target>`, beside the consumer's programs, which is where a program
    // that launches it looks for it and what `mcpp pack` stages with it.
    for (auto const& r : artifactRequests) {
        auto const& pkg = packages[r.packageIndex];
        const auto owner = qualified_package_name(pkg.manifest);
        LinkUnit lu;
        lu.targetName      = r.target.name;
        lu.package         = owner;
        lu.kind            = LinkUnit::Binary;
        lu.dependencyOwned = true;
        lu.artifactOf      = owner;
        lu.output          = target_output(r.target, naming);
        // In a workspace plan `bin/` holds products only: the workspace's own
        // package's, and each member's directory. The program is linked with
        // its package's intermediate files and placed beside each member
        // program that ships it (step 6, §15 of the 2026-09-29 design).
        if (manifest.package.virtualRoot)
            lu.output = std::filesystem::path("obj") / name_in_path(owner) / lu.output.filename();
        lu.windowsSubsystem = r.target.windowsSubsystem;
        lu.windowsEntry     = r.target.windowsEntry;
        if (!r.target.linkageDefault.empty()) lu.holdsCLibrary = r.target.linkageDeclaredBy;
        lu.loaderTagFlag    = loader_tag_flag(lu.kind);
        for (auto const& other : plan.linkUnits)
            if (other.output == lu.output)
                return std::unexpected(std::format(
                    "the artifact '{}' of '{}' would be written to '{}', which "
                    "target '{}' of this build also produces",
                    r.target.name, owner, lu.output.generic_string(), other.targetName));

        std::set<std::string> closure{owner};
        std::set<std::size_t> seen{r.packageIndex};
        {
            std::vector<std::size_t> work{r.packageIndex};
            while (!work.empty()) {
                const auto i = work.back(); work.pop_back();
                if (auto it = directPackageDeps.find(i); it != directPackageDeps.end())
                    for (auto j : it->second)
                        if (seen.insert(j).second) {
                            work.push_back(j);
                            closure.insert(qualified_package_name(packages[j].manifest));
                        }
            }
        }
        // An artifact is an independent program of its package, even when
        // that package also provides a shared image to other consumers.
        for (auto const& cu : plan.compileUnits) {
            if (!closure.contains(cu.packageName)) continue;
            if (!links_objects_of(cu.packageName, r.packageIndex)) continue;
            if (mcpp::links_unconditionally(cu.kind)) lu.objects.push_back(cu.object);
        }
        if (!r.target.main.empty()) {
            const auto entry = pkg.root / r.target.main;
            lu.entryMain = entry;
            // The package's `sources` glob normally scanned its entry already
            // (every other image leaves it out as a foreign entry); when it did
            // not, the entry is compiled here with the package's own flags.
            std::optional<std::filesystem::path> entryObject;
            for (auto const& cu : plan.compileUnits)
                if (cu.source == entry) { entryObject = cu.object; break; }
            if (!entryObject) {
                const auto depExtTable = mcpp::extension_table_for(
                    pkg.manifest.buildConfig.moduleExtensions,
                    pkg.manifest.buildConfig.deviceExtensions);
                CompileUnit main_cu;
                main_cu.source      = entry;
                main_cu.packageName = owner;
                main_cu.kind        = mcpp::classify(entry, depExtTable);
                if (pkg.usageResolved) {
                    auto attributed = mcpp::modgraph::unit_include_dirs(pkg);
                    main_cu.localIncludeDirs      = std::move(attributed.local);
                    main_cu.localIncludeDirsAfter = pkg.privateBuild.includeDirsAfter;
                    main_cu.localIncludeDirsSystem = std::move(attributed.system);
                    main_cu.packageCflags         = pkg.privateBuild.cflags;
                    main_cu.packageCxxflags       = pkg.privateBuild.cxxflags;
                } else {
                    main_cu.localIncludeDirs = local_include_dirs_for_manifest(pkg.root, pkg.manifest);
                    main_cu.localIncludeDirsAfter =
                        local_include_dirs_after_for_manifest(pkg.root, pkg.manifest);
                    main_cu.packageCflags   = pkg.manifest.buildConfig.cflags;
                    main_cu.packageCxxflags = pkg.manifest.buildConfig.cxxflags;
                }
                mcpp::modgraph::normalize_include_flags(pkg.root, main_cu.packageCflags);
                mcpp::modgraph::normalize_include_flags(pkg.root, main_cu.packageCxxflags);
                apply_c_standard(main_cu);
                const auto scanned = mcpp::modgraph::scan_entry_file(entry, owner, depExtTable);
                for (auto const& req : scanned.requires_) main_cu.imports.push_back(req.logicalName);
                main_cu.declaration = scanned.provides
                    ? mcpp::modgraph::ModuleDeclaration::Unknown : scanned.declaration;
                main_cu.object = object_for(entry, owner,
                    std::filesystem::relative(entry, pkg.root), r.packageIndex).object;
                plan.compileUnits.push_back(main_cu);
                entryObject = main_cu.object;
            }
            lu.objects.push_back(*entryObject);
        }
        // The program's beginning from an entry target (§24.3), resolved
        // against its own package's dependencies.
        std::optional<EntrySelection> selectedEntry;
        if (!r.target.mainFrom.empty()) {
            auto sel = select_entry(r.packageIndex, pkg.manifest, r.target);
            if (!sel) return std::unexpected(sel.error());
            selectedEntry = *sel;
            auto object = begin_with_entry(lu, r.target, *selectedEntry);
            if (!object) return std::unexpected(object.error());
            lu.objects.push_back(*object);
            auto const& providerRoot = selectedEntry->packageIndex == 0
                ? projectRoot : packages[selectedEntry->packageIndex].root;
            lu.entryMain = providerRoot / selectedEntry->target->main;
        }
        {
            std::vector<std::size_t> linked;
            for (auto i : seen)
                if (links_objects_of(qualified_package_name(packages[i].manifest), r.packageIndex))
                    linked.push_back(i);
            if (auto rs = settle_start(lu, r.target, selectedEntry ? &*selectedEntry : nullptr, linked); !rs)
                return std::unexpected(rs.error());
        }
        for (auto const& cu : plan.compileUnits) {
            if (!closure.contains(cu.packageName)) continue;
            if (!links_objects_of(cu.packageName, r.packageIndex)) continue;
            if (!is_implementation_source(cu.kind)) continue;
            if (lu.entryMain && cu.source == *lu.entryMain) continue;
            if (entryFilesAcrossTargets.contains(cu.source)) continue;
            lu.objects.push_back(cu.object);
        }
        // Only this program's closure contributes shared links. Walking every
        // compile unit also picked up consumers of its sibling shared image
        // and made the artifact depend on that image instead of its own code.
        for (auto i : seen)
            if (links_objects_of(qualified_package_name(packages[i].manifest), r.packageIndex))
                append_direct_shared_deps(lu, i);
        // The plan's own line pools the dependencies' flags and holds the
        // root's own, in a workspace plan not a member's: the program links
        // with its closure's line, as a member's program and a dependency's
        // shared library do (SPEC-004 §9.6), in a group that places nothing.
        {
            BuildPlan::LinkGroup group;
            group.linkOnly   = true;
            group.productDir = lu.output.parent_path();
            group.ldflags    = closure_ldflags(r.packageIndex, seen);
            std::vector<mcpp::modgraph::PackageRoot> closurePackages;
            for (auto i : seen) closurePackages.push_back(packages[i]);
            derive_runtime(closurePackages, group.productDir, group);
            lu.linkGroup = static_cast<int>(plan.linkGroups.size());
            plan.linkGroups.push_back(std::move(group));
        }
        plan.linkUnits.push_back(std::move(lu));
    }

    // 6. The targets of the selected workspace members (workspace design
    //    2026-09-29 §15).
    //
    // Each target of a selected member is a link unit of this plan, linked
    // from the member's closure the way the member's own build linked it when
    // it was a root: its objects, those of every package it reaches, and its
    // entry. Its output is in the member's product directory, `bin/<name>/`
    // (`bin/` for a rooted workspace's own package), with the files its
    // runtime needs beside it: the deploy set of its closure and the
    // graph-built shared libraries it loads. The link flags and the runtime
    // files are the closure's, held in the member's link group, so a member
    // links nothing that only another member needs.
    std::set<std::string> memberDevDepPackages;
    for (std::size_t mi = 1; mi < packages.size(); ++mi) {
        auto const& pkg = packages[mi];
        if (!pkg.selectedMember) continue;
        const auto owner = qualified_package_name(pkg.manifest);
        const auto productDir = pkg.memberProducts.empty()
            ? std::filesystem::path("bin")
            : std::filesystem::path("bin") / pkg.memberProducts;
        auto place = [&](const std::filesystem::path& o) { return productDir / o.filename(); };

        // The closure: the member, what it reaches through its dependency
        // edges (no `artifacts` edge), and under `mcpp test` its
        // dev-dependencies, which are its own and are not walked further
        // than their own dependencies.
        std::set<std::size_t> closureIdx{mi};
        std::set<std::string> ownDevDeps;
        {
            std::vector<std::size_t> work{mi};
            auto push = [&](std::size_t j) {
                if (closureIdx.insert(j).second) work.push_back(j);
            };
            for (auto const& [depName, spec] : pkg.manifest.devDependencies)
                for (auto const& candidate : dependency_name_candidates(depName, spec))
                    if (auto it = packageIndexByName.find(candidate);
                        it != packageIndexByName.end() && it->second != mi) {
                        memberDevDepPackages.insert(
                            qualified_package_name(packages[it->second].manifest));
                        ownDevDeps.insert(qualified_package_name(packages[it->second].manifest));
                        push(it->second);
                        break;
                    }
            while (!work.empty()) {
                const auto i = work.back(); work.pop_back();
                if (auto it = directPackageDeps.find(i); it != directPackageDeps.end())
                    for (auto j : it->second) {
                        if (artifactEdges.contains({i, j})) continue;
                        push(j);
                    }
            }
        }
        std::set<std::string> closure;
        for (auto i : closureIdx) closure.insert(qualified_package_name(packages[i].manifest));

        // The member's link group: the closure's link flags after the
        // graph's (`graphLdflags`: the profile and the ABI words, and not the
        // workspace's own package's `[build] ldflags`, which are that
        // package's), in the order a root build gives them (the member, then
        // its dependencies in discovery order), and the closure's runtime.
        BuildPlan::LinkGroup group;
        group.member = owner;
        group.productDir = productDir;
        group.ldflags = manifest.buildConfig.graphLdflags;
        for (auto i : closureIdx)
            for (auto const& f : packages[i].linkUsage.ldflags)
                group.ldflags.push_back(f);
        // The runtime files are those of the closure and of every package a
        // program the closure ships through `artifacts` reaches: the program
        // is placed beside the member's programs and loads its own runtime
        // there, as it did beside a root's program in `bin/`.
        {
            std::set<std::size_t> runtimeIdx = closureIdx;
            std::vector<std::size_t> work;
            for (auto const& [i, j] : artifactEdges)
                if (closureIdx.contains(i) && runtimeIdx.insert(j).second) work.push_back(j);
            while (!work.empty()) {
                const auto i = work.back(); work.pop_back();
                if (auto it = directPackageDeps.find(i); it != directPackageDeps.end())
                    for (auto j : it->second)
                        if (runtimeIdx.insert(j).second) work.push_back(j);
            }
            std::vector<mcpp::modgraph::PackageRoot> closurePackages;
            for (auto i : runtimeIdx) closurePackages.push_back(packages[i]);
            derive_runtime(closurePackages, productDir, group);
        }
        const int groupIndex = static_cast<int>(plan.linkGroups.size());

        bool memberTestMode = std::ranges::any_of(pkg.manifest.targets, [](auto const& t) {
            return t.kind == mcpp::manifest::Target::TestBinary;
        });
        if (memberTestMode)
            if (auto why = test_output_collision(pkg.manifest, naming, productDir, applicationsAreExecutables,
                                                 folds_case(outputDir), place))
                return std::unexpected(*why);
        const auto memberExtTable = mcpp::extension_table_for(
            pkg.manifest.buildConfig.moduleExtensions,
            pkg.manifest.buildConfig.deviceExtensions);
        std::vector<LinkUnit> units;
        // The sources of the member's dev-dependencies that define `main`
        // (gtest_main.cc): a beginning of a test that defines none.
        std::set<std::filesystem::path> memberMainSources;
        for (auto const& cu : plan.compileUnits)
            if (ownDevDeps.contains(cu.packageName) && is_implementation_source(cu.kind)
                && source_defines_main(cu.source))
                memberMainSources.insert(cu.source);
        for (auto const& t : pkg.manifest.targets) {
            if (memberTestMode && t.kind != mcpp::manifest::Target::TestBinary) continue;
            if (t.kind == mcpp::manifest::Target::Entry) continue;   // §24.3
            // A member's shared libraries are linked once, with the graph's
            // shared libraries (above), and placed in its product directory.
            if (t.kind == mcpp::manifest::Target::SharedLibrary) {
                const auto out = target_output(t, naming);
                group.placements.push_back({out, place(out)});
                for (auto const& alias : runtime_aliases_for_target(t, naming))
                    group.placements.push_back({alias, place(alias)});
                continue;
            }
            LinkUnit lu;
            lu.targetName = t.name;
            lu.package    = owner;
            lu.memberOf   = owner;
            lu.linkGroup  = groupIndex;
            if (t.kind == mcpp::manifest::Target::Library) {
                lu.kind   = LinkUnit::StaticLibrary;
                lu.output = place(target_output(t, naming));
                lu.libraryWord = t.name;
            } else if (t.kind == mcpp::manifest::Target::Application
                       && mcpp::toolchain::triple::application_form(targetTriple)
                          == mcpp::toolchain::triple::ApplicationForm::SharedObject) {
                lu.kind   = LinkUnit::SharedLibrary;
                lu.output = place(target_output(t, naming, /*asSharedObject=*/true));
                lu.importLibrary = import_library_for(t, naming);
                if (!lu.importLibrary.empty()) lu.importLibrary = place(lu.importLibrary);
                lu.soname = soname_in_form(t, naming);
                lu.exportPatterns = t.exportPatterns;
                for (auto const& alias : runtime_aliases_for_target(t, naming))
                    lu.runtimeAliases.push_back(place(alias));
            } else {
                lu.kind   = t.kind == mcpp::manifest::Target::TestBinary
                          ? LinkUnit::TestBinary : LinkUnit::Binary;
                lu.output = t.kind == mcpp::manifest::Target::TestBinary
                          ? productDir / target_output(t, naming).lexically_relative("bin")
                          : place(target_output(t, naming));
                lu.windowsSubsystem = t.windowsSubsystem;
                lu.windowsEntry     = t.windowsEntry;
                if (lu.kind == LinkUnit::Binary && !t.linkageDefault.empty()) lu.holdsCLibrary = t.linkageDeclaredBy;
                if (lu.kind == LinkUnit::TestBinary) keep_what_tests_reach(lu, pkg.manifest);
            }
            lu.loaderTagFlag = loader_tag_flag(lu.kind);
            for (auto const& other : plan.linkUnits)
                if (other.output == lu.output)
                    return std::unexpected(std::format(
                        "target '{}' of workspace member '{}' would be written to "
                        "'{}', which target '{}' of this build also produces",
                        t.name, owner, lu.output.generic_string(), other.targetName));

            // A sibling shared target is another image of this member's
            // objects, not a dependency of its executable. Only another
            // package's shared target supplies its implementation by link.
            for (auto const& cu : plan.compileUnits) {
                if (!closure.contains(cu.packageName)) continue;
                if (!links_objects_of(cu.packageName, mi)) continue;
                if (mcpp::links_unconditionally(cu.kind)) lu.objects.push_back(cu.object);
            }
            if (!t.main.empty() && lu.kind != LinkUnit::StaticLibrary) {
                const auto entry = pkg.root / t.main;
                lu.entryMain = entry;
                std::optional<std::filesystem::path> entryObject;
                for (auto const& cu : plan.compileUnits)
                    if (cu.source == entry) { entryObject = cu.object; break; }
                if (!entryObject) {
                    CompileUnit main_cu;
                    main_cu.source      = entry;
                    main_cu.packageName = owner;
                    main_cu.kind        = mcpp::classify(entry, memberExtTable);
                    main_cu.testUnit    = lu.kind == LinkUnit::TestBinary;
                    if (pkg.usageResolved) {
                        auto attributed = mcpp::modgraph::unit_include_dirs(pkg);
                        main_cu.localIncludeDirs      = std::move(attributed.local);
                        main_cu.localIncludeDirsAfter = pkg.privateBuild.includeDirsAfter;
                        main_cu.localIncludeDirsSystem = std::move(attributed.system);
                        main_cu.packageCflags         = pkg.privateBuild.cflags;
                        main_cu.packageCxxflags       = pkg.privateBuild.cxxflags;
                        if (lu.kind == LinkUnit::TestBinary) with_test_usage(main_cu, pkg);
                    } else {
                        main_cu.localIncludeDirs = local_include_dirs_for_manifest(pkg.root, pkg.manifest);
                        main_cu.localIncludeDirsAfter =
                            local_include_dirs_after_for_manifest(pkg.root, pkg.manifest);
                        main_cu.packageCflags   = pkg.manifest.buildConfig.cflags;
                        main_cu.packageCxxflags = pkg.manifest.buildConfig.cxxflags;
                    }
                    mcpp::modgraph::normalize_include_flags(pkg.root, main_cu.packageCflags);
                    mcpp::modgraph::normalize_include_flags(pkg.root, main_cu.packageCxxflags);
                    apply_c_standard(main_cu);
                    const auto scanned = mcpp::modgraph::scan_entry_file(entry, owner, memberExtTable);
                    for (auto const& req : scanned.requires_) main_cu.imports.push_back(req.logicalName);
                    main_cu.declaration = scanned.provides
                        ? mcpp::modgraph::ModuleDeclaration::Unknown : scanned.declaration;
                    main_cu.object = object_for(entry, owner,
                        std::filesystem::relative(entry, pkg.root), mi).object;
                    plan.compileUnits.push_back(main_cu);
                    entryObject = main_cu.object;
                }
                lu.objects.push_back(*entryObject);
                if (lu.kind == LinkUnit::TestBinary) lu.ownSources.push_back(entry);
                for (auto const& source : t.testSources) lu.ownSources.push_back(pkg.root / source);
                if (!t.testSources.empty()) {
                    auto base = std::ranges::find(plan.compileUnits, entry, &CompileUnit::source);
                    const CompileUnit entryUnit = *base;
                    for (auto& extra : test_program_units(entryUnit, t, pkg.root, memberExtTable)) {
                        extra.object = object_for(extra.source, owner,
                            std::filesystem::relative(extra.source, pkg.root), mi).object;
                        lu.objects.push_back(extra.object);
                        plan.compileUnits.push_back(std::move(extra));
                    }
                }
                // Per-target entry-scoped flags (issue #131), on the unit that
                // builds this target's entry, as for a root's target.
                if (!t.defines.empty() || !t.cflags.empty() || !t.cxxflags.empty()) {
                    for (auto& cu : plan.compileUnits) {
                        if (cu.source != entry
                            && std::ranges::none_of(t.testSources, [&](auto const& s) { return cu.source == pkg.root / s; }))
                            continue;
                        for (auto const& d : t.defines) {
                            const auto element = mcpp::manifest::flag_element("-D" + d);
                            cu.packageCflags.push_back(element);
                            cu.packageCxxflags.push_back(element);
                        }
                        for (auto const& f : t.cflags)   cu.packageCflags.push_back(f);
                        for (auto const& f : t.cxxflags) cu.packageCxxflags.push_back(f);
                    }
                }
            }
            // A dependency's entry as this program's beginning (§24.3), as
            // for a root's target.
            std::optional<EntrySelection> selectedEntry;
            auto defaulted = test_main_default(mi, pkg.manifest, t, lu, memberMainSources);
            if (!defaulted) return std::unexpected(defaulted.error());
            const auto& begins = *defaulted ? **defaulted : t;
            if (!begins.mainFrom.empty() && lu.kind != LinkUnit::StaticLibrary) {
                auto sel = select_entry(mi, pkg.manifest, begins);
                if (!sel) return std::unexpected(sel.error());
                selectedEntry = *sel;
                auto object = begin_with_entry(lu, t, *selectedEntry);
                if (!object) return std::unexpected(object.error());
                lu.objects.push_back(*object);
                if (!lu.entryMain) {
                    auto const& providerRoot = selectedEntry->packageIndex == 0
                        ? projectRoot : packages[selectedEntry->packageIndex].root;
                    lu.entryMain = providerRoot / selectedEntry->target->main;
                }
            }
            if (lu.kind != LinkUnit::StaticLibrary) {
                std::vector<std::size_t> linked;
                for (auto i : closureIdx)
                    if (links_objects_of(qualified_package_name(packages[i].manifest), mi))
                        linked.push_back(i);
                if (auto r = settle_start(lu, t, selectedEntry ? &*selectedEntry : nullptr, linked); !r)
                    return std::unexpected(r.error());
            }
            const bool entryDefinesMain = selectedEntry.has_value()
                || (lu.entryMain && source_defines_main(*lu.entryMain));
            for (auto const& cu : plan.compileUnits) {
                if (!closure.contains(cu.packageName)) continue;
                if (!links_objects_of(cu.packageName, mi)) continue;
                if (!is_implementation_source(cu.kind)) continue;
                if (lu.entryMain && cu.source == *lu.entryMain) continue;
                if (entryFilesAcrossTargets.contains(cu.source)) continue;
                // A main-providing object beneath the dev-dependencies
                // (gtest_main.o) only for a test with no main of its own, as
                // for a root.
                if (entryDefinesMain
                    && (depMainSources.contains(cu.source)
                        || (ownDevDeps.contains(cu.packageName) && source_defines_main(cu.source)))) continue;
                lu.objects.push_back(cu.object);
            }
            if (lu.kind != LinkUnit::StaticLibrary) {
                const auto before = lu.implicitInputs.size();
                // The shared libraries of the packages whose objects it links
                // (links_objects_of), its own package's included.
                for (auto i : closureIdx)
                    if (links_objects_of(qualified_package_name(packages[i].manifest), mi))
                        append_direct_shared_deps(lu, i);
                // The graph-built shared libraries this unit loads are placed
                // beside it.
                for (std::size_t k = before; k < lu.implicitInputs.size(); ++k) {
                    auto const& in = lu.implicitInputs[k];
                    if (in.parent_path() == productDir) continue;
                    // What a PE consumer links is the import library; the
                    // loader reads the `.dll` beside it.
                    if (naming.sharedNeedsImportLib
                        && in.filename().string().ends_with(naming.staticLibExt))
                        continue;
                    const bool seen = std::ranges::any_of(group.placements,
                        [&](auto const& pl) { return pl.source == in; });
                    if (!seen) group.placements.push_back({in, place(in)});
                }
            }
            units.push_back(std::move(lu));
        }
        // Every graph-built shared library of the closure is placed beside
        // the member's images, not only those its units link: a library that
        // another shared library needs (libffi under libwayland-client) is
        // found there, as it is in `bin/` beside a root's program.
        const bool loadsLibraries = std::ranges::any_of(units, [](const LinkUnit& u) {
            return u.kind != LinkUnit::StaticLibrary;
        });
        for (auto i : closureIdx) {
            if (!loadsLibraries) break;
            auto it = sharedTargetsByPackage.find(i);
            if (it == sharedTargetsByPackage.end()) continue;
            for (auto t : it->second) {
                auto const& dep = sharedDepTargets[t];
                std::vector<std::filesystem::path> files{dep.output};
                for (auto const& alias : runtime_aliases_for_target(dep.target, naming))
                    files.push_back(alias);
                for (auto const& f : files) {
                    if (f.parent_path() == productDir) continue;
                    const bool seen = std::ranges::any_of(group.placements,
                        [&](auto const& pl) { return pl.source == f; });
                    if (!seen) group.placements.push_back({f, place(f)});
                }
            }
        }
        // A program the closure ships through `artifacts` (mcpp#711) is linked
        // once, at `bin/`, and placed beside the member's programs, where a
        // program that launches it looks for it.
        for (auto const& r : artifactRequests) {
            const bool requested = std::ranges::any_of(artifactEdges, [&](auto const& e) {
                return closureIdx.contains(e.first) && e.second == r.packageIndex;
            });
            if (!requested) continue;
            std::filesystem::path out;
            for (auto const& u : plan.linkUnits)
                if (u.artifactOf == qualified_package_name(packages[r.packageIndex].manifest)
                    && u.targetName == r.target.name) { out = u.output; break; }
            if (out.empty()) continue;
            const bool seen = std::ranges::any_of(group.placements,
                [&](auto const& pl) { return pl.source == out; });
            if (!seen && out.parent_path() != productDir)
                group.placements.push_back({out, place(out)});
        }
        plan.linkGroups.push_back(std::move(group));
        for (auto& u : units) plan.linkUnits.push_back(std::move(u));
    }

    // A product directory is a directory: nothing this plan writes may take
    // its path as a file (a program of the workspace's own package named as a
    // member, say).
    for (auto const& g : plan.linkGroups) {
        if (g.linkOnly || g.productDir == std::filesystem::path("bin")) continue;
        for (auto const& u : plan.linkUnits) {
            bool clash = u.output == g.productDir;
            for (auto const& a : u.runtimeAliases) clash = clash || a == g.productDir;
            if (!clash) continue;
            const auto member = std::ranges::find_if(packages, [&](auto const& p) {
                return p.selectedMember && qualified_package_name(p.manifest) == g.member; });
            mcpp::build::refusal::record_members(mcpp::build::refusal::Code::ProductDirectoryCollision, {member->root});
            return std::unexpected(std::format(
                "[product-directory-collision] '{}' is the program '{}' of the workspace's own package and the product "
                "directory of the member '{}'\n"
                "  help: give the member a namespace, which then qualifies its directory; or rename the {}",
                u.output.generic_string(), u.targetName, g.member,
                u.kind == LinkUnit::TestBinary ? "test's file or directory" : "target"));
        }
    }

    // POSITION INDEPENDENCE IS A PROPERTY OF THE TARGET (pack drive and
    // selection design 2026-10-01, B2). It was decided by a census of the
    // graph: any shared library among the link units put `-fPIC` on every
    // unit. A workspace's `--workspace` plan holds the member that builds a
    // shared library and a `-p` plan of another member does not, while both
    // compile into one build directory, so each switch between them recompiled
    // every member (measured on 2026.10.1.1). The answer must not depend on
    // the selection, and an object compiled once must serve a program and a
    // shared object alike, as rustc's default relocation model does on these
    // targets: every unit of a target whose objects are ELF and that has a
    // loader is compiled position-independent. Mach-O compilers produce PIC
    // by default, PE has no such flag, and WebAssembly and freestanding
    // targets have no shared objects of this kind.
    {
        // An empty target is the host's, which `Triple{}` does not describe.
        auto t = mcpp::toolchain::triple::parse(tc.targetTriple);
        const auto target = t ? *t : mcpp::toolchain::triple::host_triple();
        plan.needsPic = target.object_format() == mcpp::toolchain::triple::ObjectFormat::Elf
                     && !target.is_freestanding();
    }

    // A PACKAGE INSTANCE'S OBJECTS LIE IN A DIRECTORY ITS CONFIGURATION NAMES
    // (design 2026-11-19 §11.1, mcpp#953 D5): `obj/<package>/<digest>/`, and its
    // BMIs in `<bmi dir>/<package>/<digest>/`. A separate directory level and
    // not `<package>@<digest>`: ninja shell-quotes an output holding a
    // character outside `A-Za-z0-9_+,-./`, and a rule that writes `"$out.d"`
    // then names a file with quotes in it (measured). A build directory is named by
    // the configuration's lineage, which holds no package's features, and one
    // command unifies a shared package's features over its selection
    // (docs/07): `mcpp test` adds what the dev-dependencies enable, `-p X` and
    // `-p Y` request different unions. One object path then stood for two
    // command lines, and each switch compiled the package again (measured:
    // 43 such edges between two members of a 31-member workspace; the
    // fixture of e2e 953 recompiled its shared package at every switch). The
    // digest covers what decides a unit's command line -- the package's own
    // include directories and flags, its features' defines among them -- and
    // the digests of the packages whose modules it imports, whose BMI paths
    // its command names. It holds no version and no compiler build, so an
    // upgrade keeps the paths. It holds no unit either (mcpp#986): `mcpp test`
    // keeps a package's units that an inactive feature gates and `mcpp build`
    // drops them, and a digest of the unit set gave the two plans two
    // instances of one configuration, so every unit compiled again in the
    // second. The root's units keep their place: one plan has one root, and
    // its command line is the configuration's.
    {
        const std::vector<std::filesystem::path> immutable = [&] {
            auto roots = storeRoots;
            roots.push_back(mcpp::home::root());
            return roots;
        }();
        auto beneath_immutable = [&](const std::filesystem::path& d) {
            return std::ranges::any_of(immutable, [&](const std::filesystem::path& r) {
                const auto rel = d.lexically_relative(r);
                return !rel.empty() && *rel.begin() != "..";
            });
        };
        for (auto& cu : plan.compileUnits)
            cu.trackSystemHeaders = !std::ranges::all_of(cu.localIncludeDirsSystem, beneath_immutable);
    }
    const auto rootPackageName = manifest.package.virtualRoot
        ? std::string{} : qualified_package_name(manifest);
    std::map<std::string, std::string> instanceDirs;   // package -> `<slug>/<digest>`
    {
        std::map<std::string, std::set<std::string>> own;          // package -> its configurations
        std::map<std::string, std::set<std::string>> importsOf;    // package -> providers
        // A directory is spelled relative to the store or the project that
        // holds it: the digest names a directory a cached BMI records, so it
        // is the same on every machine that shares the entry.
        auto portable = [&](const std::filesystem::path& d) {
            for (auto const& store : storeRoots)
                if (auto rel = d.lexically_relative(store); !rel.empty() && !rel.generic_string().starts_with(".."))
                    return "<store>/" + rel.generic_string();
            if (auto rel = d.lexically_relative(projectRoot); !rel.empty() && !rel.generic_string().starts_with(".."))
                return "<project>/" + rel.generic_string();
            return d.generic_string();
        };
        // THE BUILD PROGRAM'S OUTPUT DIRECTORY (design 2026-12-18 D15, mcpp#1101):
        // a source the package's program wrote is compiled from the directory
        // the program ran in -- `<label>/<digest>` under the home's program
        // outputs, `<digest>/<package>` under a tree's `target/.build-mcpp/out`
        // -- and a BMI records where its partitions were read. Two selections
        // that gave the program two directories (two feature unions, two values
        // of a variable it names) wrote one BMI path from two places, and an
        // importer compiled against one read the other with a CRC mismatch. The
        // directory names the instance; the unit set does not.
        const auto programOut = mcpp::home::cache_root() / "out";
        auto program_out_of = [&](const CompileUnit& cu) -> std::string {
            std::vector<std::filesystem::path> parts;
            const std::vector<std::filesystem::path> all(cu.source.begin(), cu.source.end());
            const auto inTree = std::ranges::adjacent_find(all, [](const auto& a, const auto& b) {
                return a == ".build-mcpp" && b == "out"; });
            if (const auto rel = cu.source.lexically_relative(programOut); !rel.empty() && *rel.begin() != "..")
                parts.assign(rel.begin(), rel.end());
            else if (inTree != all.end())
                parts.assign(inTree + 2, all.end());
            if (parts.size() < 3) return {};
            return "G" + parts[0].generic_string() + "/" + parts[1].generic_string() + "\n";
        };
        auto flags_text = [&](const CompileUnit& cu) {
            std::string t = program_out_of(cu);
            for (auto const& d : cu.localIncludeDirs) t += "I" + portable(d) + "\n";
            for (auto const& d : cu.localIncludeDirsAfter) t += "A" + portable(d) + "\n";
            for (auto const& d : cu.localIncludeDirsSystem) t += "Y" + portable(d) + "\n";
            for (auto const& f : cu.packageCflags) t += "C" + f + "\n";
            for (auto const& f : cu.packageCxxflags) t += "X" + f + "\n";
            for (auto const& f : cu.packageAsmflags) t += "S" + f + "\n";
            return t;
        };
        auto providers_of = [&](const CompileUnit& cu) {
            std::set<std::string> out;
            for (auto const& imp : cu.imports)
                if (auto provider = mcpp::modgraph::resolve_provider(graph, cu.packageName, imp))
                    out.insert(graph.units[*provider].packageName);
            out.erase(cu.packageName);
            return out;
        };
        for (auto const& cu : plan.compileUnits) {
            if (cu.packageName.empty() || cu.packageName == rootPackageName || cu.testUnit || cu.entryUnit) continue;
            own[cu.packageName].insert(flags_text(cu));
            importsOf[cu.packageName].merge(providers_of(cu));
        }
        std::map<std::string, std::string> digest;
        std::set<std::string> visiting;
        std::function<std::string(const std::string&)> digest_of = [&](const std::string& pkg) {
            if (auto it = digest.find(pkg); it != digest.end()) return it->second;
            if (!own.contains(pkg) || !visiting.insert(pkg).second) return std::string{};
            std::string text;
            for (auto const& configuration : own[pkg]) text += configuration + "\x1e";
            for (auto const& dep : importsOf[pkg]) text += "D" + dep + "=" + digest_of(dep) + "\n";
            visiting.erase(pkg);
            return digest[pkg] = mcpp::toolchain::hash_string(text).substr(0, 8);
        };
        for (auto const& [pkg, text] : own)
            instanceDirs[pkg] = name_in_path(pkg) + "/" + digest_of(pkg);
        plan.instanceDirs = instanceDirs;
    }
    {
        std::map<std::filesystem::path, std::filesystem::path> moved;
        auto instance_object = [&](const CompileUnit& cu) -> std::optional<std::filesystem::path> {
            auto it = instanceDirs.find(cu.packageName);
            if (it == instanceDirs.end()) return std::nullopt;
            auto part = cu.object.begin();
            if (part == cu.object.end() || *part != "obj" || ++part == cu.object.end()
                || *part != std::filesystem::path(name_in_path(cu.packageName)))
                return std::nullopt;
            return std::filesystem::path("obj") / it->second / cu.object.lexically_relative(
                std::filesystem::path("obj") / name_in_path(cu.packageName));
        };
        for (auto& cu : plan.compileUnits)
            if (auto to = instance_object(cu)) {
                moved.emplace(cu.object, *to);
                cu.object = *to;
            }
        for (auto& lu : plan.linkUnits)
            for (auto& o : lu.objects)
                if (auto it = moved.find(o); it != moved.end()) o = it->second;
    }

    // EVERY PACKAGE'S BMIS LIE BELOW ITS OWN DIRECTORY, EXCEPT THE ROOT'S (pack
    // drive and selection design 2026-10-01, B1), as object files have since
    // mcpp#233. A module name identifies one module within one program
    // (mcpp#732), and a build directory serves every selection of a workspace's
    // configuration, so whether two packages provide one name is a fact about
    // the configuration that no single plan observes: a `-p` plan holds the
    // selected closure. Decided per graph, as 2026.9.30.2 did, the placement and
    // every importer's flags differed between `-p` and `--workspace`, and each
    // switch recompiled the shared members (#751). Decided by the provider
    // alone, they are the same in every plan that holds the unit. The root's
    // modules stay at their names, where every compiler looks unaided: a
    // project without dependency modules is laid out, and every command
    // spelled, as before.
    //
    // A unit is told where the BMIs it reaches lie through one module map: the
    // modules it imports, the modules those import in turn, and the module it
    // provides, each resolved in the importing package's closure by the one
    // resolver (`mcpp::modgraph::resolve_provider`). At the end of make_plan,
    // after every producer of a compile unit (a target's `main` included).
    {
        const auto traits = mcpp::toolchain::bmi_traits(tc);
        // A workspace plan's root is virtual and provides nothing, so every
        // member is placed below its own directory, whatever it is named.
        const auto rootPackage = manifest.package.virtualRoot
            ? std::string{} : qualified_package_name(manifest);
        auto basename = [&](std::string_view name) {
            std::string out;
            for (char c : name) out.push_back(c == ':' ? '-' : c);
            out += traits.bmiExt;
            return out;
        };
        auto bmi_file = [&](std::string_view provider, std::string_view name) {
            if (provider == rootPackage) return basename(name);
            auto it = instanceDirs.find(std::string(provider));
            return (it == instanceDirs.end() ? std::string(provider) : it->second) + "/" + basename(name);
        };
        auto bmi_path = [&](std::string_view provider, std::string_view name) {
            return std::string(traits.bmiDir) + "/" + bmi_file(provider, name);
        };
        for (auto& cu : plan.compileUnits)
            if (!cu.providesModule.empty())
                cu.bmiFile = bmi_file(cu.packageName, cu.providesModule);

        const bool gcc = traits.moduleFileUsePrefix.empty();
        // A relocated GCC compile names its own BMI through a copy of its map
        // (design 2026-11-19 §10.6), and GCC's mapper answers only what it
        // lists: a unit that provides a module is given a map wherever its BMI
        // lies, the root's included.
        const bool mapsOwn = gcc && mcpp::toolchain::output_relocation(tc).relocatable;
        std::string_view prefix = traits.moduleFileUsePrefix;
        while (!prefix.empty() && prefix.front() == ' ') prefix.remove_prefix(1);
        const bool separate = !prefix.empty() && prefix.back() == ' ';
        if (separate) prefix.remove_suffix(1);

        // Every unit, the ones the global cache will serve included: their
        // stage edges wait for the BMIs they import that this build compiles
        // (e2e 849), and find them through the same map.
        for (auto& cu : plan.compileUnits) {
            // name -> (provider package, BMI path); a name no unit of the graph
            // provides is placed by other means (`std`, a staged BMI) at its
            // name, and has no provider.
            std::map<std::string, std::pair<std::string, std::string>, std::less<>> reach;
            std::vector<std::pair<std::string, std::string>> pending;   // (importer package, name)
            for (auto const& imp : cu.imports) pending.emplace_back(cu.packageName, imp);
            while (!pending.empty()) {
                auto [importer, name] = std::move(pending.back());
                pending.pop_back();
                if (reach.contains(name)) continue;
                auto provider = mcpp::modgraph::resolve_provider(graph, importer, name);
                if (!provider) {
                    reach.emplace(name, std::pair{std::string{},
                        std::string(traits.bmiDir) + "/" + basename(name)});
                    continue;
                }
                auto const& u = graph.units[*provider];
                reach.emplace(name, std::pair{u.packageName, bmi_path(u.packageName, name)});
                for (auto const& req : u.requires_)
                    pending.emplace_back(u.packageName, req.logicalName);
            }
            const bool ownQualified = !cu.providesModule.empty() && cu.packageName != rootPackage;
            const bool importsQualified = std::ranges::any_of(reach, [&](auto const& e) {
                return !e.second.first.empty() && e.second.first != rootPackage;
            });
            if (!ownQualified && !importsQualified && !(mapsOwn && !cu.providesModule.empty()))
                continue;   // every BMI at its name

            std::map<std::string, std::string, std::less<>> entries;   // name -> BMI path
            for (auto const& [name, at] : reach) entries.emplace(name, at.second);
            if (!cu.providesModule.empty())
                entries.emplace(cu.providesModule, bmi_path(cu.packageName, cu.providesModule));
            // GCC's mapper answers only what it lists: the standard library's
            // modules are listed where GCC's own mapper puts them.
            if (gcc)
                for (auto const* std_name : {"std", "std.compat"})
                    entries.emplace(std_name, std::string(traits.bmiDir) + "/" + basename(std_name));

            // GCC's map names the BMI directory as its repository (`$root`)
            // and every path below it, as GCC's own mapper does for a unit
            // given no map. A BMI records the paths of the modules it imports
            // as its compile's mapper spelt them, and an importer finds an
            // INDIRECT import at that recorded path below its own repository:
            // a root unit compiled without a map, imported by one compiled with
            // a repository other than the BMI directory, would send that
            // importer to `<name>.gcm` beside the build directory.
            ModuleScope scope;
            const std::string root = std::string(traits.bmiDir) + "/";
            if (gcc) scope.content = "$root " + std::string(traits.bmiDir) + "\n";
            for (auto const& [name, path] : entries)
                scope.content += name + " "
                    + (gcc && path.starts_with(root) ? path.substr(root.size()) : path) + "\n";
            if (!gcc && importsQualified) {
                // `-fmodule-file=<name>=<path>` (clang) or `/reference
                // <name>=<path>` (MSVC) for each module the unit imports that
                // does not lie at its name, absolute, so that a compilation
                // database read from another directory names the same files.
                // The unit's own module is written through `-fmodule-output=`
                // or `/ifcOutput`, and is not loaded. clang reads an argument
                // file by GNU rules on every host, where a backslash escapes
                // (#247), so its paths are written with forward slashes; MSVC
                // reads it by its own rules and takes native paths.
                for (auto const& [name, at] : reach) {
                    if (at.first.empty() || at.first == rootPackage) continue;
                    auto bmi = outputDir / std::filesystem::path(at.second);
                    const auto value = name + "="
                        + (separate ? bmi.make_preferred().string() : bmi.generic_string());
                    if (separate) {
                        scope.arguments.push_back(std::string(prefix));
                        scope.arguments.push_back(value);
                    } else {
                        scope.arguments.push_back(std::string(prefix) + value);
                    }
                }
            }
            // The key names both files. Two units may share a map and differ in
            // their arguments (a module and a unit that imports it list the same
            // BMIs; only the importer loads one), so the hash covers both, by
            // the relative paths they hold: the key is the same in every build
            // directory, as the map's own content is.
            std::string identity = scope.content;
            if (!scope.arguments.empty()) {
                identity += "loads";
                for (auto const& [name, at] : reach)
                    if (!at.first.empty() && at.first != rootPackage)
                        identity += " " + name + "=" + at.second;
            }
            const auto key = std::format("{}-{}", cu.packageName,
                mcpp::toolchain::hash_string(identity).substr(0, 8));
            cu.moduleScope = key;
            scope.mapFile = std::filesystem::path("modmap") / (key + ".map");
            if (gcc) {
                cu.packageCxxflags.push_back(mcpp::manifest::flag_element(
                    "-fmodule-mapper=" + scope.mapFile.generic_string()));
            } else if (!scope.arguments.empty()) {
                scope.argsFile = std::filesystem::path("modmap") / (key + ".modmap");
                auto args = outputDir / scope.argsFile;
                args.make_preferred();
                cu.packageCxxflags.push_back(mcpp::manifest::flag_element("@" + args.string()));
            }
            plan.moduleScopes.try_emplace(key, std::move(scope));
        }
    }

    // A STATIC LIBRARY HOLDS ITS OWN PACKAGE'S OBJECTS (docs/12, "a static
    // archive does not carry its dependencies' code"). Each dependency's code
    // is its own package's, which a consumer's graph resolves; a program of
    // this plan links objects and never reads an archive. Collected as every
    // unit's objects, a workspace's member archives held its closure: 11 433
    // members for 2 666 objects, 5.3 GB (mcpp#874). An object that is not a
    // compile unit's -- an `object` action's -- is the package's own and stays.
    std::map<std::filesystem::path, std::string> ownerOfObject;
    for (auto const& cu : plan.compileUnits) ownerOfObject.emplace(cu.object, cu.packageName);
    for (auto& lu : plan.linkUnits) {
        if (lu.kind != LinkUnit::StaticLibrary) continue;
        std::erase_if(lu.objects, [&](const std::filesystem::path& o) {
            auto it = ownerOfObject.find(o);
            return it != ownerOfObject.end() && it->second != lu.package;
        });
    }
    // A PLATFORM THAT HIDES BY DEFAULT (`-fvisibility=hidden` in its compile
    // convention) left a shared library exporting nothing of its own, with no
    // diagnostic (design 2026-12-25, M18). Its export list is made from its own
    // package's objects, as the `.def` is made on MSVC.
    const auto imageTriple = targetTriple.empty() ? mcpp::toolchain::triple::host_triple()
                                                  : targetTriple;
    const bool elfImage = !imageTriple.is_pe() && !imageTriple.is_mach_o()
                       && !imageTriple.str().starts_with("wasm");
    auto hides = [](const std::vector<std::string>& flags) {
        return std::ranges::find(flags, "-fvisibility=hidden") != flags.end();
    };
    if (platform && platform->active && elfImage
        && (hides(platform->flags.cflags) || hides(platform->flags.cxxflags))) {
        for (auto& lu : plan.linkUnits) {
            if (lu.kind != LinkUnit::SharedLibrary) continue;
            for (auto const& o : lu.objects) {
                const auto it = ownerOfObject.find(o);
                const bool own = it != ownerOfObject.end()
                    ? it->second == lu.package
                    : o.extension() == ".o";   // an `object` action's
                if (own) lu.exportObjects.push_back(o);
            }
            if (lu.exportObjects.empty()) continue;
            lu.exportScript = std::filesystem::path("obj") / "exports" / lu.output.filename();
            lu.exportScript += ".ver";
        }
    }
    // THE C LIBRARY LEADS A MACH-O IMAGE. This format's loader runs an image's
    // initialisers before its entry, in link order, so a C library of the
    // graph (`mcpp:c-abi`, openkal-musl) is brought up by an initialiser of
    // its own (openkal-musl's port/src/mach/early_init.c). Linked after the
    // program's objects, it came too late: the registration of a test, a
    // global constructor that allocates, stopped in an allocator not yet
    // started (mcpplibs/os#22, hosted macOS). Its objects precede every other
    // package's, in their own order, as a C runtime's start objects do on ELF.
    if (targetTriple.is_mach_o()) {
        std::set<std::string> cLibraries;
        for (auto const& pkg : packages)
            if (std::ranges::any_of(pkg.manifest.provides,
                                    [](const std::string& p) { return p.starts_with("mcpp:c-abi"); }))
                cLibraries.insert(qualified_package_name(pkg.manifest));
        auto of_c_library = [&](const std::filesystem::path& o) {
            auto it = ownerOfObject.find(o);
            return it != ownerOfObject.end() && cLibraries.contains(it->second);
        };
        if (!cLibraries.empty())
            for (auto& lu : plan.linkUnits)
                if (lu.kind != LinkUnit::StaticLibrary) std::ranges::stable_partition(lu.objects, of_c_library);
    }
    for (auto& v : artifactVariants) plan.compileUnits.push_back(std::move(v));
    apply_own_standards(plan, packages, tc);
    if (msvcTarget) state_program_databases(plan);

    // A PROGRAM THAT HOLDS ITS C LIBRARY has no loader: it takes no shared
    // library, and where the C library is the system's own nothing holds it.
    for (auto const& lu : plan.linkUnits) {
        if (lu.holdsCLibrary.empty()) continue;
        if (!mcpp::toolchain::target_supports_full_static(tc.targetTriple,
                                                          mcpp::toolchain::platform::supports_full_static()))
            return std::unexpected(std::format(
                "{}: a program of {} has its C library from the system and cannot hold it\n"
                "       state it for the systems it is meant for: [target.'cfg(os = \"linux\")'.targets.{}]",
                lu.holdsCLibrary, tc.targetTriple.empty() ? std::string("this system") : tc.targetTriple,
                lu.targetName));
        if (!lu.sharedImages.empty())
            return std::unexpected(std::format(
                "{}: '{}' takes the shared library {} of this build, and a program that holds its C library "
                "has no loader for one\n"
                "       link that library static (`linkage = \"static\"` on the dependency), or leave the statement out",
                lu.holdsCLibrary, lu.targetName, lu.sharedImages.front().image.filename().string()));
    }
    return plan;
}

// The name is resolved as `${mcpp.target_file:}` resolves it; the token becomes
// the absolute path of the list the backend writes, one object per line
// (`objects`) or in response-file quoting (`objects_rsp`).
bool substitute_objects_tokens(const BuildPlan& plan, std::string& s, std::string_view actingMember,
                               std::vector<std::string>& units,
                               std::set<std::string>& unresolved,
                               std::map<std::string, std::vector<std::string>>& ambiguous) {
    bool used = false;
    constexpr std::array<std::pair<std::string_view, std::string_view>, 2> kTokens{{
        {"${mcpp.objects:", ".list"}, {"${mcpp.objects_rsp:", ".rsp"}}};
    for (auto [head, suffix] : kTokens) {
        for (std::size_t p; (p = s.find(head)) != std::string::npos; ) {
            auto close = s.find('}', p);
            if (close == std::string::npos) break;
            used = true;
            auto name = s.substr(p + head.size(), close - p - head.size());
            auto answer = resolve_target_file(plan, name, actingMember);
            if (answer.output.empty()) unresolved.insert(name);
            else if (!answer.members.empty()) ambiguous[name] = answer.members;
            if (!answer.output.empty() && std::ranges::find(units, answer.output) == units.end())
                units.push_back(answer.output);
            s.replace(p, close - p + 1, objects_list_path(plan, answer.output, suffix).generic_string());
        }
    }
    return used;
}

std::map<std::string, std::int64_t> read_instances(const std::filesystem::path& outputDir) {
    std::map<std::string, std::int64_t> out;
    std::ifstream in(outputDir / "instances.tsv", std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        const auto tab = line.find('\t');
        if (tab == std::string::npos) continue;
        // What follows the time, a release before 2026.12.29.1 wrote.
        std::from_chars(line.data() + tab + 1, line.data() + line.size(), out[line.substr(0, tab)]);
    }
    return out;
}

void write_instances(const std::filesystem::path& outputDir,
                     const std::map<std::string, std::int64_t>& instances) {
    std::string text;
    for (auto const& [dir, when] : instances) text += std::format("{}\t{}\n", dir, when);
    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);
    const auto file = outputDir / "instances.tsv";
    auto tmp = file;
    tmp += std::format(".{:x}.tmp", std::random_device{}());
    { std::ofstream(tmp, std::ios::binary | std::ios::trunc) << text; }
    std::filesystem::rename(tmp, file, ec);
    if (ec) std::filesystem::remove(tmp, ec);
}

namespace {
std::int64_t now_seconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
}  // namespace

void write_resolution(const BuildPlan& plan, std::string_view text) {
    mcpp::home::write_replacing(plan.resolution_record(), text);
    if (!plan.stateDir.empty()) mcpp::home::write_replacing(plan.outputDir / "resolution.json", text);
}

void record_instances(const std::filesystem::path& outputDir, const std::vector<std::string>& used,
                      bool sharedPlans) {
    std::optional<mcpp::home::FileLock> held;
    if (sharedPlans) {
        auto lock = mcpp::home::FileLock::acquire(outputDir, ".mcpp-instances.lock",
            {.resource = "the record of this configuration's package instances", .doing = "recording a plan's instances"});
        if (!lock) {
            mcpp::diag::degraded("build/instances-record",
                                 std::format("{} [{}]", lock.error().message(), lock.error().token()),
                                 "this plan's package instances keep the date of their last record, "
                                 "and an age-based clean may take one this plan still uses");
            return;
        }
        held.emplace(std::move(*lock));
    }
    auto instances = read_instances(outputDir);
    for (auto const& dir : used) instances[dir] = now_seconds();
    if (!instances.empty()) write_instances(outputDir, instances);
}

std::vector<std::string> uses_of(const std::filesystem::path& list, std::string_view word) {
    std::vector<std::string> out;
    std::ifstream in(list, std::ios::binary);
    for (std::string line; std::getline(in, line);)
        if (line.size() > word.size() && line.starts_with(word) && line[word.size()] == ' ')
            out.push_back(line.substr(word.size() + 1));
    return out;
}

void record_replay(const std::filesystem::path& outputDir, const std::filesystem::path& stateDir) {
    const auto list = stateDir / "uses.list";
    if (mcpp::home::mark_used(list))
        record_instances(outputDir, uses_of(list, "instance"), stateDir.lexically_relative(outputDir) != ".");
}

std::filesystem::path objects_list_path(const BuildPlan& plan, std::string_view output,
                                        std::string_view suffix) {
    auto p = plan.outputDir / "objects" / std::filesystem::path(std::string(output));
    p += std::string(suffix);
    return p.lexically_normal();
}

TargetFileAnswer resolve_target_file(const BuildPlan& plan, std::string_view name,
                                     std::string_view actingMember) {
    TargetFileAnswer answer;
    std::set<std::string> members;
    for (auto const& lu : plan.linkUnits) {
        if (lu.targetName != name) continue;
        answer.output = lu.output.generic_string();
        if (!actingMember.empty() && lu.memberOf == actingMember) return {answer.output, {}};
        if (!lu.memberOf.empty()) members.insert(lu.memberOf);
    }
    // One member's plan, and a name one member defines, resolve as they always
    // have: to the one unit, or to the last of the units that share the name.
    if (members.size() > 1) answer.members.assign(members.begin(), members.end());
    return answer;
}

std::expected<void, std::string> refuse_action_roles(const ActionRoleReferences& r) {
    if (!r.stageDirNoPass.empty()) {
        std::string ids;
        for (auto const& n : r.stageDirNoPass) ids += (ids.empty() ? "" : ", ") + n;
        if (!r.stageDirShared.empty())
            return std::unexpected(std::format(
                "build.mcpp action(s) [{}] reference ${{mcpp.stage_dir}}, and {}.\n"
                "  A staged tree belongs to one member, and one run of this package's "
                "program serves all of them.\n"
                "  use: provide the format from each member's own build program, or pack "
                "the members one at a time", ids, r.stageDirShared));
        if (!r.stageDirWhy.empty()) {
            return std::unexpected(std::format(
                "build.mcpp action(s) [{}] reference ${{mcpp.stage_dir}}, and no "
                "tree could be staged for this target.\n"
                "  {}\n"
                "  The format was requested and the provider was reached; what is "
                "missing is the staged\n"
                "  closure itself. A member that names a built file with "
                "${{mcpp.target_file:<name>}} instead\n"
                "  of reading the tree is unaffected on this target.",
                ids, r.stageDirWhy));
        }
        return std::unexpected(std::format(
            "build.mcpp action(s) [{}] reference ${{mcpp.stage_dir}}, and this "
            "build is not packaging.\n"
            "  The staged tree is produced by `mcpp pack` after the link, so "
            "it does not exist during\n"
            "  a plain build and there is nothing for the placeholder to name.\n"
            "  Gate the submission on the format you provide:\n"
            "      mcpp::provides_pack_format(\"<name>\");            // always\n"
            "      if (std::string_view(mcpp::pack_format()) == \"<name>\")  "
            "// then submit\n"
            "  and reach the tree with `mcpp pack --format <name>`.", ids));
    }
    if (!r.stageDirWrongRole.empty()) {
        std::string ids;
        for (auto const& n : r.stageDirWrongRole) ids += (ids.empty() ? "" : ", ") + n;
        return std::unexpected(std::format(
            "build.mcpp action(s) [{}] reference ${{mcpp.stage_dir}} with a role "
            "other than \"artifact\".\n"
            "  Only an artifact action runs after the link, and the staged tree "
            "is a link output's\n"
            "  successor: a source, object or check action is scheduled before "
            "there is anything to stage.\n"
            "  use: role = \"artifact\"", ids));
    }
    if (!r.objectsWrongRole.empty()) {
        std::string ids;
        for (auto const& n : r.objectsWrongRole) ids += (ids.empty() ? "" : ", ") + n;
        return std::unexpected(std::format(
            "build.mcpp action(s) [{}] reference ${{mcpp.objects:<name>}} or "
            "${{mcpp.objects_rsp:<name>}} with a role other than \"artifact\" or \"check\".\n"
            "  The list names the objects a link takes; a source, object or prepare action "
            "runs before\n"
            "  that link or feeds it, so the list it would read is not yet decided.\n"
            "  use: role = \"artifact\" (or \"check\")", ids));
    }
    return {};
}

std::expected<void, std::string> refuse_unresolved_references(
    const BuildPlan& plan, const std::set<std::string>& unresolvedTargets,
    const std::map<std::string, std::vector<std::string>>& ambiguousTargets,
    const std::set<std::string>& unresolvedArtifacts) {
    if (!unresolvedTargets.empty()) {
        std::string bad, known;
        for (auto const& n : unresolvedTargets) bad += (bad.empty() ? "" : ", ") + n;
        for (auto const& lu : plan.linkUnits)
            known += (known.empty() ? "" : ", ") + lu.targetName;
        return std::unexpected(std::format(
            "build.mcpp action references unknown target(s) via "
            "${{mcpp.target_file:...}}: {}\n"
            "  targets in this build: [{}]\n"
            "  (a target gated by required_features is absent unless those "
            "features are active)",
            bad, known.empty() ? std::string("none") : known));
    }

    for (auto const& [n, in] : ambiguousTargets)
        return std::unexpected(std::format(
            "build.mcpp action references ${{mcpp.target_file:{}}}, a target of "
            "each of the members {}, and its package acts for none of them.\n"
            "  use: select one of the members, or give the targets distinct names",
            n, std::format("{}", in)));

    if (!unresolvedArtifacts.empty()) {
        std::string bad, known;
        for (auto const& n : unresolvedArtifacts) bad += (bad.empty() ? "" : ", ") + n;
        for (auto const& lu : plan.linkUnits)
            if (!lu.artifactOf.empty())
                known += (known.empty() ? "" : ", ") + lu.artifactOf + "/" + lu.targetName;
        return std::unexpected(std::format(
            "build.mcpp action references unknown artifact(s) via "
            "${{mcpp.artifact:<package>/<target>}}: {}\n"
            "  artifacts in this build: [{}]\n"
            "  (an artifact exists when a dependency edge requests it with "
            "`artifacts = [\"<target>\"]`)",
            bad, known.empty() ? std::string("none") : known));
    }
    return {};
}

std::vector<std::filesystem::path>
package_link_objects(const BuildPlan& plan, std::string_view packageName) {
    std::vector<std::filesystem::path> objects;
    for (auto const& cu : plan.compileUnits)
        if (cu.packageName == packageName && mcpp::links_unconditionally(cu.kind))
            objects.push_back(cu.object);
    for (auto const& cu : plan.compileUnits)
        if (cu.packageName == packageName && is_implementation_source(cu.kind))
            objects.push_back(cu.object);
    return objects;
}

namespace {

// `V=x`: an environment assignment word, the shape mcpp's own `env` prefix
// renders before a driver's argv. Recognized so it can be skipped rather
// than mistaken for the driver or an input path.
bool std_command_is_assignment(std::string_view w) {
    auto eq = w.find('=');
    if (eq == std::string_view::npos || eq == 0) return false;
    if (!(std::isalpha(static_cast<unsigned char>(w[0])) || w[0] == '_')) return false;
    for (std::size_t i = 1; i < eq; ++i) {
        const unsigned char c = static_cast<unsigned char>(w[i]);
        if (!(std::isalnum(c) || c == '_')) return false;
    }
    return true;
}

// `2>&1`, `>file`, `<NUL`, `2>nul`, `</dev/null`: one word. `>`, `2>`, `<`,
// `>>`: the target is the next word.
enum class StdCommandRedirect { None, Attached, Detached };
StdCommandRedirect std_command_redirect_kind(std::string_view w) {
    std::size_t i = 0;
    while (i < w.size() && std::isdigit(static_cast<unsigned char>(w[i]))) ++i;
    if (i >= w.size() || (w[i] != '>' && w[i] != '<')) return StdCommandRedirect::None;
    std::size_t j = i + 1;
    if (j < w.size() && w[j] == w[i]) ++j;          // `>>`
    return j == w.size() ? StdCommandRedirect::Detached : StdCommandRedirect::Attached;
}

bool std_command_names_path(std::string_view word, const std::filesystem::path& path,
                            const std::filesystem::path& cwd) {
    std::filesystem::path w{std::string(word)};
    const auto want = path.lexically_normal();
    if (w.lexically_normal() == want) return true;
    if (!w.is_absolute() && !cwd.empty() && (cwd / w).lexically_normal() == want)
        return true;
    return false;
}

} // namespace

std::vector<std::string> split_command_words(std::string_view s, bool windows) {
    return mcpp::manifest::host_command_words(s, windows);
}

std::optional<RecoveredInvocation> recover_invocation(
    const std::vector<std::string>& commands,
    const std::filesystem::path& source,
    const std::filesystem::path& driver,
    const std::filesystem::path& defaultDirectory,
    bool windows) {
    const std::string driverText = driver.string();
    for (auto const& command : commands) {
        auto words = split_command_words(command, windows);
        std::vector<std::vector<std::string>> segments(1);
        for (auto& w : words) {
            if (w == "&&") segments.emplace_back();
            else segments.back().push_back(std::move(w));
        }
        std::filesystem::path cwd;
        for (auto& seg : segments) {
            if (seg.empty()) continue;
            if (seg.front() == "cd") {
                std::size_t k = 1;
                if (k < seg.size() && (seg[k] == "/d" || seg[k] == "/D")) ++k;
                if (k < seg.size()) cwd = std::filesystem::path{seg[k]};
                continue;
            }
            std::size_t b = 0;
            if (b < seg.size() && seg[b] == "env") ++b;
            while (b < seg.size() && std_command_is_assignment(seg[b])) ++b;
            std::vector<std::string> argv;
            for (std::size_t k = b; k < seg.size(); ++k) {
                switch (std_command_redirect_kind(seg[k])) {
                    case StdCommandRedirect::Attached: continue;
                    case StdCommandRedirect::Detached: ++k; continue;
                    case StdCommandRedirect::None:     argv.push_back(seg[k]);
                }
            }
            if (argv.empty()) continue;
            // A driver path rendered without quotes splits at its spaces.
            if (argv.front() != driverText
                && driverText.find(' ') != std::string::npos) {
                std::string joined = argv.front();
                std::size_t k = 1;
                while (k < argv.size() && joined.size() < driverText.size()) {
                    joined += ' ';
                    joined += argv[k];
                    ++k;
                }
                if (joined == driverText) {
                    argv.erase(argv.begin() + 1, argv.begin() + static_cast<std::ptrdiff_t>(k));
                    argv.front() = driverText;
                }
            }
            const bool named = std::ranges::any_of(argv, [&](const std::string& w) {
                return std_command_names_path(w, source, cwd.empty() ? defaultDirectory : cwd);
            });
            if (!named) continue;
            return RecoveredInvocation{cwd.empty() ? defaultDirectory : cwd, std::move(argv)};
        }
    }
    return std::nullopt;
}

} // namespace mcpp::build
