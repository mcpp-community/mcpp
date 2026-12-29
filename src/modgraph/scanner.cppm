// mcpp.modgraph.scanner — regex-based scan of .cppm/.cpp for module statements.
//
// Hard constraints (per docs/01 §4.2):
//   not supported: header units (import "h" / import <h>)
//   not supported: files outside [modules].sources glob
// An import or a module declaration inside a preprocessor condition marks the
// unit, whose declarations and imports are then the compiler's dependency
// scan's (`scan_packages`' `answer`, mcpp#1026).
//
// Returns a Graph or a list of detailed errors.

export module mcpp.modgraph.scanner;

import std;
import mcpp.manifest;
import mcpp.modgraph.graph;
import mcpp.modgraph.p1689;
import mcpp.source_kind;
import mcpp.toolchain.detect;

export namespace mcpp::modgraph {

struct ScanError {
    std::filesystem::path path;
    std::size_t           line   = 0;
    std::string           message;

    std::string format() const {
        if (line)
            return std::format("{}:{}: {}", path.string(), line, message);
        return std::format("{}: {}", path.string(), message);
    }
};

// Expand a glob like "src/**/*.cppm" into a list of matching paths anchored at root.
std::vector<std::filesystem::path> expand_glob(const std::filesystem::path& root,
                                               std::string_view glob);

// The files a `sources` list selects: every pattern's files, less the files
// any `!` pattern matches, whichever pattern selected them (the rows of
// `[target.<cfg>.build] sources` are appended to the list). An absolute entry
// is a literal file (a build program's generated source, outside the package)
// when `literals`, and is skipped otherwise. The one evaluation the scanner,
// the staging of a dependency and the device sources of a build program share.
std::set<std::filesystem::path> select_sources(const std::filesystem::path& root,
                                               const std::vector<std::string>& globs,
                                               bool literals = true);

// M6.x: same as expand_glob but matches DIRECTORIES (used for include_dirs
// like "*/include"). Always returns absolute paths under `root`.
std::vector<std::filesystem::path> expand_dir_glob(const std::filesystem::path& root,
                                                   std::string_view glob);

// mcpp#228: desugar brace alternation `{a,b}` into a cartesian product of
// plain globs, e.g. "a/{x,y}/**" -> ["a/x/**", "a/y/**"]. A glob with no `{`
// returns itself unchanged (the common case). Multiple and nested groups are
// supported ("a/{x,y}/{1,2}" -> 4 branches; "{a,{b,c}}" resolves the inner
// group too). Exported so unit tests can assert its behavior directly; also
// used internally at the entry of expand_glob and at the [build].flags
// per-glob-flag match point in scan_one_into, so every glob consumer sees
// alternation transparently.
std::vector<std::string> expand_braces(std::string_view glob);

// Scan a single source file. `extTable` is the OWNING PACKAGE's table — a
// dependency is classified by its own manifest, never by the consumer's.
std::expected<SourceUnit, ScanError> scan_file(const std::filesystem::path& file,
                                               const std::string&           packageName,
                                               const mcpp::ExtensionTable&  extTable);

// Scan the entry source of a target that no `sources` glob matched: a
// discovered test, or a `main` outside the globs. The unit is scan_file's when
// scan_file accepts the file. Its refusals (an import inside `#if`, a header
// unit, an extension without a role) were never applied to such a file and are
// not applied here: a file it refuses yields the line-leading imports of its
// code, with comments and raw strings removed, and the declaration form Unknown.
SourceUnit scan_entry_file(const std::filesystem::path& file,
                           const std::string&           packageName,
                           const mcpp::ExtensionTable&  extTable);

// The files a package's `sources` select, after exclusions: every file in the
// set becomes one unit of the scan. Exported so that a decision the engine takes
// BEFORE the scan (whether a dependency has sources of its own, which decides
// whether it can be a shared library) reads the scan's own selection rather
// than a second derivation of it.
std::set<std::filesystem::path>
package_source_files(const std::filesystem::path& root,
                     const mcpp::manifest::Manifest& manifest);

// The entries of a package's `sources` that name one file by its path and
// find none (#938), each stated against the table it is written in. Exported
// rather than raised by the scan: whether such an entry stops the build is the
// caller's to decide by whose tree the package is (an editable tree is
// refused; a fetched package, which its consumer cannot change, is warned of).
std::vector<ScanError> unnamed_sources(const std::filesystem::path& root,
                                       const mcpp::manifest::Manifest& manifest);

// Scan the entire package: collects all sources via manifest globs and returns a Graph.
struct ScanResult {
    Graph                       graph;
    std::vector<ScanError>      errors;
    std::vector<ScanError>      warnings;
};
ScanResult scan_package(const std::filesystem::path& root,
                        const mcpp::manifest::Manifest& manifest);

// Absolutize relative include/lib-search-path flags against the package root
// (G8b, generalized by #226). A manifest's relative include flag means
// root-relative, but ninja runs commands with cwd = the output dir, so a
// verbatim relative flag resolves against the wrong base. Recognizes the
// whole include-family prefix set — -I, -iquote, -isystem, -idirafter,
// -iprefix, -L — in BOTH the joined spelling (`-iquotehdr`) and the
// separated spelling (`-isystem` followed by a standalone `hdr` element).
// Called at every point where per-unit flag vectors are attached (the
// scanner here; plan.cppm for a target's entry unit; flags.cppm for the
// manifest-global [build] include_dirs).
//
// It reads the list as words (mcpp.manifest.flag_words) and writes it back one
// word per element, so `-isystem hdr` in one element is the separated spelling
// and a root that contains a space stays inside its word.
void normalize_include_flags(const std::filesystem::path& root,
                             std::vector<std::string>& flags);

enum class DependencyVisibility {
    Private,
    Public,
    Interface,
};

struct UsageRequirements {
    std::vector<std::filesystem::path> includeDirs;
    // #249: emitted as -idirafter (searched after system dirs); propagated
    // along the same consumer edges as includeDirs, never upgraded to -I.
    std::vector<std::filesystem::path> includeDirsAfter;
    // DEPENDENCY HEADERS AS SYSTEM HEADERS (design 2026-12-18 D17, mcpp#1095):
    // the include directories of a dependency whose source is immutable (an
    // index version, a git commit), emitted as `-isystem` after every `-I`:
    // its diagnostics are its own, as CMake, Meson and Bazel treat an
    // imported dependency. A path dependency's stay in `includeDirs`.
    std::vector<std::filesystem::path> includeDirsSystem;
    // The layer suppliers' directories, broadcast to every package (the
    // target side): system headers, searched after the dependencies' and
    // before the driver's own.
    std::vector<std::filesystem::path> includeDirsLayer;
    std::vector<std::string>           cflags;
    std::vector<std::string>           cxxflags;
    // Whole-package assembler flags. There is no `[build] asmflags = [...]`
    // manifest key to back this — a per-glob `flags = [{ glob, asmflags }]`
    // entry is the author-facing channel (scan_one_into applies it below, via
    // apply_glob_flags) — this field exists only for the engine's own
    // broadcasts, today the realised [c-abi] environment tokens (design
    // 2026-09-18 §3.2). `cflags`/`cxxflags` do NOT reach assembly wholesale:
    // `mcpp.build.compile_commands::unit_asm_flags` narrows a unit's C flags
    // to their -D/-U/-I words before letting them near a .S file (a -std= or
    // -O flag meant for the C compiler is meaningless, or worse, to GAS), so
    // a broadcast that must reach assembly UNFILTERED — `--target=`,
    // `-f[no-]short-wchar`, the object-format identity itself — has to name
    // itself here rather than ride along in cflags and be quietly dropped.
    std::vector<std::string>           asmflags;
    std::vector<std::string>           ldflags;
    std::vector<std::string>           modules;
    // The packages whose include directories this usage carries (qualified
    // names), the package itself among them when it publishes any. A unit
    // compiled with a package's headers references its symbols directly --
    // an inline function, a template -- so the link follows the compile
    // (design 2026-11-27 §3.2.1, mcpp#1031).
    std::vector<std::string>           interfacePackages;
};

// A unit's system include directories: the dependencies' then the layers',
// each once. A directory of a layer stands at the layer's place whoever else
// publishes it: the layers have an order of their own (the C++ library's
// headers precede the C library's), which the order of the edges does not have.
inline std::vector<std::filesystem::path> system_include_dirs(const UsageRequirements& u) {
    std::vector<std::filesystem::path> out;
    for (auto const& d : u.includeDirsSystem)
        if (!std::ranges::contains(u.includeDirsLayer, d) && !std::ranges::contains(out, d)) out.push_back(d);
    for (auto const& d : u.includeDirsLayer)
        if (!std::ranges::contains(out, d)) out.push_back(d);
    return out;
}


// Scan multiple packages (primary + path-based deps) into one combined Graph.
// Each SourceUnit retains its own packageName, so validate() applies the
// correct naming rules per-package.
struct PackageRoot {
    std::filesystem::path           root;
    mcpp::manifest::Manifest        manifest;
    UsageRequirements               privateBuild;
    UsageRequirements               publicUsage;
    UsageRequirements               linkUsage;
    // What the package's TESTS see beyond `privateBuild`: the public usage of
    // its `[dev-dependencies]`, under `mcpp test`. A dev-dependency reaches the
    // test units and never the package's own sources, so those compile under
    // `mcpp test` as under `mcpp build` (docs/08 "Dev-dependencies").
    UsageRequirements               testBuild;
    bool                            usageResolved = false;
    // No TARGET INSTANCE (mcpp#797): no chain of ordinary edges reaches it
    // from the root. It is resolved here -- one version per package, and its
    // tools, directory and payloads serve this build -- and it is compiled in
    // the build program's graph, not in this plan.
    bool                            buildTimeOnly = false;
    // A BUILD-PROGRAM INSTANCE: reached through a `[build-dependencies]` edge
    // and then any edges. A package may have both instances (mcpp#797, R2).
    bool                            hostInstance = false;
    // A TEST-ONLY INSTANCE: reached from the root and the selected members
    // only through a `[dev-dependencies]` edge. A target-side layer it supplies
    // serves the tests and does not change the configuration of the shipped
    // graph (docs/08 "Dev-dependencies").
    bool                            devOnly = false;
    // Its sources that define `main` behind a feature that is not active
    // (gtest_main.cc), which `mcpp test` compiles: a test with no main of its
    // own begins at one, and nothing else links them.
    std::set<std::filesystem::path> offeredMains;
    // A selected workspace member that the plan builds (workspace design
    // 2026-09-29 §15), and the directory below `bin/` its products are placed
    // in (empty: `bin/` itself). False on the plan's root and on every
    // dependency. Two fields rather than an optional string: a
    // `std::optional<std::string>` member makes this type uncopyable under
    // clang with the MSVC STL.
    bool                            selectedMember = false;
    std::string                     memberProducts;
    // Its height in the graph: greater than that of every package it depends on. The libraries packages
    // name are given to the linker from the highest down, as static ones need.
    std::size_t                     linkHeight = 0;
};

// A unit's include directories by attribute (D17): `-I` for the package's own
// directories and what its path dependencies carry, system headers for the
// immutable dependencies' and the layers'. A layer supplier compiling itself
// keeps its own directories `-I`, first: libc++'s headers precede the C
// library's in its own compiles as in everyone's.
struct UnitIncludeDirs {
    std::vector<std::filesystem::path> local;
    std::vector<std::filesystem::path> system;
};
UnitIncludeDirs unit_include_dirs(const PackageRoot& p);
// The compiler's answer for a unit the text scanner marked
// (`importsFromCompiler`): the unit with its declaration and imports as the
// compiler's dependency scan reads them under the unit's compile, or why it
// could not be scanned.
using CompilerAnswer = std::function<std::expected<SourceUnit, std::string>(const SourceUnit&)>;
// Gives `u` the declaration and the imports of such an answer.
void take_answer(SourceUnit& u, const SourceUnit& scanned);

// `closures` states each compiled package's closure (mcpp#732); a module name
// is then unique per closure, and without them in the whole graph. `answer`
// scans the units whose imports stand inside a preprocessor condition; without
// one, such a unit is an error naming it.
ScanResult scan_packages(const std::vector<PackageRoot>& packages,
                         const Closures& closures = {},
                         const CompilerAnswer& answer = {});

// Drop-in replacement that delegates per-file scanning to GCC's P1689r5
// (.ddi) output instead of regex parsing. Same ScanResult shape — used by
// cli when MCPP_SCANNER=p1689 (see docs/27).
ScanResult scan_packages_p1689(const std::vector<PackageRoot>&     packages,
                               const mcpp::toolchain::Toolchain&   tc,
                               const std::filesystem::path&        tmpDir,
                               std::span<const std::string>        stdWords,
                               const Closures&                     closures = {});

// The providers and the edges again, over units another step replaced (a
// source built as other units, SPEC-019 §5): a unit's edges are its own
// imports, not those of the file it was cut from. The checks of the scan are
// not repeated, since a replacement provides what its file provided.
void relink(ScanResult& result);

} // namespace mcpp::modgraph

module :private;

import mcpp.libs.code_text;
import mcpp.modgraph.glob;
import mcpp.libs.contents;
import mcpp.libs.path_identity;

namespace mcpp::modgraph {

namespace {

// Trim leading/trailing whitespace.
std::string_view trim(std::string_view s) {
    std::size_t i = 0, j = s.size();
    while (i < j && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    while (j > i && std::isspace(static_cast<unsigned char>(s[j-1]))) --j;
    return s.substr(i, j - i);
}

// A byte-order mark is not part of the source text, and every compiler that
// reads these files skips one. This scanner did not.
//
// MSVC writes UTF-8 with a BOM by default, so a `.cppm` whose first line is
// `export module foo;` commonly arrives as `EF BB BF e x p o r t …`. `trim`
// uses std::isspace, which is false for all three bytes, so the mark stayed
// attached to the first token, `starts_with("export")` failed, and the module
// declaration was not seen. What the author got was not a message about the
// file: the unit provided nothing, so a consumer failed later with
// `module 'foo' not found` — measured on clang 22.1.8, which compiles the same
// BOM'd file without comment.
//
// This is the shape of defect this scanner is most exposed to. It is a SECOND
// parser of a language whose first parser is the compiler, and where the two
// disagree the compiler is right by construction. The mark is therefore
// consumed once, here, where bytes become lines — not at call sites.
//
// A UTF-16/32 mark is refused rather than skipped. Those files are not UTF-8
// at all, so every subsequent line would be misread; a named refusal costs one
// branch and is the difference between a message and a mystery.
std::optional<std::string> consume_byte_order_mark(std::istream& is) {
    // Four bytes, because UTF-32's mark is four and its first two are UTF-16's.
    // Read in text mode like the rest of the scan: no mark contains 0x0D, so no
    // newline translation can occur inside one, and seeking back to an absolute
    // offset of 0 or 3 lands where it reads.
    std::array<unsigned char, 4> b{};
    int got = 0;
    for (; got < 4; ++got) {
        const int c = is.get();
        if (c == std::char_traits<char>::eof()) break;
        b[static_cast<std::size_t>(got)] = static_cast<unsigned char>(c);
    }
    const auto rewind_to = [&](int offset) {
        is.clear();
        is.seekg(offset);
    };
    if (got >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) {
        rewind_to(3);   // the mark is consumed; the text starts here
        return std::nullopt;
    }
    if (got >= 4 && ((b[0] == 0xFF && b[1] == 0xFE && b[2] == 0x00 && b[3] == 0x00) ||
                     (b[0] == 0x00 && b[1] == 0x00 && b[2] == 0xFE && b[3] == 0xFF)))
        return "file begins with a UTF-32 byte-order mark; mcpp reads source as "
               "UTF-8. Re-save the file as UTF-8 (with or without a BOM).";
    if (got >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) || (b[0] == 0xFE && b[1] == 0xFF)))
        return "file begins with a UTF-16 byte-order mark; mcpp reads source as "
               "UTF-8. Re-save the file as UTF-8 (with or without a BOM).";
    rewind_to(0);
    return std::nullopt;
}

// Is `name` something that can legally be a module's identity?
//
// A module-name is a dot-separated sequence of identifiers, optionally followed
// by `:` and one more such sequence. This is not a general validator — the
// compiler owns that — it exists to stop the scanner RECORDING an identity that
// no source could have declared.
//
// The need is not hypothetical. `is_module_name_char` admits `:` so that
// `M:part` scans as one token, which means a mis-parse of the `module` line can
// produce a "name" that is punctuation. Measured before this check existed: a
// file with a UTF-8 BOM and a private module fragment recorded a module called
// `:`, and the generated graph grew an edge for `pcm.cache/-.pcm` — a BMI for a
// module whose name is a colon. Nothing reported it, because every step after
// the mis-parse was working correctly on the answer it was given.
bool is_well_formed_module_name(std::string_view name) {
    const auto is_identifier = [](std::string_view s) {
        if (s.empty()) return false;
        if (!(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_'))
            return false;
        return std::ranges::all_of(s, [](char c) {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
        });
    };
    const auto is_dotted = [&](std::string_view s) {
        return !s.empty()
            && std::ranges::all_of(std::views::split(s, '.'), [&](auto part) {
                   return is_identifier(std::string_view(part));
               });
    };
    const auto colon = name.find(':');
    if (colon == std::string_view::npos) return is_dotted(name);
    if (name.find(':', colon + 1) != std::string_view::npos) return false;
    return is_dotted(name.substr(0, colon)) && is_dotted(name.substr(colon + 1));
}

// What is code in a source is read by one reader, mcpp.libs.code_text: it blanks
// comments and the contents of literals, to the length of the text, so a line
// of its result is the line of the source. The scanner had a reader of its own
// (`strip_noncode`: block comments and raw strings by lines, with the state
// carried from line to line), and before that two passes that gave a wrong
// answer in both directions (measured on 2026.9.10.2): a `module (exe)` line
// inside a block comment was a declaration, and `// R"(` hid every import
// after it, which is a missing edge and a build-order race. Three readers of
// one text differ; the module-name functions of the manifest read the same
// result (mcpp#963).
std::string code_text_of(std::istream& is) {
    return mcpp::libs::code_text::read(mcpp::libs::contents(is)).text;
}

bool is_module_name_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == ':';
}

// The exclusions and the walk itself are mcpp.modgraph.glob's
// (is_excluded_walk_dir, walk_glob_tree), shared with build-program inputs.

} // namespace

// mcpp#228: `{a,b}` alternation, recursively. Finds the first top-level `{`,
// its MATCHING `}` (brace-depth tracked, so a nested group's inner braces
// don't prematurely close the outer one), splits the interior on top-level
// commas (again depth-tracked, so a nested group's own commas don't split
// the outer one), then cartesian-products: each alternative is itself
// re-expanded (handles nesting, e.g. "{a,{b,c}}"), and everything AFTER the
// closing `}` is independently re-expanded and combined with every
// alternative (handles multiple groups, e.g. "a/{x,y}/{1,2}" -> 4
// branches). An unbalanced `{` (no matching `}`) is passed through as a
// literal — never a reason to fail the whole glob.
std::vector<std::string> expand_braces(std::string_view glob, int depthGuard);

std::vector<std::string> expand_braces(std::string_view glob) {
    return expand_braces(glob, 0);
}

std::vector<std::string> expand_braces(std::string_view glob, int depthGuard) {
    auto open = glob.find('{');
    if (open == std::string_view::npos) return { std::string(glob) };

    // Bound brace-nesting recursion depth: a pathological manifest with
    // deeply nested `{` should not stack-overflow. Beyond the cap, treat the
    // remainder as a literal passthrough rather than throwing — an
    // unreasonably-nested glob simply won't desugar further, it still
    // parses.
    constexpr int kMaxBraceDepth = 32;
    if (depthGuard >= kMaxBraceDepth) return { std::string(glob) };

    int depth = 0;
    std::size_t close = std::string_view::npos;
    for (std::size_t i = open; i < glob.size(); ++i) {
        if (glob[i] == '{') ++depth;
        else if (glob[i] == '}') {
            --depth;
            if (depth == 0) { close = i; break; }
        }
    }
    if (close == std::string_view::npos) return { std::string(glob) };

    std::string_view prefix = glob.substr(0, open);
    std::string_view inner  = glob.substr(open + 1, close - open - 1);
    std::string_view suffix = glob.substr(close + 1);

    std::vector<std::string_view> alts;
    int d = 0;
    std::size_t start = 0;
    for (std::size_t i = 0; i < inner.size(); ++i) {
        if (inner[i] == '{') ++d;
        else if (inner[i] == '}') --d;
        else if (inner[i] == ',' && d == 0) {
            alts.push_back(inner.substr(start, i - start));
            start = i + 1;
        }
    }
    alts.push_back(inner.substr(start));

    auto suffixBranches = expand_braces(suffix, depthGuard + 1);
    std::vector<std::string> out;
    for (auto alt : alts) {
        for (auto& altBranch : expand_braces(alt, depthGuard + 1)) {
            for (auto& sufBranch : suffixBranches) {
                out.push_back(std::string(prefix) + altBranch + sufBranch);
            }
        }
    }
    return out;
}

namespace {

// WHERE A PATTERN CAN MATCH. One without `**` matches at one depth, and every
// directory above a match matches the pattern's own first segments: a walk for it
// enters no other. (libgit2's 40 patterns each asked about the 3 329 directories
// of its archive, of which they name a dozen.)
class Way {
public:
    explicit Way(std::string_view glob)
        : anywhere_(glob.contains("**") || native_path_from_generic(glob).is_absolute()) {
        for (auto at = glob.find('/'); at != std::string_view::npos; at = glob.find('/', at + 1))
            beginnings_.push_back(glob.substr(0, at));
    }
    // Whether a match can lie beneath `dir`, a directory of the tree at `root`.
    bool through(const std::filesystem::path& dir, const std::filesystem::path& root) const {
        if (anywhere_) return true;
        const auto depth = static_cast<std::size_t>(std::ranges::distance(dir.lexically_relative(root)));
        return depth > 0 && depth <= beginnings_.size() && path_matches_glob(dir, root, beginnings_[depth - 1]);
    }
    // The directories a walk for it enters, as a key: patterns of one directory share them.
    std::string key() const {
        return anywhere_ ? "**" : beginnings_.empty() ? std::string{} : std::string(beginnings_.back());
    }

private:
    bool                          anywhere_;
    std::vector<std::string_view> beginnings_;   // the glob's first segment, its first two, ...
};

// A directory tree as a glob walk sees it, kept for the process.
//
// ONE WALK PER TREE (.agents/docs/2026-09-30-build-wall-time-progress-count-
// and-hang-plan.md, F5 and W8). A package's `sources` are patterns, and a
// pattern whose literal prefix is empty (`*/libarchive/archive_acl.c`) walked
// the whole package tree. 127 such patterns, expanded about three times per
// plan, opened libarchive's 35 directories 13,406 times, and 30,372 directory
// opens of installed packages preceded the compile of every edited file. A
// walk is now kept per root, start and way, and each pattern is matched against
// the kept list.
//
// A KEPT WALK IS CHECKED, NOT TRUSTED. Planning writes files (a build
// program's output, a descriptor's generated files), so every directory the
// walk entered is examined again before the list is reused: adding, removing
// or renaming an entry changes its directory's modification time. A directory
// modified within two seconds of the walk is never trusted, since a coarse
// clock could hide a change made in the same tick; a tree being edited is
// therefore walked every time, as before.
struct TreeListing {
    struct File {
        std::filesystem::path      path;
        std::optional<std::string> relative;   // to the glob root, generic and narrowed
    };
    std::vector<std::pair<std::filesystem::path, std::filesystem::file_time_type>> dirs;
    std::vector<File> files;
    bool trusted = true;
};

// mcpp#225: the bounded recursive-directory walk from `start`, with the
// exclusions and the symlink-cycle guard every glob walk has.
std::shared_ptr<const TreeListing> walk_tree(const std::filesystem::path& root,
                                             const std::filesystem::path& start,
                                             const Way& way) {
    namespace fs = std::filesystem;
    auto listing = std::make_shared<TreeListing>();
    const auto walkedAt = fs::file_time_type::clock::now();
    auto note_dir = [&](const fs::path& d) {
        std::error_code tec;
        const auto t = fs::last_write_time(d, tec);
        if (tec) { listing->trusted = false; return; }
        if (t > walkedAt - std::chrono::seconds(2)) listing->trusted = false;
        listing->dirs.emplace_back(d, t);
    };
    note_dir(start);

    const bool complete = walk_glob_tree(root, start,
        [&](const fs::path& d) {
            const bool enter = way.through(d, root);
            if (enter) note_dir(d);
            return enter;
        },
        [&](const fs::path& f) {
            auto rel = try_narrow(f.lexically_relative(root));
            // A name the code page cannot spell can never match a glob, and is
            // recorded as path_matches_glob records it.
            if (!rel) note_unnarrowable_path(f);
            listing->files.push_back({f, std::move(rel)});
        });
    if (!complete) listing->trusted = false;
    return listing;
}

bool listing_current(const TreeListing& listing) {
    if (!listing.trusted) return false;
    std::error_code ec;
    for (auto const& [dir, time] : listing.dirs) {
        const auto now = std::filesystem::last_write_time(dir, ec);
        if (ec || now != time) return false;
    }
    return true;
}

std::shared_ptr<const TreeListing> tree_listing(const std::filesystem::path& root,
                                                const std::filesystem::path& start,
                                                const Way& way) {
    static std::mutex m;
    static std::map<std::tuple<std::filesystem::path, std::filesystem::path, std::string>,
                    std::shared_ptr<const TreeListing>> kept;
    std::lock_guard lock(m);
    auto& at = kept[{root, start, way.key()}];
    if (!at || !listing_current(*at)) at = walk_tree(root, start, way);
    return at;
}

// mcpp#225: the walk for a SINGLE plain glob (no `{` — expand_glob below
// desugars brace alternation via expand_braces and calls this once per
// branch, unioning the results), over the kept listing of its start.
std::vector<std::filesystem::path> expand_glob_one(const std::filesystem::path& root,
                                                    std::string_view glob)
{
    namespace fs = std::filesystem;
    std::vector<fs::path> out;
    if (!fs::exists(root)) return out;

    // mcpp#225: bound the walk's start point to the glob's literal
    // directory prefix instead of always walking the whole root. A prefix
    // that doesn't exist means the glob can never match anything — return
    // empty WITHOUT walking (not a full-tree fallback).
    fs::path prefix = glob_literal_prefix(glob);
    fs::path start  = prefix.empty() ? root : root / prefix;
    std::error_code startEc;
    if (!fs::exists(start, startEc)) return out;

    // Every match ends with the text after the glob's last wildcard, which the
    // matcher reads literally: a cheap test that turns most entries away. A
    // `**/` also matches no directory at all (`**/main.cpp` matches a root
    // `main.cpp`), so the `/` after a `**` is not part of the tail.
    const auto last = glob.find_last_of("*?");
    std::string_view tail = last == std::string_view::npos ? glob : glob.substr(last + 1);
    if (glob.substr(0, glob.size() - tail.size()).ends_with("**") && tail.starts_with('/'))
        tail.remove_prefix(1);
    auto listing = tree_listing(root, start, Way(glob));
    for (auto const& f : listing->files) {
        if (!f.relative) continue;
        if (!tail.empty() && !f.relative->ends_with(tail)) continue;
        if (relative_path_matches_glob(*f.relative, glob)) out.push_back(f.path);
    }
    std::sort(out.begin(), out.end());
    // Dedup files reachable through more than one directory link (first
    // lexical occurrence wins).
    std::set<mcpp::libs::path_identity::Object> seenFiles;
    out.erase(std::remove_if(out.begin(), out.end(), [&](const fs::path& p) {
        const auto o = mcpp::libs::path_identity::object(p);
        return o && !seenFiles.insert(*o).second;
    }), out.end());
    return out;
}

} // namespace

std::vector<std::filesystem::path> expand_glob(const std::filesystem::path& root,
                                               std::string_view glob)
{
    // mcpp#228: desugar `{a,b}` alternation FIRST, then run the existing
    // bounded walk per branch and union+dedup — each post-desugar branch has
    // no `{`, so glob_literal_prefix's prefix narrowing still applies (and
    // gets a LONGER, more specific prefix per branch than the pre-desugar
    // glob would have yielded).
    auto branches = expand_braces(glob);
    if (branches.size() == 1) return expand_glob_one(root, branches.front());

    namespace fs = std::filesystem;
    std::set<fs::path> seen;
    std::vector<fs::path> out;
    for (auto const& b : branches) {
        for (auto& p : expand_glob_one(root, b)) {
            if (seen.insert(p).second) out.push_back(std::move(p));
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::filesystem::path> expand_dir_glob(const std::filesystem::path& root,
                                                   std::string_view glob)
{
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    if (!std::filesystem::exists(root, ec)) return out;

    // Fast path: glob with no wildcards → literal path under root. Brace
    // alternation `{a,b}` is intentionally NOT desugared here (unlike
    // expand_glob) — include_dirs entries are meant to name one literal
    // directory each; a caller wanting alternatives lists multiple entries.
    if (!has_wildcard(glob)) {
        // Native spelling (see native_path_from_generic — a raw `a/b` would
        // come back mixed from .string() on MSVC).
        auto p = root / native_path_from_generic(glob);
        if (std::filesystem::is_directory(p, ec)) out.push_back(p);
        return out;
    }

    // mcpp#225: bound the walk's start point the same way expand_glob does
    // (see the comment there) — a prefix that doesn't exist means the glob
    // can never match, so return empty without walking.
    std::filesystem::path prefix = glob_literal_prefix(glob);
    std::filesystem::path start  = prefix.empty() ? root : root / prefix;
    std::error_code startEc;
    if (!std::filesystem::exists(start, startEc)) return out;

    // Every directory under start, matched against the glob, by the walk the
    // file globs take.
    const Way way(glob);
    walk_glob_tree(root, start,
        [&](const std::filesystem::path& d) {
            if (path_matches_glob(d, root, glob)) out.push_back(d);
            return way.through(d, root);
        },
        [](const std::filesystem::path&) {});
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

namespace {

// has_root_path: leave absolute AND root-relative ("/x" on Windows)
// spellings alone — only genuinely root-less paths are project-relative.
// Both branches normalize to NATIVE separators: a `-Ithird_party/inc` cxxflag
// would otherwise come back as `C:\proj\third_party/inc` on MSVC (path keeps
// the input `/` verbatim) and reach the CDB's arguments via packageCxxflags.
std::string rewrite_rel_copy(const std::string& p, const std::filesystem::path& root) {
    std::filesystem::path fp(p);
    if (fp.has_root_path()) {
        // Nothing to re-spell → hand back the ORIGINAL bytes rather than
        // round-tripping them through path's narrow conversion, which throws
        // std::system_error for names the ANSI codepage cannot express
        // (mcpp#230 — see path_matches_glob). A rooted path with no '/' is
        // already native on both platform families.
        if (p.find('/') == std::string::npos) return p;
        fp.make_preferred();
        return fp.string();
    }
    auto joined = root / fp;
    joined.make_preferred();
    return joined.string();
}

void rewrite_rel(std::string& p, const std::filesystem::path& root) {
    p = rewrite_rel_copy(p, root);
}

}  // namespace

void normalize_include_flags(const std::filesystem::path& root,
                             std::vector<std::string>& flags)
{
    // #226: the whole include/lib-search-path family, not just -I. Each
    // prefix is checked in both spellings:
    //   joined:    "-iquotehdr"        (element starts_with prefix, has a tail)
    //   separated: "-isystem", "hdr"   (element == bare prefix, rewrite next)
    static constexpr std::string_view kIncPrefixes[] =
        {"-I", "-iquote", "-isystem", "-idirafter", "-iprefix", "-L"};

    // Words are rewritten per element, and an element none of whose words
    // changed keeps its spelling. A separated prefix whose path is the first
    // word of the next element is rewritten there.
    bool pendingPath = false;
    for (auto& element : flags) {
        auto words = mcpp::manifest::flag_words(element);
        bool changed = false;
        for (std::size_t i = 0; i < words.size(); ++i) {
            if (pendingPath) {
                auto abs = rewrite_rel_copy(words[i], root);
                changed = changed || abs != words[i];
                words[i] = std::move(abs);
                pendingPath = false;
                continue;
            }
            for (auto pre : kIncPrefixes) {
                if (words[i] == pre) {                                  // separated
                    pendingPath = true;
                    break;
                }
                if (words[i].size() > pre.size() && words[i].starts_with(pre)) {  // joined
                    std::string tail = words[i].substr(pre.size());
                    std::string abs  = rewrite_rel_copy(tail, root);
                    if (abs != tail) { words[i] = std::string(pre) + abs; changed = true; }
                    break;
                }
            }
        }
        if (!changed) continue;
        element.clear();
        for (auto const& w : words) {
            if (!element.empty()) element += ' ';
            element += mcpp::manifest::flag_element(w);
        }
    }
}

std::expected<SourceUnit, ScanError> scan_file(const std::filesystem::path& file,
                                               const std::string&           packageName,
                                               const mcpp::ExtensionTable&  extTable)
{
    std::ifstream is(file);
    if (!is) return std::unexpected(ScanError{file, 0, "cannot open"});

    SourceUnit u;
    // The module this TU belongs to (base name, no `:partition`). Set by the
    // `module`/`export module` declaration and used to resolve `import :part;`.
    std::string owningModule;
    // The names imported above the private module fragment under no condition, and
    // whether the reading is past `module :private;`.
    std::set<std::string, std::less<>> imported;
    bool inFragment = false;
    u.path         = file;
    u.packageName = packageName;
    // The ONE place a source's role is decided. Everything downstream reads
    // `u.kind`; nothing re-derives it from the extension.
    u.kind         = mcpp::classify(file, extTable);

    // A file `sources` matched but the classifier cannot place.
    //
    // This used to be accepted, and what it produced was a compile edge whose
    // object NOTHING LINKS. Measured with an `.ixx` that no
    // `[build] module_extensions` declared:
    //
    //   build obj/mathkit.ixx.o | gcm.cache/mathkit.gcm : cxx_object …
    //     bmi_out = gcm.cache/mathkit.gcm          ← the BMI was produced
    //   build bin/app : cxx_link obj/main.o        ← the object is not here
    //
    //   ld: undefined reference to `mk::answer@mathkit()'
    //
    // Two answers to "is this a module interface" and only one of them read:
    // the SCANNER sees `export module mathkit;` and records `provides`, which
    // is why the edge got a `bmi_out`; the CLASSIFIER says `Other`, and the
    // link set is built from the classifier. So the author is told about a
    // symbol, when what happened is a missing line of configuration.
    //
    // Refused here rather than repaired downstream: the extension set is the
    // project's to declare, and mcpp guessing which unknown extension "must
    // have meant" a module interface would be a second answer to the same
    // question — the very thing that produced this defect.
    if (u.kind == mcpp::SourceKind::Other) {
        // Narrow through try_narrow even here. Everything that reaches
        // scan_file today came through a glob filter, so the conversion cannot
        // actually fail — but a DIAGNOSTIC that throws the exception it is
        // describing is the single most likely way this class of bug comes
        // back, and it costs one `value_or` to make that impossible.
        auto nameNarrow = try_narrow(file.filename()).value_or(
            "(a name this code page cannot spell)");
        auto extNarrow  = try_narrow(file.extension()).value_or("");
        return std::unexpected(ScanError{ file, 0, std::format(
            "'{}' is listed in [build] sources, and mcpp has no role for the "
            "extension '{}'.\n"
            "  Its object would be compiled and then linked by nothing, so this "
            "is refused rather\n"
            "  than built. If it is a module interface, declare the extension:\n"
            "      [build]\n"
            "      module_extensions = [\"{}\"]\n"
            "  Otherwise remove it from `sources` — headers belong in "
            "`include_dirs`, and\n"
            "  Windows resource scripts in `[resources]`.",
            nameNarrow,
            extNarrow.empty() ? "(none)" : extNarrow,
            extNarrow.empty() ? ".ixx"   : extNarrow) });
    }

    // C-like files are not C++ modules: they cannot legally contain `module` / `import`
    // declarations, and we route them to the C-language compile rule (no
    // P1689 scan, no BMI lookups). Skip the line-by-line module scan to
    // avoid any chance of a benign identifier (`import_foo`, `module_t`, ...)
    // being misparsed. Objective-C .m files use the same C-like path, and so
    // does assembly (.S/.s via the C driver, .asm via NASM).
    if (mcpp::is_scan_exempt(u.kind)) {
        return u;
    }

    if (auto bom = consume_byte_order_mark(is))
        return std::unexpected(ScanError{file, 1, *bom});

    int          if_depth        = 0;     // #if/#ifdef nesting
    std::size_t  lineno          = 0;
    // Comment bodies and the contents of literals are not code: see
    // code_text_of. The lines below are lines of the source.
    const std::string code = code_text_of(is);
    for (auto const lineRange : std::views::split(std::string_view(code), '\n')) {
        ++lineno;
        std::string_view sv = trim(std::string_view(lineRange));
        if (sv.empty()) continue;

        // Track preprocessor depth (we only need to know if we're inside #if).
        if (sv.size() > 0 && sv[0] == '#') {
            std::string_view rest = trim(sv.substr(1));
            if (rest.starts_with("if") || rest.starts_with("ifdef") || rest.starts_with("ifndef")) {
                ++if_depth;
            } else if (rest.starts_with("endif")) {
                if (if_depth > 0) --if_depth;
            }
            continue;
        }

        // Strip leading `export ` so we can handle uniformly:
        //   `export module foo;`
        //   `module foo;`
        //   `export import :part;`   ← new: re-exported partitions / modules
        //   `import foo;`
        std::string_view r = sv;
        bool is_export = false;
        if (r.starts_with("export") &&
            (r.size() == 6 || r[6] == ' ' || r[6] == '\t')) {
            is_export = true;
            r = trim(r.substr(6));
        }

        // module name [: partition] ;
        if (r.starts_with("module") &&
            (r.size() == 6 || r[6] == ' ' || r[6] == '\t' || r[6] == ';' || r[6] == ':')) {
            r = trim(r.substr(6));
            if (r.empty() || r == ";") {
                continue;  // global module fragment marker (`module;`)
            }
            // `module` IS A NAME WHERE NO NAME, `;` OR `:` FOLLOWS IT
            // ([cpp.module]): `module = x;`, `module * p;` and `module::f();`
            // are statements of a file that calls something of its own by the
            // word (mcpp#1131). A byte past ASCII is of an identifier, which
            // the reading below refuses by name.
            const auto next = static_cast<unsigned char>(r.front());
            const bool names = std::isalpha(next) || next == '_' || next >= 0x80;
            const bool parts = next == ':' && !r.starts_with("::");
            if (!is_export && !names && !parts && next != ';') continue;
            // A declaration inside a condition is the unit's only under the
            // compile that takes the branch: the compiler's scan says which
            // (mcpp#1026).
            if (if_depth > 0) {
                u.importsFromCompiler = true;
                continue;
            }
            // `module : private;` — the private module fragment
            // ([module.private.frag]), and a THIRD production, not a spelling
            // of the two below.
            //
            //   module M;          implementation unit      -> requires M
            //   module M:part;     implementation partition -> provides M:part
            //   module : private;  private module fragment  -> neither
            //
            // It was read as the second, because `is_module_name_char` admits
            // `:` (so that `M:part` scans as one token) and the partition test
            // is `name.find(':') != npos`. The colon in this production comes
            // FIRST and belongs to no name, so the test collapsed a distinct
            // production into the partition case and reported
            // `file already provides module 'M'; cannot also provide ':'` — a
            // sentence that is false about the source it names.
            //
            // A regression, and a measured one: `df7a443d` (#433, first
            // released in v2026.8.18.1) added the partition test, and before it
            // the `!u.provides` guard on the arm below happened to let this
            // line fall through. On clang, which implements the feature, the
            // same file built and ran under 2026.8.17.1 and was refused at scan
            // time by 2026.9.8.1.
            //
            // A module-declaration requires a module-name, so `module :` has
            // exactly one legal continuation; anything else is malformed and is
            // left to the compiler, which owns that judgement. GCC 16.1 reports
            // `sorry, unimplemented: private module fragment` and mcpp adds
            // nothing to that — a second answer to a question the compiler has
            // already answered is what this scanner exists to avoid.
            if (r.starts_with(":")) {
                const auto rest = trim(r.substr(1));
                if (rest.starts_with("private") &&
                    (rest.size() == 7 || !is_module_name_char(rest[7]))) {
                    inFragment = true;
                    continue;
                }
            }
            std::string name;
            std::size_t i = 0;
            while (i < r.size() && is_module_name_char(r[i])) {
                name.push_back(r[i]);
                ++i;
            }
            // Both arms below record an IDENTITY. Neither may record one that
            // no source could have declared: a recorded non-name propagates
            // into the build graph as a BMI path and is reported by nothing.
            if (!is_well_formed_module_name(name)) {
                // QUOTE WHAT WAS READ, NOT WHAT WAS RECORDED. The tokeniser
                // stops at the first character it does not accept, so a
                // declaration it cannot read at all yields an EMPTY name — and
                // `'' is not a module name` names nothing the author can find.
                // The measured case is a non-ASCII name: `is_module_name_char`
                // tests bytes with std::isalnum, which is false for every byte
                // of a UTF-8 sequence, so `export module <non-ascii>;` produced
                // the empty string. (GCC 16.1 refuses that declaration too,
                // with `unrecognized 'MODULE-EXPORT ...'`, so this is a clearer
                // sentence for the same refusal rather than a new restriction.)
                const auto decl = trim(r.substr(0, r.find(';')));
                return std::unexpected(ScanError{file, lineno,
                    std::format("'{}' is not a module name. A module "
                                "declaration is `module <name>;`, "
                                "`module <name>:<partition>;` or "
                                "`module : private;`, and a name is a "
                                "dot-separated sequence of ASCII identifiers.",
                                name.empty() ? std::string(decl) : name)});
            }
            if (is_export) {
                if (u.provides) {
                    return std::unexpected(ScanError{file, lineno,
                        std::format("file already exports module '{}'; cannot export '{}'",
                                    u.provides->logicalName, name)});
                }
                u.provides          = ModuleId{name};
                u.providesInterface = true;   // read from the keyword, not assumed
                u.declaration       = name.find(':') != std::string::npos
                    ? ModuleDeclaration::InterfacePartition
                    : ModuleDeclaration::Interface;
            } else {
                // A non-exporting `module …;` is TWO different declarations
                // wearing one spelling, and they were treated as one:
                //
                //   module M;        a module IMPLEMENTATION UNIT. Belongs to
                //                    M, provides nothing importable, needs M's
                //                    interface.
                //   module M:part;   an IMPLEMENTATION PARTITION. It IS
                //                    importable — as `M:part`, by the other
                //                    units of M — and it produces a BMI and an
                //                    object exactly like an interface partition.
                //
                // Recording the second as `requires M:part` made every such
                // file require its own name and provide nothing. So the graph
                // held no edge from the unit that imports the partition to the
                // unit that defines it, and the build order was unconstrained.
                // Where the compiler's own scan recovers it (GCC, macOS clang)
                // the build worked anyway; on Windows clang it failed with
                // `failed to read compiled module` — an ordering bug wearing a
                // scanner mistake's clothes, and invisible because the scanner
                // ALSO warned "imported but not provided in this build" on
                // every platform, which read like a note rather than a cause.
                if (name.find(':') != std::string::npos) {
                    if (u.provides) {
                        return std::unexpected(ScanError{file, lineno,
                            std::format("file already provides module '{}'; "
                                        "cannot also provide '{}'",
                                        u.provides->logicalName, name)});
                    }
                    u.provides = ModuleId{name};
                    u.providesInterface = false;
                    u.declaration = ModuleDeclaration::ImplementationPartition;
                } else if (!u.provides) {
                    u.requires_.push_back(ModuleId{name});
                    u.declaration = ModuleDeclaration::Implementation;
                }
            }
            // The module this TU belongs to, for resolving `import :part;`
            // below. Tracked separately from `u.provides` because an
            // implementation unit (`module M;`) provides nothing and still has
            // to be able to name its own partitions — before this, `import
            // :secret;` inside one stayed the literal `:secret`, which no unit
            // provides, which is the other half of the same warning.
            owningModule = name.substr(0, name.find(':'));
            continue;
        }

        // import [name | "h" | <h>] ;
        if (r.starts_with("import") &&
            (r.size() == 6 || r[6] == ' ' || r[6] == '\t' ||
             r[6] == '<' || r[6] == '"' || r[6] == ':'))
        {
            r = trim(r.substr(6));
            if (r.empty()) continue;
            // A HEADER UNIT is refused wherever it stands, a condition or not:
            // mcpp builds no header unit (SPEC-008).
            if (r[0] == '<' || r[0] == '"') {
                return std::unexpected(ScanError{file, lineno,
                    "header units (import \"h\" / import <h>) are forbidden in M1"});
            }
            std::string name;
            std::size_t i = 0;
            while (i < r.size() && is_module_name_char(r[i])) {
                name.push_back(r[i]);
                ++i;
            }
            if (name.empty()) continue;
            // Partition import within the same module: prepend the *base*
            // module name. If the current TU itself owns a partition (e.g.
            // its `export module foo:http;`), `u.provides->logicalName`
            // already includes that suffix — concatenating naively would
            // produce `foo:http:tls` instead of the intended `foo:tls`.
            // Strip our own `:partition` first.
            if (name.starts_with(":") && !owningModule.empty()) {
                name = owningModule + name;
            }
            // What the private module fragment names, whichever branch a condition
            // around it takes, is the fragment's alone unless it is imported above
            // it without one: a branch above that is not taken imports nothing.
            if (inFragment && !imported.contains(name)) u.fragmentImports.push_back(ModuleId{name});
            if (!inFragment && if_depth == 0) imported.insert(name);
            // AN IMPORT INSIDE A PREPROCESSOR CONDITION (mcpp#1026) is the
            // unit's under the compile that takes the branch, and which branch
            // that is depends on the toolchain's predefined macros, the target,
            // the defines and the headers the unit includes. The compiler's
            // dependency scan answers it with the unit's compile; this reader
            // would be a third, partial preprocessor. The unit is marked, and
            // its imports are the scan's.
            if (if_depth > 0) {
                u.importsFromCompiler = true;
                continue;
            }
            u.requires_.push_back(ModuleId{name});
            // `export import X;` re-exports X to whoever imports this unit
            // (SPEC-008: a package's public modules are its interface root and
            // what the root re-exports, transitively). #734 E6 W3 reads it.
            if (is_export) u.reexports.push_back(ModuleId{name});
            continue;
        }
    }

    return u;
}

SourceUnit scan_entry_file(const std::filesystem::path& file,
                           const std::string&           packageName,
                           const mcpp::ExtensionTable&  extTable)
{
    // A unit whose imports are the compiler's to answer (mcpp#1026) has only a
    // partial reading here, as a refused one has none: both keep their
    // line-leading imports, and their form is not decided.
    if (auto scanned = scan_file(file, packageName, extTable); scanned && !scanned->importsFromCompiler)
        return std::move(*scanned);

    SourceUnit u;
    u.path        = file;
    u.packageName = packageName;
    u.kind        = mcpp::classify(file, extTable);
    u.declaration = ModuleDeclaration::Unknown;
    std::ifstream is(file);
    const std::string code = code_text_of(is);
    for (auto const lineRange : std::views::split(std::string_view(code), '\n')) {
        std::string_view r = trim(std::string_view(lineRange));
        if (r.starts_with("export ") || r.starts_with("export\t")) r = trim(r.substr(6));
        if (!r.starts_with("import ") && !r.starts_with("import\t")) continue;
        r = trim(r.substr(6));
        std::string name;
        for (std::size_t i = 0; i < r.size() && is_module_name_char(r[i]); ++i)
            name.push_back(r[i]);
        if (!name.empty() && name.front() != ':') u.requires_.push_back(ModuleId{name});
    }
    return u;
}

namespace {

std::vector<std::filesystem::path>
local_include_dirs_for(const std::filesystem::path& root,
                       const mcpp::manifest::Manifest& manifest)
{
    std::vector<std::filesystem::path> dirs;
    for (auto const& inc : manifest.buildConfig.includeDirs) {
        if (inc.is_absolute()) {
            // A TOML value like `C:/SDL2/include` keeps its `/` on MSVC —
            // normalize so the CDB's -I comes out native (mixed separators
            // break CLion). Direct make_preferred, no generic_string round
            // trip: the narrow conversion can throw for names the ANSI
            // codepage cannot spell (mcpp#230).
            auto n = inc;
            n.make_preferred();
            dirs.push_back(std::move(n));
            continue;
        }
        for (auto& d : expand_dir_glob(root, inc.generic_string())) {
            dirs.push_back(std::move(d));
        }
    }
    return dirs;
}

// #249: same expansion for `include_dirs_after` entries (the -idirafter
// channel). Shares the `*` extracted-tarball-root glob convention.
std::vector<std::filesystem::path>
local_include_dirs_after_for(const std::filesystem::path& root,
                             const mcpp::manifest::Manifest& manifest)
{
    std::vector<std::filesystem::path> dirs;
    for (auto const& inc : manifest.buildConfig.includeDirsAfter) {
        if (inc.is_absolute()) {
            auto n = inc;
            n.make_preferred();
            dirs.push_back(std::move(n));
            continue;
        }
        for (auto& d : expand_dir_glob(root, inc.generic_string())) {
            dirs.push_back(std::move(d));
        }
    }
    return dirs;
}

} // namespace

// The files a package's `sources` select (`select_sources`), every one of
// which becomes a unit.
std::set<std::filesystem::path> select_sources(const std::filesystem::path& root,
                                               const std::vector<std::string>& globs,
                                               bool literals) {
    std::set<std::filesystem::path> selected, excluded;
    for (auto const& g : globs) {
        if (g.empty()) continue;
        if (g[0] == '!') {
            for (auto& p : expand_glob(root, std::string_view(g).substr(1))) excluded.insert(p);
            continue;
        }
        // Literal absolute entry — e.g. a dependency build.mcpp's OUT_DIR
        // generated source, which lives OUTSIDE the (possibly read-only)
        // package root. No glob expansion; taken as-is when it exists.
        // Native spelling: a raw `C:/abs/x.cppm` would stay mixed on MSVC
        // (see native_path_from_generic) and leak into the CDB.
        auto gp = native_path_from_generic(g);
        if (gp.is_absolute()) {
            std::error_code aec;
            if (literals && std::filesystem::is_regular_file(gp, aec)) selected.insert(gp);
            continue;
        }
        for (auto& p : expand_glob(root, g)) selected.insert(p);
    }
    for (auto& p : excluded) selected.erase(p);
    return selected;
}

std::set<std::filesystem::path>
package_source_files(const std::filesystem::path& root,
                     const mcpp::manifest::Manifest& manifest)
{
    auto all_files = select_sources(root, manifest.modules.sources);
    // A unit an action generates is a source whether or not the action has
    // run yet (D6): it is scanned from its declaration, not read.
    for (auto const& [path, _] : manifest.modules.declaredUnits)
        all_files.insert(native_path_from_generic(path));
    return all_files;
}

// A SOURCE NAMED BY ITS PATH THAT IS NOT THERE (#938). An entry of a
// `sources` list without a pattern character names one file; when that file
// does not exist the entry selected nothing and the build went on, to fail at
// an importer ("failed to read compiled module", a module "imported but not
// provided") that names no manifest -- measured where an ignore rule left the
// file out of a fresh checkout. Each such entry of the lists this build reads
// is stated against the table that states it. A pattern that matches nothing
// is not: a selection may be empty on a target. A file an action of the build
// writes or a build program declares is the build's, not yet on disk, and an
// absolute entry is a build program's (`select_sources`).
std::vector<ScanError> unnamed_sources(const std::filesystem::path& root,
                                       const mcpp::manifest::Manifest& manifest) {
    namespace fs = std::filesystem;
    std::set<std::string> built;
    auto key = [&](std::string_view p) {
        auto n = native_path_from_generic(p);
        return (n.is_absolute() ? n : root / n).lexically_normal().generic_string();
    };
    for (auto const& [path, _] : manifest.modules.declaredUnits) built.insert(key(path));
    for (auto const& a : manifest.buildConfig.actions)
        for (auto const& o : a.outputs) built.insert(key(o));
    // The table an entry is stated in: the manifest's own `[build]` before the
    // tables of the target were applied, then those tables, then a feature's.
    auto const& stated = manifest.beforeConditionalMerge ? manifest.beforeConditionalMerge->buildConfig.sources
                                                         : manifest.buildConfig.sources;
    auto table = [&](const std::string& entry) -> std::string {
        if (std::ranges::find(stated, entry) != stated.end()) return "[build] sources";
        for (auto const& cc : manifest.conditionalConfigs)
            if (std::ranges::find(cc.inputs.sources, entry) != cc.inputs.sources.end())
                return std::format("[target.'{}'.build] sources", cc.predicate);
        for (auto const& [feature, globs] : manifest.buildConfig.featureSources)
            if (std::ranges::find(globs, entry) != globs.end())
                return std::format("[features.{}] sources", feature);
        return "sources";
    };
    std::vector<ScanError> out;
    std::set<std::string> seen;
    for (auto const& entry : manifest.modules.sources) {
        if (entry.empty() || entry.front() == '!' || entry.find_first_of("*?[{") != std::string::npos) continue;
        if (!seen.insert(entry).second) continue;
        if (native_path_from_generic(entry).is_absolute()) continue;
        const auto at = key(entry);
        if (built.contains(at)) continue;
        std::error_code ec;
        if (fs::exists(fs::path(at), ec)) continue;
        out.push_back(ScanError{root / "mcpp.toml", 0, std::format(
            "{}: \"{}\" names no file: a path without a pattern names one file, and {} does not exist "
            "(a file a fresh checkout leaves out, an ignore rule, or a typo)", table(entry), entry, at)});
    }
    return out;
}

namespace {

// The role of a unit a build program named as a prebuilt library's: by its
// path, whatever its extension. One that declares no module gives its
// importers nothing, and the file is not the one the program meant.
void take_prebuilt_role(SourceUnit& u, const mcpp::manifest::Manifest& manifest, ScanResult& result) {
    auto const& named = manifest.buildConfig.prebuiltInterfaces;
    if (named.empty() || !std::ranges::contains(named, u.path)) return;
    u.kind = mcpp::SourceKind::PrebuiltInterface;
    if (!u.provides && !u.importsFromCompiler)
        result.errors.push_back(ScanError{u.path, 0,
            "a build program names it as the interface of a prebuilt library, and it declares no module"});
}

// Phase 1: scan a single package, append units to result.graph.units;
// errors go straight into result.errors. producerOf/edges are NOT built
// here — the caller does that after all packages are scanned.
void scan_one_into(ScanResult& result,
                   const std::filesystem::path& root,
                   const mcpp::manifest::Manifest& manifest,
                   const std::vector<std::filesystem::path>& localIncludeDirs,
                   const std::vector<std::filesystem::path>& localIncludeDirsAfter,
                   const std::vector<std::string>& packageCflags,
                   const std::vector<std::string>& packageCxxflags,
                   const std::vector<std::string>& packageAsmflags = {})
{
    // This package's own extension table. Built once per package, not per
    // file, and taken from THIS manifest — a dependency is classified by its
    // own `[build] module_extensions`, never by the consumer's.
    const auto extTable =
        mcpp::extension_table_for(manifest.buildConfig.moduleExtensions,
                                  manifest.buildConfig.deviceExtensions);

    const std::set<std::filesystem::path> all_files =
        package_source_files(root, manifest);
    mcpp::libs::path_identity::Relatives places;

    // 0.0.6+: use qualified name (namespace.name) so the validator's
    // "module must be prefixed by package name" check works when the
    // manifest uses an explicit namespace field with a short name.
    const std::string qualifiedName =
        manifest.package.namespace_.empty()
            ? manifest.package.name
            : manifest.package.namespace_ + "." + manifest.package.name;
    // scan_overrides: author-asserted units bypass the text scan entirely.
    // Every override glob must match a file: one that matches nothing on disk
    // is a typo or a stale declaration, not a no-op. One whose files exist and
    // take no part in this build -- a feature that is off, a `!` rule of a
    // `[target.<selector>.build]` -- describes them for the builds that do
    // compile them (mcpp#902).
    std::map<std::string, int> overrideHits;
    for (auto const& [glob, ov] : manifest.modules.scanOverrides)
        overrideHits[glob] = 0;

    // [build].flags per-glob entries (G4): append each matching entry's
    // flags to the unit IN DECLARATION ORDER (later entries land later on
    // the command line — "last flag wins" precedence). `defines` desugar to
    // -D on every unit kind. Zero-hit globs warn after the walk (a typo'd
    // glob silently doing nothing is the classic trap) — warn, not error:
    // a cfg-gated source set can legitimately leave a glob empty on some
    // targets.
    std::vector<int> globFlagHits(manifest.buildConfig.globFlags.size(), 0);
    // mcpp#228: pre-desugar each flag-entry's glob once (not per-file) —
    // apply_glob_flags below matches via path_matches_glob directly (it
    // isn't a filesystem walk like expand_glob, so there's no walk to bound
    // a start point for), so a brace glob here needs its OR-of-branches
    // matched explicitly rather than picking up desugaring for free.
    std::vector<std::vector<std::string>> globFlagBranches;
    globFlagBranches.reserve(manifest.buildConfig.globFlags.size());
    for (auto const& gf : manifest.buildConfig.globFlags)
        globFlagBranches.push_back(expand_braces(gf.glob));
    auto apply_glob_flags = [&](SourceUnit& u) {
        for (std::size_t i = 0; i < manifest.buildConfig.globFlags.size(); ++i) {
            auto const& gf = manifest.buildConfig.globFlags[i];
            // An entry of the engine's or a build program's names one file.
            bool matched = gf.embedded && std::filesystem::path(gf.glob) == u.path;
            for (auto const& branch : globFlagBranches[i]) {
                if (matched) break;
                matched = path_matches_glob(u.path, root, branch);
            }
            if (!matched) continue;
            ++globFlagHits[i];
            // defines reach asm units too — via the -D subset the backend
            // filters out of packageCflags (no third copy needed here).
            for (auto const& d : gf.defines) {
                const auto element = mcpp::manifest::flag_element("-D" + d);
                u.packageCflags.push_back(element);
                u.packageCxxflags.push_back(element);
            }
            for (auto const& f : gf.cflags)   u.packageCflags.push_back(f);
            for (auto const& f : gf.cxxflags) u.packageCxxflags.push_back(f);
            for (auto const& f : gf.asmflags) u.packageAsmflags.push_back(f);
        }
    };

    for (auto const& f : all_files) {
        const mcpp::manifest::ScanOverride* ov = nullptr;
        // An action's generated unit: what the action declares, never the
        // file, which the action alone writes (D6). Without a declared
        // `provides` it asserts nothing, and the build's own scan finds what
        // it imports.
        bool declaredByAction = false;
        for (auto const& [path, o] : manifest.modules.declaredUnits) {
            if (native_path_from_generic(path) == f) { ov = &o; declaredByAction = true; break; }
        }
        if (!ov)
        for (auto const& [glob, o] : manifest.modules.scanOverrides) {
            if (path_matches_glob(f, root, glob)) {
                ov = &o;
                ++overrideHits[glob];
                break;
            }
        }
        if (ov) {
            SourceUnit u;
            u.path           = f;
            // mcpp#233: relative to the PACKAGE root (`root`), not the
            // primary project root — a path dependency scans with its own
            // root here.
            u.relPath        = places.relative(f, root);
            u.packageName    = qualifiedName;
            // What is asserted is audited against the build's own scan; an
            // action unit that declares no module asserts nothing.
            u.scanOverridden = !declaredByAction || !ov->provides.empty();
            // The override names modules; it does not carry the declaration.
            // An action that declares a module's primary name declares its
            // interface: only `export module M;` provides `M`. A partition's
            // name (`M:P`) is provided by an interface or an implementation
            // partition alike, and stays unknown (mcpp#1004).
            u.declaration    = declaredByAction && ov->provides.empty() ? ModuleDeclaration::None
                             : declaredByAction && ov->provides.front().find(':') == std::string::npos
                                 ? ModuleDeclaration::Interface
                                 : ModuleDeclaration::Unknown;
            if (declaredByAction && !ov->origin.empty()) u.origin = native_path_from_generic(ov->origin);
            // A declared unit still gets its role from the same classifier —
            // scan_overrides overrides what was SCANNED, not what the file is.
            u.kind           = mcpp::classify(f, extTable);
            if (!ov->provides.empty()) {
                u.provides          = ModuleId{ov->provides.front()};
                // `providesInterface` is deliberately left UNSET. The override
                // says which module the file provides; there is nowhere in it
                // to say whether the declaration carries `export`, and the two
                // spellings decide whether `mcpp pack` may publish the source.
                // It used to inherit a `true` default, which is the answer that
                // produces no warning — so an implementation partition declared
                // here was published in silence. Unknown is the truth, and
                // mcpp.pack.interface reports it as such.
                if (ov->provides.size() > 1) {
                    result.errors.push_back(ScanError{f, 0,
                        "scan_overrides: a unit may declare at most one "
                        "provided module"});
                    continue;
                }
            }
            for (auto const& name : ov->imports)
                u.requires_.push_back(ModuleId{name});
            u.localIncludeDirs = localIncludeDirs;
            u.localIncludeDirsAfter = localIncludeDirsAfter;
            u.packageCflags    = packageCflags;
            u.packageCxxflags  = packageCxxflags;
            // GAS ONLY. NASM has no `--target=` concept and does not
            // recognize clang-family flags at all — `packageAsmflags` here is
            // the engine's own broadcast (today: the realised [c-abi]
            // environment), and unlike a per-glob `flags = [{asmflags}]`
            // entry (applied below by apply_glob_flags, to both kinds, which
            // is safe because THAT list is author-written per glob) it is not
            // written with any one assembler in mind. A NASM unit still gets
            // its own per-glob asmflags untouched.
            if (u.kind == mcpp::SourceKind::GasAsm)
                u.packageAsmflags = packageAsmflags;
            apply_glob_flags(u);
            take_prebuilt_role(u, manifest, result);
            normalize_include_flags(root, u.packageCflags);
            normalize_include_flags(root, u.packageCxxflags);
            normalize_include_flags(root, u.packageAsmflags);
            result.graph.units.push_back(std::move(u));
            continue;
        }
        auto r = scan_file(f, qualifiedName, extTable);
        if (!r) {
            result.errors.push_back(r.error());
            continue;
        }
        // mcpp#233: relative to the PACKAGE root (`root`), matching the
        // scan_overrides branch above.
        r->relPath = places.relative(f, root);
        r->localIncludeDirs = localIncludeDirs;
        r->localIncludeDirsAfter = localIncludeDirsAfter;
        r->packageCflags = packageCflags;
        r->packageCxxflags = packageCxxflags;
        // See the identical GAS-only gate in the scan_overrides branch above.
        if (r->kind == mcpp::SourceKind::GasAsm)
            r->packageAsmflags = packageAsmflags;
        apply_glob_flags(*r);
        take_prebuilt_role(*r, manifest, result);
        normalize_include_flags(root, r->packageCflags);
        normalize_include_flags(root, r->packageCxxflags);
        normalize_include_flags(root, r->packageAsmflags);
        result.graph.units.push_back(std::move(*r));
    }

    for (auto const& [glob, hits] : overrideHits) {
        if (hits == 0 && std::ranges::none_of(expand_braces(glob), [&](auto const& branch) {
                return !expand_glob(root, branch).empty(); })) {
            result.errors.push_back(ScanError{root, 0, std::format(
                "scan_overrides glob '{}' matches no file of the package (a typo, or "
                "a stale declaration)", glob)});
        }
    }

    // A `module_extensions` entry that matches nothing is dead config, and it
    // is invisible otherwise: the build succeeds, the extension does nothing,
    // and the author has no way to tell a typo (".ixxx") from "this project
    // simply has none yet". A WARNING rather than an error — declaring an
    // extension before the first file that uses it is legitimate, and a
    // package whose `.ixx` sources are all behind an inactive feature would
    // otherwise fail to build.
    //
    // And not at all when this package HAS no sources to look at. A
    // `host-module = true` dependency has its source globs emptied on purpose —
    // that is how a build rule is kept out of the consumer's binary — so every
    // one of its declared extensions then looks dead. The author of an `.ixx`
    // rule package would see this warning in every consumer's build, about
    // their own correct manifest, with nothing to fix.
    const bool nothingToScan = all_files.empty();
    for (auto const& raw : manifest.buildConfig.moduleExtensions) {
        if (nothingToScan) break;
        auto ext = mcpp::normalize_extension(raw);
        if (ext.empty()) continue;
        bool seen = false;
        for (auto const& f : all_files)
            // Compare as paths — `ext` is ASCII, so it converts to the native
            // representation losslessly, and no walk-derived name is narrowed
            // (see mcpp::modgraph::try_narrow).
            if (f.extension() == ext) { seen = true; break; }
        if (!seen) {
            result.warnings.push_back(ScanError{root, 0, std::format(
                "[build] module_extensions declares '{}' but no source file "
                "under `sources` has that extension (dead entry, or a typo)",
                ext)});
        }
    }
    for (std::size_t i = 0; i < globFlagHits.size(); ++i) {
        if (manifest.buildConfig.globFlags[i].embedded) continue;
        if (globFlagHits[i] == 0) {
            // Zero scanned-source hits is not yet a dead glob: the entry may
            // target files that are real but not scanned sources — notably
            // tests/ TUs, which `mcpp test` flag-matches itself. Only a glob
            // that matches NOTHING on disk is a typo worth warning about.
            bool onDisk = false;
            for (auto const& branch : globFlagBranches[i]) {
                if (!expand_glob(root, branch).empty()) { onDisk = true; break; }
            }
            if (onDisk) continue;
            // #253: a feature-folded entry only exists when its feature is
            // active, so a zero hit here is a REAL dead glob either way —
            // name the owning feature so the author knows which table to fix.
            auto const& gf = manifest.buildConfig.globFlags[i];
            result.warnings.push_back(ScanError{root, 0,
                gf.featureOrigin.empty()
                    ? std::format(
                          "[build].flags glob '{}' matched no source file",
                          gf.glob)
                    : std::format(
                          "features.{}.flags glob '{}' matched no source file",
                          gf.featureOrigin, gf.glob)});
        }
    }
}

// Phase 2: the providers of each name, the check that a closure holds one of
// them, and the edges, over already-collected units (mcpp#732).
void resolve_graph(ScanResult& result) {
    auto& g = result.graph;
    for (std::size_t i = 0; i < g.units.size(); ++i)
        if (g.units[i].provides)
            g.providersOf[g.units[i].provides->logicalName].push_back(i);
    for (auto const& [name, units] : g.providersOf)
        if (units.size() == 1) g.producerOf.emplace(name, units.front());

    // TWO PROVIDERS OF ONE NAME MAY NOT MEET IN ONE CLOSURE. A program links
    // the closure of its root package, and a program that links two modules
    // of one name defines their entities twice (`value@common()`, and the
    // module's initializer). Two programs may each have one. Without closures
    // the name has to be unique in the whole graph, as before.
    //
    // Name both packages: the same file reached as two packages and two
    // packages that happen to pick one module name are different defects, and
    // only the package names tell them apart. The same file is decided by
    // identity, not spelling: `a/../x.ixx` and `b/../x.ixx` are one file.
    auto same_file = [](const std::filesystem::path& a, const std::filesystem::path& b) {
        std::error_code ec;
        return a.lexically_normal() == b.lexically_normal()
            || std::filesystem::equivalent(a, b, ec);
    };
    auto refuse = [&](std::string_view name, const SourceUnit& first, const SourceUnit& second,
                      std::string_view where) {
        result.errors.push_back(ScanError{
            second.path, 0,
            std::format("module '{}' is provided by package '{}' ({}) and by package '{}' ({}){}{}",
                        name, first.packageName, first.path.string(),
                        second.packageName, second.path.string(), where,
                        same_file(first.path, second.path)
                            ? "; one file is reached as two packages, and a package that "
                              "both depend on would provide it once"
                        : (!first.origin.empty() && same_file(first.origin, second.path))
                              || (!second.origin.empty() && same_file(second.origin, first.path))
                            ? "; one is the generated copy of the other (its action's origin), so the "
                              "authored file is compiled through its copy and is listed as a source as "
                              "well: remove it from the package's sources"
                            : "")});
    };
    std::set<std::string, std::less<>> withUnits;
    for (auto const& u : g.units) withUnits.insert(u.packageName);
    for (auto const& [name, units] : g.providersOf) {
        if (units.size() < 2) continue;
        if (g.closures.empty()) {
            refuse(name, g.units[units[0]], g.units[units[1]], "");
            continue;
        }
        for (auto const& [package, closure] : g.closures) {
            if (!withUnits.contains(package)) continue;
            std::vector<std::size_t> inClosure;
            for (auto u : units)
                if (closure.contains(g.units[u].packageName)) inClosure.push_back(u);
            if (inClosure.size() < 2) continue;
            refuse(name, g.units[inClosure[0]], g.units[inClosure[1]],
                   std::format(", and both are in the closure of package '{}': a program "
                               "that links both defines the module twice", package));
            break;   // one statement per name
        }
    }

    for (std::size_t i = 0; i < g.units.size(); ++i) {
        auto& u = g.units[i];
        for (auto const& req : u.requires_) {
            if (auto p = resolve_provider(g, u.packageName, req.logicalName)) {
                if (!u.fragmentApart || !std::ranges::contains(u.fragmentImports, req))
                    g.edges.emplace_back(i, *p);
                continue;
            }
            if (req.logicalName == "std" || req.logicalName == "std.compat") continue;
            auto it = g.providersOf.find(req.logicalName);
            if (it == g.providersOf.end()) {
                result.warnings.push_back(ScanError{
                    u.path, 0,
                    std::format("module '{}' imported but not provided in this build",
                                req.logicalName)});
                continue;
            }
            // Two or more providers, and none in the importer's closure (two in
            // it, or any two without closures, are refused above).
            if (g.closures.empty()) continue;
            std::size_t inClosure = 0;
            if (auto c = g.closures.find(u.packageName); c != g.closures.end())
                for (auto p : it->second)
                    if (c->second.contains(g.units[p].packageName)) ++inClosure;
            if (inClosure > 1) continue;
            result.errors.push_back(ScanError{
                u.path, 0,
                std::format("module '{}' is provided by {} packages, and none of them is "
                            "a dependency of package '{}'; declare the dependency on the "
                            "one it means", req.logicalName, it->second.size(),
                            u.packageName)});
        }
    }
}

} // namespace

void relink(ScanResult& result) {
    auto& g = result.graph;
    g.providersOf.clear();
    g.producerOf.clear();
    g.edges.clear();
    const auto errors = result.errors.size();
    const auto warnings = result.warnings.size();
    resolve_graph(result);
    result.errors.erase(result.errors.begin() + static_cast<std::ptrdiff_t>(errors), result.errors.end());
    result.warnings.erase(result.warnings.begin() + static_cast<std::ptrdiff_t>(warnings), result.warnings.end());
}

// The units the text scanner marked, given the compiler's declaration and
// imports (mcpp#1026). The text scanner's own reading of a marked unit is
// partial by construction, so a unit no answer covers is an error, not that
// reading.
void answer_from_compiler(ScanResult& result, const CompilerAnswer& answer) {
    for (auto& u : result.graph.units) {
        if (!u.importsFromCompiler) continue;
        if (!answer) {
            result.errors.push_back(ScanError{u.path, 0,
                "an import or a module declaration stands inside a preprocessor condition; the "
                "compiler's dependency scan reads it, and this reading of the sources runs none"});
            continue;
        }
        auto scanned = answer(u);
        if (!scanned) {
            result.errors.push_back(ScanError{u.path, 0, scanned.error()});
            continue;
        }
        take_answer(u, *scanned);
    }
}

void take_answer(SourceUnit& u, const SourceUnit& scanned) {
    u.provides          = scanned.provides;
    u.providesInterface = scanned.providesInterface;
    u.declaration       = scanned.declaration;
    // A partition import is named by its module in a record (`m:part`);
    // a re-export the text read stays one only where the scan imports it.
    u.requires_         = scanned.requires_;
    std::erase_if(u.reexports, [&](const ModuleId& r) {
        return std::ranges::none_of(u.requires_, [&](auto const& q) { return q.logicalName == r.logicalName; });
    });
    // What the compiler found in the private module fragment alone, where the
    // source was asked as the two units it is compiled as.
    if (!scanned.fragmentImports.empty()) u.fragmentImports = scanned.fragmentImports;
}

ScanResult scan_package(const std::filesystem::path& root,
                        const mcpp::manifest::Manifest& manifest)
{
    ScanResult result;
    auto localIncludeDirs = local_include_dirs_for(root, manifest);
    auto localIncludeDirsAfter = local_include_dirs_after_for(root, manifest);
    scan_one_into(result, root, manifest, localIncludeDirs, localIncludeDirsAfter,
                  manifest.buildConfig.cflags, manifest.buildConfig.cxxflags);
    answer_from_compiler(result, {});
    resolve_graph(result);
    return result;
}

UnitIncludeDirs unit_include_dirs(const PackageRoot& p) {
    UnitIncludeDirs out;
    const auto own = local_include_dirs_for(p.root, p.manifest);
    for (auto const& d : system_include_dirs(p.privateBuild))
        if (std::ranges::find(own, d) == own.end()) out.system.push_back(d);
    for (auto const& d : p.privateBuild.includeDirs)
        if (std::ranges::find(out.system, d) == out.system.end()) out.local.push_back(d);
    return out;
}

ScanResult scan_packages(const std::vector<PackageRoot>& packages,
                         const Closures& closures,
                         const CompilerAnswer& answer) {
    ScanResult result;
    result.graph.closures = closures;
    for (auto const& p : packages) {
        const auto attributed = p.usageResolved ? unit_include_dirs(p) : UnitIncludeDirs{};
        auto localIncludeDirs = p.usageResolved
            ? attributed.local
            : local_include_dirs_for(p.root, p.manifest);
        auto localIncludeDirsAfter = p.usageResolved
            ? p.privateBuild.includeDirsAfter
            : local_include_dirs_after_for(p.root, p.manifest);
        auto const& packageCflags = p.usageResolved
            ? p.privateBuild.cflags
            : p.manifest.buildConfig.cflags;
        auto const& packageCxxflags = p.usageResolved
            ? p.privateBuild.cxxflags
            : p.manifest.buildConfig.cxxflags;
        // No `!p.usageResolved` fallback here: unlike cflags/cxxflags there is
        // no `manifest.buildConfig.asmflags` to fall back to (see
        // `UsageRequirements::asmflags`'s own comment) — a package's whole-
        // package asm broadcast exists only once usage is resolved. A static
        // empty vector (rather than a ternary mixing an lvalue with a
        // temporary) keeps the resolved branch a reference, not a copy — the
        // same reason packageCflags/packageCxxflags above are two same-typed
        // lvalues rather than one lvalue and one temporary.
        static const std::vector<std::string> kNoAsmFlags;
        auto const& packageAsmflags = p.usageResolved
            ? p.privateBuild.asmflags
            : kNoAsmFlags;
        const auto first = result.graph.units.size();
        scan_one_into(result, p.root, p.manifest, localIncludeDirs,
                      localIncludeDirsAfter, packageCflags, packageCxxflags,
                      packageAsmflags);
        for (auto i = first; i < result.graph.units.size(); ++i)
            result.graph.units[i].localIncludeDirsSystem = attributed.system;
    }
    answer_from_compiler(result, answer);
    resolve_graph(result);
    return result;
}

ScanResult scan_packages_p1689(const std::vector<PackageRoot>&     packages,
                               const mcpp::toolchain::Toolchain&   tc,
                               const std::filesystem::path&        tmpDir,
                               std::span<const std::string>        stdWords,
                               const Closures&                     closures)
{
    ScanResult result;
    result.graph.closures = closures;
    for (auto const& p : packages) {
        // Same contract as scan_one_into: each package's own table.
        const auto extTable =
            mcpp::extension_table_for(p.manifest.buildConfig.moduleExtensions,
                                      p.manifest.buildConfig.deviceExtensions);
        // The same selection the regex scanner makes, exclusions and literal
        // absolute entries included, from the one function that makes it.
        const std::set<std::filesystem::path> all_files =
            package_source_files(p.root, p.manifest);
        const auto attributed = p.usageResolved ? unit_include_dirs(p) : UnitIncludeDirs{};
        const auto localIncludeDirs = p.usageResolved
            ? attributed.local
            : local_include_dirs_for(p.root, p.manifest);
        const auto localIncludeDirsAfter = p.usageResolved
            ? p.privateBuild.includeDirsAfter
            : local_include_dirs_after_for(p.root, p.manifest);
        const auto& systemIncludeDirs = attributed.system;
        // The scan searches what the compile searches; the attribute does
        // not change where a header is found.
        auto searched = localIncludeDirs;
        searched.insert(searched.end(), systemIncludeDirs.begin(), systemIncludeDirs.end());
        mcpp::libs::path_identity::Relatives places;
        for (auto const& f : all_files) {
            auto r = mcpp::modgraph::p1689::scan_file(
                f, p.manifest.package.name, tc, tmpDir,
                searched, stdWords, extTable);
            if (!r) {
                result.errors.push_back(ScanError{ f, 0, r.error() });
                continue;
            }
            // mcpp#233: same relPath contract as scan_one_into above.
            r->relPath = places.relative(f, p.root);
            r->localIncludeDirs = localIncludeDirs;
            r->localIncludeDirsAfter = localIncludeDirsAfter;
            r->localIncludeDirsSystem = systemIncludeDirs;
            r->packageCflags = p.usageResolved
                ? p.privateBuild.cflags
                : p.manifest.buildConfig.cflags;
            r->packageCxxflags = p.usageResolved
                ? p.privateBuild.cxxflags
                : p.manifest.buildConfig.cxxflags;
            // GAS only — see the identical gate in scan_one_into above.
            if (p.usageResolved && r->kind == mcpp::SourceKind::GasAsm)
                r->packageAsmflags = p.privateBuild.asmflags;
            take_prebuilt_role(*r, p.manifest, result);
            result.graph.units.push_back(std::move(*r));
        }
    }
    resolve_graph(result);
    return result;
}

} // namespace mcpp::modgraph
