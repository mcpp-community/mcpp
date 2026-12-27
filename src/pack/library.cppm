// mcpp.pack.library — staging a LIBRARY package (interface + prebuilt
// artifacts), as opposed to mcpp.pack's application bundle.
//
// The two share a command and almost nothing else. An application bundle is
// "one executable plus the closure it needs at RUN time"; a library package is
// "the source a consumer must compile, plus the binaries it then links". The
// decision between them is not a flag: it is `[targets.<n>].kind`, so
// `mcpp pack <target>` reads the answer instead of asking for it.
//
// WHAT THIS FILE IS CAREFUL ABOUT
//
//  1. It never GLOBS for a built artifact. Every path comes from the build
//     this run just did. A `target/<triple>/` directory accumulates one
//     subdirectory per fingerprint, and picking "the first one" silently
//     selects a stale binary — measured while prototyping this feature, where
//     it produced an archive missing a translation unit and a consumer-side
//     `undefined reference` that pointed nowhere near the cause.
//
//  2. The archive members it deletes are the objects of the units it is
//     PUBLISHING AS SOURCE, computed by mcpp.pack.interface. Not "every
//     `.m.o`" — an implementation partition is a module unit too, and its
//     object holds the only copy of code nobody else has.
//
//  3. Digests are `fnv1a:` and not `sha256:`. The lock file already speaks
//     that vocabulary, it needs no external tool (`sha256sum` is not on a
//     Windows host), and the question it answers is "has this changed since
//     packaging" — for which a 64-bit content hash is evidence, not a
//     security boundary. The tarball's own `sha256` in an index entry is the
//     integrity check for transport.
//
// Design: .agents/docs/2026-08-17-library-distribution-design.md §2.3.

export module mcpp.pack.library;

import std;
import mcpp.pack.strip;
import mcpp.pack.compress;
import mcpp.pack.image_interface;
import mcpp.manifest;
import mcpplibs.os.platform;

export namespace mcpp::pack {

// A dependency one leg was built with, as the package's manifest and descriptions name it.
struct LibraryDependency {
    std::string key, version;   // as `[dependencies]` writes it, and its version requirement
    std::string value;          // of that line, in TOML
    std::string name;           // without the namespace: the component an mcpp-written `.cps` names
    bool        isPrivate = false;   // the package's own interface does not show it
};

// One target triple's build output, as this run produced it.
struct LibraryLeg {
    std::string           triple;       // canonical
    std::filesystem::path artifact;     // absolute; the .a / .so this build wrote
    std::filesystem::path archiveTool;  // `ar` for THIS leg's toolchain (empty = skip drop)
    std::string           abiTag;
    std::string           buildKey;
    std::string           linkName;     // the -l argument, e.g. "mathkit"
    // How THIS leg's archiver spells "delete a member", from
    // mcpp.toolchain.dialect. `ar` and `llvm-ar` take `d <archive> <member>…`;
    // LIB.EXE takes `/REMOVE:<member>` per member with the archive last. The
    // packer must not pick one — see the dialect's note.
    std::string           removeArg;    // "d" | "/REMOVE:{}"
    bool                  removeArchiveFirst = true;
    // The SONAME the artifact declares, when it declares one. A shared library
    // is FOUND at run time by this name and LINKED by `lib<linkName>.so`, and
    // those are two different filenames — so a package that ships only the
    // built file links fine and then cannot start.
    std::string           soname;
    bool                  shared = false;
    // The IMPORT LIBRARY, on PE only — absolute, empty everywhere else.
    //
    // A PE shared library is two files: the `.dll` the loader opens and an
    // archive of stubs the LINKER consumes. Shipping only the `.dll` gives a
    // package that no linker can use, so the package carries both and the
    // emitted manifest points consumers at this one.
    std::filesystem::path importLibrary;
    // Debug-information removal for THIS leg's toolchain, resolved by the
    // caller from `mcpp::toolchain::binutils_tool`. Per leg for the same
    // reason `archiveTool` is: a fat package's aarch64 leg must not be
    // stripped by the x86_64 host's tool.
    mcpp::pack::StripTools stripTools;
    // A PLATFORM THAT SEALS ITS IMAGES (SPEC-013 §4.6): the link's own output,
    // which is stripped in the artifact's place, and the seal put on what
    // stripping left. Empty where the platform seals nothing.
    std::filesystem::path unsealed;
    std::function<std::expected<void, std::string>(const std::filesystem::path&)> seal;
    // What a description for other build systems states of the leg (design
    // 2026-11-27 §3.12.2): the C++ standard library it was built against
    // (`libstdc++`, `libc++`, `msvc-stl`), and whether it holds C++ objects,
    // whose consumer links the C++ run-time.
    std::string           cxxStdlib;
    bool                  cxx = false;
    // Its directory under lib/ (SPEC-014 §4.8): the triple, or the triple and
    // the C++ library; `beside`: the shared form written beside the static one,
    // in the directory's `shared/`. `cxxAbi`: the C++ library the leg is
    // selected by, empty where the triple has one.
    std::string           dir;
    bool                  beside = false;
    std::string           cxxAbi;

    // WHAT THE LEG GIVES A CONSUMER AND WHERE IT CAN BE USED (SPEC-014 §4.9):
    // the system libraries (`-l<name>`, `-pthread`) and frameworks its link
    // states, the toolchain that built it, and the ranges it requires.
    std::vector<std::string> systemLibs;
    std::vector<std::string> frameworks;
    std::string              built;
    std::vector<std::string> ranges;
    // Of an image: the interfaces it offers a program that opens it, and the
    // runner of its platform with the systems that runner exists on.
    std::vector<std::string> provides;
    std::string              runner;
    std::vector<std::string> runnerHosts;
    // What this leg was built with: the dependencies a consumer of it resolves, and
    // their versions (`name@version`). Legs may differ.
    std::vector<LibraryDependency> dependencies;
    std::vector<std::string>       builtWith;

    // Where its files lie, package-relative.
    std::string files() const { return "lib/" + dir + (beside ? "/shared" : ""); }
};

struct LibraryPackPlan {
    std::filesystem::path projectRoot;
    std::filesystem::path stagingRoot;    // target/dist/<dirname>
    std::filesystem::path archivePath;    // …/<dirname>.tar.gz | .zip
    bool                  writeArchive = true;   // false = `--format dir`
    bool                  zip = false;           // PE targets get a .zip
    mcpp::pack::compress::Choice compression;    // the tar's, or the zip's members'

    std::string namespace_, packageName, packageVersion, builtBy;
    mcpp::manifest::PackageAbout about;
    mcpp::manifest::PackageStatements stated;
    std::string targetName;
    bool        targetShared = false;
    std::string cxxRuntime;
    std::vector<std::string> exportsModules;

    // Absolute paths from the module graph.
    std::vector<std::filesystem::path> interfaceSources;
    // Archive member names to delete (mcpp.pack.interface::published_object_names).
    std::vector<std::string> dropObjects;

    // The public header directories and those searched after the system's,
    // absolute, in the order a source consumer gets them.
    std::vector<std::filesystem::path> includeDirs;
    std::vector<std::filesystem::path> includeDirsAfter;
    // The package's translation units, absolute (`header_files`).
    std::vector<std::filesystem::path> units;
    // The interface macros with the value each was built with, per leg.
    std::vector<std::vector<std::pair<std::string, mcpp::manifest::Manifest::AssignableDefine>>> defines;
    // What the package was made from (SPEC-014 §4.9): `namespace.name@version`,
    // the digest of the index's archive (empty for a source tree), the active
    // features, and the dependencies' versions.
    std::string              source;
    std::string              sourceSha256;
    std::vector<std::string> features;
    std::vector<std::filesystem::path> extras;   // README / [pack].include hits
    // The files every leg places beside a program (`[runtime] deploy`), each with the directory and the name it has
    // there; staged under `deploy/` as they lie beside the program (SPEC-014 §4.8).
    std::vector<mcpp::manifest::DeployEntry> placed;
    // `[package] license_files` or the default set (SPEC-014 §4.5.1), staged
    // under `share/licenses/<package>/`. `licenseFilesDeclared` says whether
    // the manifest stated them, so an empty selection is warned about or
    // reported respectively.
    std::vector<std::string> licensePatterns;
    bool                     licenseFilesDeclared = false;

    // Remove debug information from the shipped artifacts (mcpp.pack.resolve_strip).
    bool                  strip = true;
    // Where the separated `*.debug` files go, absolute. Empty = do not separate.
    std::filesystem::path debugDir;

    std::vector<LibraryLeg> legs;

    // FOR OTHER BUILD SYSTEMS (design 2026-11-27 §3.3.3): the toolchain tree
    // named by path the package was built with (`<tree> (<driver>)`), empty for
    // a managed toolchain, which `mcpp emit xpkg` refuses to describe.
    std::string              builtWithTree;
    // Per leg, the run-time lower bounds of a shared leg (measured by
    // mcpp::pack::shared_library_floors), written into the description.
    std::map<std::string, std::vector<std::string>> legDeps;
    // The dependencies whose index entry names no prebuilt package, as
    // `<name>@<version>`: an index entry cannot name them in `deps`.
    std::set<std::string> withoutPrebuilt;
    // Which descriptions for other build systems are written (`[pack]
    // descriptions`): "pkg-config" and "cps".
    std::vector<std::string>           descriptions{"pkg-config", "cps"};

    // THE INTERFACE FOR PROGRAMS OF A SYSTEM (SPEC-014 §6.1), made once the
    // package lies in the stage with its manifest; unset where no leg's platform
    // names a program for it. The legs are the library's side of it, one image for
    // each leg of the library's. Nothing: none could be made of a package that asks
    // for none, which was said.
    struct Interface {
        ImageInterface          made;
        std::vector<LibraryLeg> library;
    };
    std::function<std::expected<std::optional<Interface>, std::string>()> interface;
};

// The name a package's pkg-config description has: `<namespace>.<name>`, or
// `<name>` without a namespace. The view of an environment is one flat
// namespace, so two packages of one name under two namespaces do not collide.
std::string package_identity(std::string_view ns, std::string_view name);

// The files a public header directory gives, relative to it and sorted: all of them, or, where the directory is
// source, its headers and the files they include. It is source where it is the package's root or one of the
// package's `units` lies in it, as in an index package whose headers lie beside its sources.
std::vector<std::filesystem::path> header_files(const std::filesystem::path& dir,
                                                const std::filesystem::path& projectRoot,
                                                std::span<const std::filesystem::path> units);

// Whether what `headers` declare can pass types of the C++ standard library: one of them includes a header
// whose name has no extension, as that library's have. Such an interface has the layout of the library it was
// compiled with (SPEC-014 §4.9).
bool names_cxx_library(std::span<const std::filesystem::path> headers);

// NOT `Error`. `mcpp.pack` already exports a `mcpp::pack::Error`, and a name
// can only be attached to one module — clang rejects the second outright
// ("cannot be attached to other modules"), and mcpp.pack.library_pipeline
// imports both. GCC accepted it, which is exactly why the Windows leg of CI
// is the one that found this.
struct LibraryPackError { std::string message; };

// Stage, drop, describe, archive. Returns the path a caller should report.
//
// The digests it records come from mcpp.pack.digest, which the CONSUMER also
// uses — one derivation, verified from both ends.
std::expected<std::filesystem::path, LibraryPackError> run_library_pack(const LibraryPackPlan& plan);

// The command that deletes `members` from `archive`, spelled for whichever
// archiver `tool` is.
//
// Exported ONLY so it can be tested. mcpp's Windows CI archives with clang's
// `llvm-ar`, which takes the GNU spelling, so the MSVC branch below is never
// executed by any job — and it is the branch that differs in both directions:
//
//   ar        one verb, then the archive, then every member
//               ar d libmathkit.a mathkit.m.o api.m.o
//   lib.exe   one FLAG PER MEMBER, and the archive comes LAST
//               lib.exe /REMOVE:mathkit.m.o /REMOVE:api.m.o mathkit.lib
//
// Pinning the two constants in dialect.cppm is not enough: the order they are
// assembled in is a third fact, and it lives here.
std::vector<std::string> archive_remove_command(const std::filesystem::path& tool,
                                                const std::filesystem::path& archive,
                                                const std::vector<std::string>& members,
                                                std::string_view removeArg,
                                                bool archiveFirst);

// What the words of a package's link ask of the system: the libraries (`-l<name>`, `-pthread`) and the frameworks a
// package names, and the words a library package has no place for, an option with what it takes as one.
struct LinkNeeds { std::vector<std::string> libraries, frameworks, others; };
LinkNeeds link_needs(std::span<const std::string> words);

} // namespace mcpp::pack

module :private;

import mcpp.pack.digest;
import mcpp.pack.license;
import mcpp.pack.stage_tree;
import mcpp.pack.manifest_emit;
import mcpp.pack.relocate;
import mcpp.source_kind;   // builtin_extension_table — what needs no declaring
import mcpp.pack.zip;
import mcpp.pack.distribution;
import mcpp.modgraph.glob;
import mcpp.build.command_line;
import mcpp.build.linked_files;
import mcpp.build.seal;            // what is stripped and sealed again has the published image's build-id
import mcpp.run;
import mcpp.ui;
import mcpp.diag;
import mcpp.cps;
import mcpp.toolchain.triple;
import mcpp.toolchain.target_rows;
import mcpp.libs.copy;
import mcpp.libs.path_identity;

namespace mcpp::pack {

// THE DESCRIPTIONS FOR OTHER BUILD SYSTEMS (design 2026-11-27 §3.3.3, §3.12):
// each leg's `.pc` and `.cps` as `[pack] descriptions` selects, from the facts
// the plan holds, and the notes about what they cannot carry. Defined after
// `module :private;`, where the formats are; the stage calls it once.
std::expected<void, LibraryPackError> write_descriptions(const LibraryPackPlan& plan);

namespace {

std::expected<void, LibraryPackError> copy_into(const std::filesystem::path& src,
                                     const std::filesystem::path& dst)
{
    std::error_code ec;
    std::filesystem::create_directories(dst.parent_path(), ec);
    ec = mcpp::libs::copy::file(src, dst);
    if (ec) return std::unexpected(LibraryPackError{ std::format(
        "cannot copy '{}' -> '{}': {}", src.string(), dst.string(), ec.message()) });
    return {};
}

// Every file under `root`, relative, sorted — deterministic archive order.
std::vector<std::filesystem::path> walk(const std::filesystem::path& root) {
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(root, ec); it != std::filesystem::end(it); ++it) {
        // `root` may be a package's own directory, where a store keeps its records.
        if (it.depth() == 0 && mcpp::modgraph::is_store_record(it->path().filename())) it.disable_recursion_pending();
        else if (it->is_regular_file()) out.push_back(it->path().lexically_relative(root));
    }
    std::ranges::sort(out);
    return out;
}

bool is_header(const std::filesystem::path& file) {
    static const std::array<std::filesystem::path, 11> kHeaders{
        ".h", ".hh", ".hpp", ".hxx", ".h++", ".inl", ".ipp", ".tpp", ".tcc", ".inc", ".def" };
    return std::ranges::contains(kHeaders, file.extension());
}

// The names `file` includes between `open` and `close`.
std::vector<std::string> included_names(const std::filesystem::path& file, char open, char close) {
    std::vector<std::string> out;
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);) {
        std::string_view text = line;
        auto skip = [&] { while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1); };
        skip();
        if (!text.starts_with('#')) continue;
        text.remove_prefix(1);
        skip();
        if (!text.starts_with("include")) continue;
        text.remove_prefix(7);
        skip();
        if (!text.starts_with(open)) continue;
        text.remove_prefix(1);
        if (auto end = text.find(close); end != text.npos) out.emplace_back(text.substr(0, end));
    }
    return out;
}

std::vector<std::string> quoted_includes(const std::filesystem::path& file) { return included_names(file, '"', '"'); }

// The file `name`, included from `from`, under `root` (both relative to it).
std::optional<std::filesystem::path> included_file(const std::filesystem::path& root,
                                                   const std::filesystem::path& from, const std::string& name) {
    std::error_code ec;
    for (auto const& candidate : { (from.parent_path() / name).lexically_normal(),
                                   std::filesystem::path(name).lexically_normal() })
        if (!candidate.empty() && *candidate.begin() != ".." && std::filesystem::is_regular_file(root / candidate, ec))
            return candidate;
    return std::nullopt;
}

// What a header directory that is source gives: its headers and the files they
// include, never its translation units, a hidden directory or, where it is the
// package's own, the build directory.
std::vector<std::filesystem::path> source_headers(const std::filesystem::path& root, bool ofThePackage) {
    std::vector<std::filesystem::path> queue;
    for (auto const& file : walk(root)) {
        const auto top = *file.begin();
        if ((!ofThePackage || top != "target") && !top.native().starts_with('.') && is_header(file)) queue.push_back(file);
    }
    std::set<std::filesystem::path> taken;
    while (!queue.empty()) {
        const auto file = queue.back();
        queue.pop_back();
        if (!taken.insert(file).second) continue;
        for (auto const& name : quoted_includes(root / file))
            if (auto found = included_file(root, file, name)) queue.push_back(*found);
    }
    return { taken.begin(), taken.end() };
}

// The files that the headers of `dir` include with quotes from beside themselves, directly or through others,
// and that lie outside it, such as the file a forwarding header names.
std::vector<std::filesystem::path> included_outside(const std::filesystem::path& dir,
                                                    const std::vector<std::filesystem::path>& files) {
    std::error_code ec;
    std::vector<std::filesystem::path> queue, out;
    for (auto const& file : files) queue.push_back((dir / file).lexically_normal());
    std::set<std::filesystem::path> seen(queue.begin(), queue.end());
    while (!queue.empty()) {
        const auto file = queue.back();
        queue.pop_back();
        for (auto const& name : quoted_includes(file)) {
            const auto at = (file.parent_path() / name).lexically_normal();
            if (std::filesystem::path(name).is_absolute() || !std::filesystem::is_regular_file(at, ec)
                || !seen.insert(at).second)
                continue;
            queue.push_back(at);
            if (const auto rel = at.lexically_relative(dir.lexically_normal()); rel.empty() || *rel.begin() == "..")
                out.push_back(at);
        }
    }
    return out;
}

using HeaderDirs = std::vector<std::pair<std::filesystem::path, std::vector<std::filesystem::path>>>;

// The directories of `found` staged below `name` with every file in its place relative to the others, so that a
// quoted path that leads out of a directory still leads to its file (measured: compat.lz4's `lz4.h` is
// `#include "../../lib/lz4.h"`, and the packaged header named nothing). One copy of each file.
std::expected<std::vector<std::string>, LibraryPackError>
stage_headers_in_place(const LibraryPackPlan& plan, const HeaderDirs& found,
                       const std::vector<std::filesystem::path>& outside, std::string_view name) {
    auto base = found.front().first.lexically_normal();
    const auto leads_out = [](const std::filesystem::path& rel) { return rel.empty() || *rel.begin() == ".."; };
    const auto holds = [&](const std::filesystem::path& p) {
        while (leads_out(p.lexically_relative(base)) && base != base.parent_path()) base = base.parent_path();
    };
    for (auto const& [dir, _] : found) holds(dir.lexically_normal());
    for (auto const& file : outside) holds(file.parent_path());
    if (leads_out(base.lexically_relative(plan.projectRoot.lexically_normal())))
        return std::unexpected(LibraryPackError{ std::format(
            "a header of the package includes a file outside the package's directory, which the package cannot "
            "carry:\n  {}", outside.front().string()) });
    auto put = [&](const std::filesystem::path& src) {
        return copy_into(src, plan.stagingRoot / name / src.lexically_relative(base));
    };
    std::vector<std::string> staged;
    for (auto const& [dir, files] : found) {
        for (auto const& file : files)
            if (auto r = put((dir / file).lexically_normal()); !r) return std::unexpected(r.error());
        const auto rel = dir.lexically_normal().lexically_relative(base);
        const auto into = rel == "." ? std::string(name) : std::format("{}/{}", name, rel.generic_string());
        if (!std::ranges::contains(staged, into)) staged.push_back(into);
    }
    for (auto const& file : outside)
        if (auto r = put(file); !r) return std::unexpected(r.error());
    return staged;
}

// The header directories `dirs` staged as `name`: one where their files have
// distinct names, else each its own (`name`, `name-2`, ...), in order; in their
// places where a header includes by a path that leads out of its directory.
std::expected<std::vector<std::string>, LibraryPackError>
stage_headers(const LibraryPackPlan& plan, const std::vector<std::filesystem::path>& dirs, std::string_view name) {
    std::error_code ec;
    HeaderDirs found;
    std::set<std::filesystem::path> names;
    bool distinct = true;
    for (auto const& dir : dirs) {
        if (!std::filesystem::is_directory(dir, ec)) continue;
        auto files = header_files(dir, plan.projectRoot, plan.units);
        if (files.empty()) continue;
        for (auto const& file : files) distinct = names.insert(file).second && distinct;
        found.emplace_back(dir, std::move(files));
    }
    std::vector<std::filesystem::path> outside;
    for (auto const& [dir, files] : found) outside.append_range(included_outside(dir, files));
    if (!outside.empty()) return stage_headers_in_place(plan, found, outside, name);
    std::vector<std::string> staged;
    for (auto const& [dir, files] : found) {
        const auto into = distinct || staged.empty() ? std::string(name)
                                                     : std::format("{}-{}", name, staged.size() + 1);
        for (auto const& file : files)
            if (auto r = copy_into(dir / file, plan.stagingRoot / into / file); !r)
                return std::unexpected(r.error());
        if (!std::ranges::contains(staged, into)) staged.push_back(into);
    }
    return staged;
}

// THE FILES A PUBLISHED UNIT INCLUDES BESIDE ITSELF. The unit moves to
// `interface/`, so a file it includes by a path relative to its own directory
// moves with it, under the same path (measured: opencv's units include
// `gen_exports/core.inc`, and the packaged interface did not compile). A name a
// staged header directory answers with the same content is left to it; one that
// leads out of the unit's directory to a file the stage does not hold is refused.
std::expected<void, LibraryPackError>
stage_unit_includes(const LibraryPackPlan& plan, std::span<const std::string> headerDirs) {
    std::error_code ec;
    const auto into = plan.stagingRoot / "interface";
    auto same = [](const std::filesystem::path& a, const std::filesystem::path& b) {
        std::error_code missing;
        return std::filesystem::is_regular_file(b, missing) && file_digest(a) == file_digest(b);
    };
    for (auto const& unit : plan.interfaceSources) {
        const auto base = unit.parent_path();
        std::vector<std::filesystem::path> queue{ unit.filename() };   // relative to `base`
        std::set<std::filesystem::path> seen;
        while (!queue.empty()) {
            const auto file = queue.back();
            queue.pop_back();
            if (!seen.insert(file).second) continue;
            for (auto const& name : quoted_includes(base / file)) {
                const auto at = (file.parent_path() / name).lexically_normal();
                const auto src = base / at;
                // Not beside the file: a search directory answers it, here and in the package.
                if (at.is_absolute() || !std::filesystem::is_regular_file(src, ec)) continue;
                if (std::ranges::any_of(headerDirs, [&](auto const& dir) {
                        return same(src, plan.stagingRoot / dir / name); }))
                    continue;
                const auto dst = into / at;
                if (*at.begin() == "..") {
                    if (same(src, dst.lexically_normal())) continue;
                    return std::unexpected(LibraryPackError{ std::format(
                        "'{}' includes \"{}\", which lies outside the directory of {} and which the package "
                        "does not carry.\n  {}\n  Move the file below that directory, or into one of `include_dirs`.",
                        (base / file).string(), name, unit.filename().string(), src.lexically_normal().string()) });
                }
                if (std::filesystem::exists(dst, ec) && !same(src, dst))
                    return std::unexpected(LibraryPackError{ std::format(
                        "two files the interface units include are both 'interface/{}', and differ:\n  {}",
                        at.generic_string(), src.string()) });
                if (auto r = copy_into(src, dst); !r) return std::unexpected(r.error());
                queue.push_back(at);
            }
        }
    }
    return {};
}

} // namespace

std::vector<std::string> archive_remove_command(const std::filesystem::path& tool,
                                                const std::filesystem::path& archive,
                                                const std::vector<std::string>& members,
                                                std::string_view removeArg,
                                                bool archiveFirst)
{
    std::vector<std::string> argv{ tool.string() };
    // `{}` in removeArg means one flag per member (lib.exe /REMOVE:<m>); its
    // absence means one verb followed by every member (ar d <archive> <m>...).
    const bool perMember = removeArg.find("{}") != std::string_view::npos;
    auto add_members = [&] {
        for (auto const& m : members) {
            if (!perMember) { argv.push_back(m); continue; }
            std::string arg{ removeArg };
            arg.replace(arg.find("{}"), 2, m);
            argv.push_back(std::move(arg));
        }
    };
    if (archiveFirst) {
        if (!perMember) argv.emplace_back(removeArg);
        argv.push_back(archive.string());
        add_members();
    } else {
        add_members();
        argv.push_back(archive.string());
    }
    return argv;
}

std::string package_identity(std::string_view ns, std::string_view name) {
    return ns.empty() ? std::string(name) : std::format("{}.{}", ns, name);
}

bool names_cxx_library(std::span<const std::filesystem::path> headers) {
    return std::ranges::any_of(headers, [](const std::filesystem::path& header) {
        return std::ranges::any_of(included_names(header, '<', '>'),
                                   [](const std::string& name) { return !name.contains('.'); }); });
}

std::vector<std::filesystem::path> header_files(const std::filesystem::path& dir,
                                                const std::filesystem::path& projectRoot,
                                                std::span<const std::filesystem::path> units) {
    namespace pid = mcpp::libs::path_identity;
    pid::Relatives ways;
    // `include_dirs = ["*"]` names the recipe a store keeps beside the package's files.
    if (mcpp::modgraph::is_store_record(dir.filename()) && pid::same(dir.parent_path(), projectRoot)) return {};
    const bool ofThePackage = pid::same(dir, projectRoot);
    const bool source = ofThePackage
        || std::ranges::any_of(units, [&](auto const& unit) { return ways.beneath(unit, dir).has_value(); });
    return source ? source_headers(dir, ofThePackage) : walk(dir);
}

namespace {

// One leg's library in the stage, as the package carries it.
std::expected<PackageLeg, LibraryPackError> stage_leg(const LibraryPackPlan& plan, const LibraryLeg& leg) {
    std::error_code ec;
    if (!std::filesystem::exists(leg.artifact, ec)) {
        return std::unexpected(LibraryPackError{ std::format(
            "the build for '{}' produced no artifact at '{}'",
            leg.triple, leg.artifact.string()) });
    }
    auto name = leg.artifact.filename().string();
    auto dst  = plan.stagingRoot / leg.files() / name;
    // A sealed image cannot be stripped: what is stripped is the link's
    // output, sealed again after step 4.
    const bool reseal = plan.strip && static_cast<bool>(leg.seal);
    if (reseal) {
        if (auto r = mcpp::build::copy_unsealed(leg.unsealed, leg.artifact, dst); !r)
            return std::unexpected(LibraryPackError{ r.error() });
    } else if (auto r = copy_into(leg.artifact, dst); !r) {
        return std::unexpected(r.error());
    }

    // The import library travels beside the .dll, and it is what the emitted
    // manifest names as the link input. Refused rather than skipped when
    // missing: a PE shared package without one links for nobody, and finding
    // that out at the consumer's link step points at the consumer.
    std::string linkFile = name;
    if (!leg.importLibrary.empty()) {
        if (!std::filesystem::exists(leg.importLibrary, ec)) {
            return std::unexpected(LibraryPackError{ std::format(
                "the build for '{}' produced no import library at '{}'.\n"
                "  A PE shared library is two files, and consumers link the "
                "second one — shipping only the .dll gives a package no "
                "linker can use.",
                leg.triple, leg.importLibrary.string()) });
        }
        linkFile = leg.importLibrary.filename().string();
        if (auto r = copy_into(leg.importLibrary, dst.parent_path() / linkFile); !r)
            return std::unexpected(r.error());
    }

    // Delete the objects of the units published as source. The consumer
    // compiles those itself; leaving them in the archive means two
    // definitions of the module initialiser, resolved by link order.
    // No archiver but objects to drop would leave the published interface's
    // objects inside the archive — two definitions of the module
    // initialiser, resolved by link order. Skipping that quietly is the
    // exact failure class this feature exists to remove, so it is refused.
    if (!leg.shared && !plan.dropObjects.empty() && leg.archiveTool.empty()) {
        return std::unexpected(LibraryPackError{ std::format(
            "no archiver was resolved for {}, so the published interface's "
            "objects cannot be removed from '{}'.\n"
            "  Shipping them leaves two definitions of each published "
            "module's initialiser in the consumer's link.",
            leg.triple, name) });
    }
    if (!leg.shared && !plan.dropObjects.empty()) {
        const auto argv = archive_remove_command(
            leg.archiveTool, dst, plan.dropObjects,
            leg.removeArg, leg.removeArchiveFirst);
        const auto cmd = mcpp::build::command_line::display(argv);
        auto r = mcpp::run::execute(argv);
        if (r.exit_code != 0) {
            return std::unexpected(LibraryPackError{ std::format(
                "cannot drop published interface objects from '{}' (rc={}).\n"
                "  command: {}\n"
                "  output : {}\n"
                "  Leaving them in would give the consumer two definitions of "
                "each published module's initialiser.",
                dst.string(), r.exit_code, cmd, r.output) });
        }
    }

    // ── THE ORDER, AND IT IS NOT FREE ─────────────────────────────
    //
    // Four steps change the artifact's bytes and one records them. They
    // are written here, once, because every one of them is a way to ship
    // a package whose manifest describes a file that is not the one in the
    // archive:
    //
    //   1. copy            (above)
    //   2. drop objects    (above) — changes the archive's members
    //   3. relocate        — remove the build machine's loader paths
    //   4. strip           — remove debug info (and separate it)
    //   5. soname alias    — a symlink to, or a COPY OF, the FINAL file
    //   6. digest          — the package's evidence, over the final bytes
    //
    // 5 after 3–4 is the one that used to be wrong in a way nothing could
    // see: the alias' copy fallback read `leg.artifact` (the BUILD tree's
    // file), which was byte-identical only because nothing here modified
    // anything. With 3 and 4 in place it would ship an unrelocated,
    // unstripped library under the exact name the loader asks for — and
    // only on the machines where `create_symlink` fails, which is where
    // nobody looks.

    // 3. The build machine does not travel. See mcpp.pack.relocate for why
    //    this removes the tag rather than rewriting it to `$ORIGIN`.
    {
        auto r = mcpp::pack::relocate::strip_search_paths(dst);
        if (!r) return std::unexpected(LibraryPackError{ std::format(
            "cannot make '{}' relocatable: {}", dst.string(), r.error()) });
        using O = mcpp::pack::relocate::Outcome;
        if (r->outcome == O::Removed) {
            std::string what;
            for (auto const& p : r->paths) { if (!what.empty()) what += " "; what += p; }
            mcpp::ui::status("Relocated",
                std::format("{} ({} dropped from the loader search path)",
                            name, what.empty() ? std::string("build-machine paths") : what));
        } else if (r->outcome == O::Reported && !r->paths.empty()) {
            // Mach-O: read, not rewritten. Saying nothing here would let a
            // `.dylib` carry the publisher's LC_RPATH into a package while
            // the ELF leg beside it is clean.
            std::string what;
            for (auto const& p : r->paths) { if (!what.empty()) what += ", "; what += p; }
            mcpp::diag::warning("pack", std::format(
                "{} carries LC_RPATH entries that mcpp does not yet rewrite: {}\n"
                "  If any of them names a directory on THIS machine, the package is "
                "not relocatable. Remove it with `install_name_tool -delete_rpath "
                "<path> <file>` before publishing.", name, what));
        } else if (r->outcome == O::Unanalysed) {
            mcpp::diag::warning("pack", std::format(
                "{} could not be checked for build-machine loader paths: {}",
                name, r->note));
        }
    }

    // 4. Debug information does not travel either — unless asked.
    if (plan.strip) {
        // A sealed leg is stripped as a program is: the link's output
        // holds relocation records its seal discards, and
        // `--strip-unneeded` keeps every symbol they name.
        const auto shape = reseal     ? mcpp::pack::ArtifactShape::Executable
                         : leg.shared ? mcpp::pack::ArtifactShape::SharedLibrary
                                      : mcpp::pack::ArtifactShape::StaticArchive;
        // PER LEG, mirroring `lib/<triple>/`. A fat package's legs share an
        // artifact NAME — `libmathkit-shared.so` for both the gnu and the
        // musl leg is the normal case, not a corner one — so a flat debug
        // directory would have the second leg overwrite the first, and the
        // first artifact's `.gnu_debuglink` would then resolve to the other
        // target's symbols. Silently.
        const auto legDebugDir = plan.debugDir.empty()
            ? std::filesystem::path{} : plan.debugDir / leg.dir / (leg.beside ? "shared" : "");
        auto r = mcpp::pack::strip_artifact(dst, shape, leg.stripTools, legDebugDir);
        if (!r) return std::unexpected(LibraryPackError{ r.error() });
        if (r->outcome == mcpp::pack::StripOutcome::Stripped) {
            mcpp::ui::status("Stripped", std::format("{}  {} → {} bytes{}",
                name, r->before, r->after,
                r->debugFile.empty() ? std::string{}
                                     : std::format("  (debug: {})",
                                                   r->debugFile.filename().string())));
        }
        // The IMPORT LIBRARY is deliberately not stripped: it is an archive
        // of linker stubs with no debug information to remove, and dh_strip
        // makes the same exclusion.
    }
    if (reseal)
        if (auto r = leg.seal(dst); !r) return std::unexpected(LibraryPackError{ r.error() });

    // 5. A shared library needs BOTH of its names present.
    //
    // `-lmathkit-shared` resolves `libmathkit-shared.so` at link time, but
    // the object records `SONAME libmathkit.so.1`, and that is the name the
    // loader asks for. Ship only the built file and the consumer links,
    // then fails to start — mcpp's own runtime-closure check reports
    // "libmathkit.so.1 not found on the search path this artifact will
    // actually use", which is how this was caught.
    //
    // A symlink is what a distribution ships; a copy is the fallback for
    // filesystems (and archives) that cannot carry one — and it copies
    // `dst`, never `leg.artifact`. See the order note above.
    if (leg.shared && !leg.soname.empty() && leg.soname != name) {
        auto alias = dst.parent_path() / leg.soname;
        std::error_code linkEc;
        std::filesystem::remove(alias, linkEc);
        std::filesystem::create_symlink(name, alias, linkEc);
        if (linkEc)
            if (auto r = copy_into(dst, alias); !r) return std::unexpected(r.error());
    }

    // 6. Evidence, over the bytes that actually ship.
    std::vector<PackageDependency> dependencies;
    for (auto const& d : leg.dependencies) dependencies.push_back({ d.key, d.value });
    return PackageLeg{
        .triple   = leg.triple,
        .dir      = leg.dir,
        .beside   = leg.beside,
        .cxxAbi   = leg.cxxAbi,
        .libFile  = leg.beside ? "shared/" + name : name,
        .linkFile = leg.beside ? "shared/" + linkFile : linkFile,
        .linkName = leg.linkName,
        .abiTag   = leg.abiTag,
        .digest   = file_digest(dst),
        .buildKey = leg.buildKey,
        .shared   = leg.shared,
        .systemLibs = leg.systemLibs,
        .frameworks = leg.frameworks,
        .built      = leg.built,
        .ranges     = leg.ranges,
        .dependencies = std::move(dependencies),
        .builtWith    = leg.builtWith,
    };
}

// The digest of every file below `dir` of the stage.
std::string directory_digest(const std::filesystem::path& root, const std::filesystem::path& dir) {
    std::vector<std::filesystem::path> files;
    for (auto const& rel : walk(root / dir)) files.push_back(root / dir / rel);
    return interface_set_digest(files);
}

std::expected<void, LibraryPackError> write_manifest(const std::filesystem::path& file, const PackageDoc& doc) {
    if (!(std::ofstream(file, std::ios::binary) << emit_package_manifest(doc)).flush())
        return std::unexpected(LibraryPackError{ std::format("cannot write '{}'", file.string()) });
    return {};
}

// What programs of a system use the package's images by, in the stage and in `doc`.
std::expected<std::optional<ImageInterface>, LibraryPackError>
stage_interface(const LibraryPackPlan& plan, PackageDoc& doc) {
    auto made = plan.interface();
    if (!made) return std::unexpected(LibraryPackError{ made.error() });
    if (!*made) return std::nullopt;
    auto& in = **made;
    auto& stated = in.made.stated;
    std::vector<std::string> added;
    for (auto const& side : in.library) {
        auto staged = stage_leg(plan, side);
        if (!staged) return std::unexpected(staged.error());
        doc.interfaceImages.push_back({ std::format("lib/{}/{}", staged->dir, staged->libFile), staged->digest });
        if (!std::ranges::contains(added, staged->libFile)) added.push_back(staged->libFile);
    }
    // The library's side is opened first: it needs the library.
    stated.images.insert_range(stated.images.begin(), added);
    doc.interface = stated;
    doc.interfaceDigests.push_back({ std::string(kInterfaceDirectory),
                                     directory_digest(plan.stagingRoot, kInterfaceDirectory) });
    return std::move(in.made);
}

std::expected<std::filesystem::path, LibraryPackError>
write_package(const LibraryPackPlan& plan)
{
    std::error_code ec;
    // The staging root and its sibling manifest are one staged set. A pack
    // that fails midway leaves neither the previous tree nor a manifest that
    // describes files no longer on disk.
    std::filesystem::remove_all(plan.stagingRoot, ec);
    if (ec) return std::unexpected(LibraryPackError{ std::format(
        "cannot remove stale staging dir '{}': {}", plan.stagingRoot.string(), ec.message()) });
    const auto manifestPath = mcpp::pack::stage_manifest_path(plan.stagingRoot);
    std::filesystem::remove(manifestPath, ec);
    if (ec) return std::unexpected(LibraryPackError{ std::format(
        "cannot remove stale stage manifest '{}': {}", manifestPath.string(), ec.message()) });
    std::filesystem::create_directories(plan.stagingRoot, ec);
    if (ec) return std::unexpected(LibraryPackError{ std::format(
        "cannot create staging dir '{}': {}", plan.stagingRoot.string(), ec.message()) });

    // ── interface/ ────────────────────────────────────────────────────
    //
    // Flattened, because the names land in `sources` and a package's internal
    // directory layout is not something a consumer should inherit. A collision
    // is refused rather than resolved: silently renaming one of two files
    // called `api.cppm` would make the emitted `sources` point at the wrong
    // one, and the failure would surface in someone else's build.
    std::vector<std::string> interfaceNames;
    {
        std::map<std::string, std::filesystem::path> seen;
        for (auto const& src : plan.interfaceSources) {
            auto name = src.filename().string();
            if (auto it = seen.find(name); it != seen.end()) {
                return std::unexpected(LibraryPackError{ std::format(
                    "two interface units are both called '{}':\n"
                    "  {}\n  {}\n"
                    "A package's interface is published flat, so their names must differ.",
                    name, it->second.string(), src.string()) });
            }
            seen.emplace(name, src);
            if (auto r = copy_into(src, plan.stagingRoot / "interface" / name); !r)
                return std::unexpected(r.error());
            interfaceNames.push_back("interface/" + name);
        }
        std::ranges::sort(interfaceNames);
    }

    // ── include/ ──────────────────────────────────────────────────────
    //
    // Every public directory a source consumer is given, those searched after
    // the system's apart (SPEC-014 §4.8).
    auto headers = stage_headers(plan, plan.includeDirs, "include");
    if (!headers) return std::unexpected(headers.error());
    auto afterHeaders = stage_headers(plan, plan.includeDirsAfter, "include-after");
    if (!afterHeaders) return std::unexpected(afterHeaders.error());
    {
        auto searched = *headers;
        searched.insert(searched.end(), afterHeaders->begin(), afterHeaders->end());
        if (auto r = stage_unit_includes(plan, searched); !r) return std::unexpected(r.error());
    }

    // ── lib/<triple>/ ─────────────────────────────────────────────────
    std::vector<PackageLeg> docLegs;
    for (auto const& leg : plan.legs) {
        auto staged = stage_leg(plan, leg);
        if (!staged) return std::unexpected(staged.error());
        docLegs.push_back(std::move(*staged));
    }

    // ── extras ────────────────────────────────────────────────────────
    for (auto const& x : plan.extras) {
        auto rel = std::filesystem::relative(x, plan.projectRoot, ec);
        if (ec || rel.empty() || rel.string().starts_with("..")) rel = x.filename();
        if (auto r = copy_into(x, plan.stagingRoot / rel); !r) return std::unexpected(r.error());
    }

    // ── deploy/ ───────────────────────────────────────────────────────
    std::vector<mcpp::manifest::DeployEntry> placed;
    for (auto const& one : plan.placed) {
        const auto at = (std::filesystem::path("deploy") / one.to / one.name).lexically_normal();
        if (auto r = copy_into(one.from, plan.stagingRoot / at); !r) return std::unexpected(r.error());
        placed.push_back({at, one.to, {}});
    }

    // ── licenses ──────────────────────────────────────────────────────
    // SPEC-014 §4.5.1: a package stages its own license files (its
    // `license_files`, or the default set) under `share/licenses/<package>/`,
    // not at the tree root.
    {
        std::vector<std::string> silent;
        LicenseSource source{
            .package  = package_identity(plan.namespace_, plan.packageName),
            .root     = plan.projectRoot,
            .patterns = plan.licensePatterns,
            .declared = plan.licenseFilesDeclared,
        };
        if (auto r = stage_license_files(source, plan.stagingRoot, silent); !r)
            return std::unexpected(LibraryPackError{ r.error() });
        report_missing_licenses(silent);
    }

    // ── mcpp.toml ─────────────────────────────────────────────────────
    PackageDoc doc;
    {
        doc.namespace_      = plan.namespace_;
        doc.name            = plan.packageName;
        doc.version         = plan.packageVersion;
        doc.about           = plan.about;
        doc.stated          = plan.stated;
        doc.builtBy         = plan.builtBy;
        doc.interfaceFiles  = interfaceNames;
        // Whatever the published set uses beyond the built-in `.cppm`.
        // Computed from the FILES, so it cannot disagree with `sources` above.
        {
            const auto builtin = mcpp::builtin_extension_table();
            std::set<std::string> extras;
            for (auto const& src : plan.interfaceSources) {
                auto ext = src.extension().string();
                if (ext.empty()) continue;
                if (std::ranges::find(builtin.moduleInterface, ext)
                    != builtin.moduleInterface.end()) continue;
                extras.insert(ext);
            }
            doc.moduleExtensions.assign(extras.begin(), extras.end());
        }
        doc.includeDirs      = *headers;
        doc.includeDirsAfter = *afterHeaders;
        // The interface's digest: the module units, or each header directory.
        if (!plan.interfaceSources.empty()) {
            // Every file of it, the included ones with the units: what a consumer checks.
            doc.interfaceDigests.push_back({"interface", directory_digest(plan.stagingRoot, "interface")});
        } else {
            auto all = doc.includeDirs;
            all.insert(all.end(), doc.includeDirsAfter.begin(), doc.includeDirsAfter.end());
            for (auto const& dir : all) doc.interfaceDigests.push_back({dir, directory_digest(plan.stagingRoot, dir)});
        }
        doc.source       = plan.source;
        doc.sourceSha256 = plan.sourceSha256;
        doc.features     = plan.features;
        doc.defines      = plan.defines;
        doc.placed       = std::move(placed);
        doc.cxxRuntime      = plan.cxxRuntime;
        doc.exportsModules  = plan.exportsModules;
        doc.targetName      = plan.targetName;
        doc.targetShared    = plan.targetShared;
        doc.legs            = std::move(docLegs);

        if (auto r = write_manifest(plan.stagingRoot / "mcpp.toml", doc); !r) return std::unexpected(r.error());
    }

    // ── the interface for programs of a system ────────────────────────
    std::optional<ImageInterface> images;
    if (plan.interface) {
        auto made = stage_interface(plan, doc);
        if (!made) return std::unexpected(made.error());
        images = std::move(*made);
        if (auto r = write_manifest(plan.stagingRoot / "mcpp.toml", doc); !r) return std::unexpected(r.error());
    }

    // ── for other build systems (design 2026-11-27 §3.3.3, §3.12) ─────
    namespace d = mcpp::pack::distribution;
    if (auto r = write_descriptions(plan); !r) return std::unexpected(r.error());
    // The package's description, as a program's package writes it: each
    // file with its role, leg and digest, and what an index entry reads.
    {
        d::Package pkg;
        pkg.name = plan.packageName;
        pkg.version = plan.packageVersion;
        pkg.about = plan.about;
        pkg.linkage = plan.targetShared ? "shared" : "static";   // what a consumer links by default
        pkg.mode = "library";
        pkg.kind = "library";
        pkg.builtWithTree = plan.builtWithTree;
        d::Stated stated;
        for (auto const& leg : plan.legs) {
            if (std::ranges::find(pkg.legs, leg.triple) == pkg.legs.end()) pkg.legs.push_back(leg.triple);
            d::add_runs_on(pkg, leg.triple, leg.runner, leg.runnerHosts);
            if (!leg.provides.empty())
                stated.provides[leg.files() + "/" + leg.artifact.filename().string()] = leg.provides;
        }
        pkg.legDeps = plan.legDeps;
        pkg.withoutPrebuilt.assign(plan.withoutPrebuilt.begin(), plan.withoutPrebuilt.end());
        for (auto const& leg : plan.legs)
            if (leg.dir != leg.triple && !std::ranges::contains(pkg.splitLegs, leg.triple))
                pkg.splitLegs.push_back(leg.triple);
        if (images) pkg.interface = { doc.interface->leg, doc.interface->completeOn, std::move(images->missing),
                                      std::move(images->leftOut) };
        for (auto const& rel : walk(plan.stagingRoot)) {
            const auto path = rel.generic_string();
            auto parts = rel.begin();
            if (path.starts_with("lib/") && std::distance(rel.begin(), rel.end()) > 2) {
                const auto triple = (++parts)->string();
                stated.leg[path] = triple;
                const bool description = path.find("/pkgconfig/") != std::string::npos
                                      || path.find("/cps/") != std::string::npos;
                stated.role[path] = description ? "metadata" : "library";
            } else if (path.starts_with("include") || path.starts_with("interface")) {
                stated.role[path] = "interface";
            } else {
                stated.role[path] = "metadata";
            }
        }
        if (auto r = d::describe(plan.stagingRoot, pkg, stated); !r)
            return std::unexpected(LibraryPackError{ r.error() });
    }
    // The sibling manifest every staged tree carries: a dispatched format's
    // artifact action names `${mcpp.stage_dir}`, and the engine makes that
    // manifest its implicit input so the edge is dirty when the staged set is.
    // A library tree is assembled, not resolved: no dependency closure is
    // walked for it, and the manifest says so rather than claiming it is empty.
    mcpp::pack::write_stage_manifest(plan.stagingRoot, ClosureStatus{
        .walked = false,
        .reason = "a library tree is assembled from the built library, its interface and metadata; mcpp pack walks no dependency closure for it",
    });

    if (!plan.writeArchive) return plan.stagingRoot;

    // ── archive ───────────────────────────────────────────────────────
    std::filesystem::create_directories(plan.archivePath.parent_path(), ec);
    if (plan.zip) {
        std::vector<zip::Entry> entries;
        const auto wrapper = plan.stagingRoot.filename().string();
        for (auto const& rel : walk(plan.stagingRoot)) {
            entries.push_back(zip::Entry{
                .name   = wrapper + "/" + rel.generic_string(),
                .source = plan.stagingRoot / rel,
            });
        }
        zip::WriteOptions zo;
        zo.deflate = plan.compression.algorithm != mcpp::pack::compress::Algorithm::None;
        if (plan.compression.algorithm == mcpp::pack::compress::Algorithm::Gzip) zo.level = plan.compression.level;
        if (auto r = zip::write(plan.archivePath, entries, zo); !r)
            return std::unexpected(LibraryPackError{ r.error() });
    } else {
        // Written by mcpp, as a program's tar is: the same bytes on every host.
        if (auto r = mcpp::pack::distribution::write_tar(plan.stagingRoot, plan.archivePath, plan.compression); !r)
            return std::unexpected(LibraryPackError{ r.error() });
    }
    return plan.archivePath;
}

} // namespace

std::expected<std::filesystem::path, LibraryPackError>
run_library_pack(const LibraryPackPlan& plan)
{
    auto out = write_package(plan);
    // The next pack that names this place (`-o`) would take a tree without its description for someone else's.
    std::error_code ec;
    if (!out) std::filesystem::remove_all(plan.stagingRoot, ec);
    return out;
}

} // namespace mcpp::pack

// The descriptions a library package carries for build systems other than mcpp (design
// 2026-11-27 §3.3.3, §3.12.2 one): per leg a pkg-config `.pc` and a CPS `.cps`, both from the
// facts the stage already holds, side by side under the leg's own directory. mcpp's own
// description is `mcpp-package.json` and the manifest; these two are renderings of the same facts,
// and nothing reads them back into the package.

namespace mcpp::pack {

namespace {

// The header directories the stage holds under `name`, in order.
std::vector<std::string> staged_header_dirs(const LibraryPackPlan& plan, std::string_view name) {
    std::vector<std::string> out;
    std::error_code ec;
    for (std::size_t i = 1;; ++i) {
        auto dir = i == 1 ? std::string(name) : std::format("{}-{}", name, i);
        if (!std::filesystem::is_directory(plan.stagingRoot / dir, ec)) return out;
        out.push_back(std::move(dir));
    }
}

// The interface macros of the first leg, each with its value; an undefined one
// is not given.
std::vector<std::pair<std::string, std::optional<std::string>>> definitions(const LibraryPackPlan& plan) {
    std::vector<std::pair<std::string, std::optional<std::string>>> out;
    if (plan.defines.empty()) return out;
    for (auto const& [name, def] : plan.defines.front()) {
        auto const& value = def.defaultValue;
        if (value.undefined) continue;
        out.emplace_back(name, value.integer ? std::format("{}{}", value.integerValue, def.suffix) : value.text);
    }
    return out;
}

// One leg's pkg-config description: everything from the package's own link intent, the prefix
// relative to the file itself.
std::string pc_text(const LibraryPackPlan& plan, const LibraryLeg& leg) {
    std::string requires_;
    for (auto const& d : leg.dependencies) requires_ += (requires_.empty() ? "" : ", ") + d.key;
    std::string libsPrivate;
    for (auto const& l : leg.systemLibs) libsPrivate += (libsPrivate.empty() ? "" : " ") + l;
    for (auto const& f : leg.frameworks) libsPrivate += (libsPrivate.empty() ? "-framework " : " -framework ") + f;
    // The header directories and macros the manifest gives.
    std::string cflags;
    for (auto const& dir : staged_header_dirs(plan, "include"))
        cflags += dir == "include" ? std::string(" -I${includedir}") : std::format(" -I${{prefix}}/{}", dir);
    for (auto const& dir : staged_header_dirs(plan, "include-after"))
        cflags += std::format(" -idirafter ${{prefix}}/{}", dir);
    for (auto const& [macro, value] : definitions(plan))
        cflags += value ? std::format(" -D{}={}", macro, *value) : std::format(" -D{}", macro);
    const auto file = leg.artifact.filename().string();
    const auto linked = leg.shared && leg.importLibrary.empty() && !mcpp::build::found_by_name(file, leg.linkName)
                      ? ":" + file : leg.linkName;
    // The file lies in `lib/<dir>/pkgconfig/`, two levels and one per segment
    // of the leg's directory below the package.
    std::string up = "/../..";
    for (auto const& part : std::filesystem::path(leg.dir)) { (void)part; up += "/.."; }
    return std::format(
        "# Written by mcpp pack. It describes the header interface of this leg;\n"
        "# `mcpp_abi` is the compatibility tag mcpp checks, which pkg-config does not.\n"
        "prefix=${{pcfiledir}}{}\n"
        "includedir=${{prefix}}/include\n"
        "libdir=${{prefix}}/lib/{}\n"
        "mcpp_abi={}\n\n"
        "Name: {}\n"
        "Description: {}\n"
        "{}"
        "Version: {}\n"
        "{}"
        "Cflags:{}\n"
        "Libs: -L${{libdir}} -l{}\n"
        "{}",
        up, leg.dir, leg.abiTag, package_identity(plan.namespace_, plan.packageName),
        mcpp::pack::distribution::description_line(plan.about.description, std::format(
            "{} {}, a library package written by mcpp pack", plan.packageName, plan.packageVersion)),
        plan.about.repo.empty() ? std::string{} : std::format("URL: {}\n", plan.about.repo), plan.packageVersion,
        requires_.empty() ? std::string{} : std::format("Requires.private: {}\n", requires_),
        cflags, linked, libsPrivate.empty() ? std::string{} : std::format("Libs.private: {}\n", libsPrivate));
}

// The lowest version a dependency's requirement admits, when CPS can state it: `1.2`, `^1.2`,
// `~1.2`, `>=1.2` and `=1.2` are `1.2`; a range or a wildcard states none.
std::string lower_bound_of(std::string_view req) {
    for (std::string_view op : {">=", "^", "~", "="})
        if (req.starts_with(op)) { req.remove_prefix(op.size()); break; }
    while (!req.empty() && req.front() == ' ') req.remove_prefix(1);
    if (req.empty() || !mcpp::cps::compare_versions(req, req)) return {};
    return std::string(req);
}

// One leg's CPS description: one component named after the package, its library under the leg's
// directory, the header interface, the dependencies as requirements on the components their own
// `.cps` names, and the platform of the leg in CPS's words. A package has no public macros, so it
// states no `definitions`.
mcpp::cps::Package cps_package(const LibraryPackPlan& plan, const LibraryLeg& leg) {
    namespace cps = mcpp::cps;
    const auto identity = package_identity(plan.namespace_, plan.packageName);
    cps::Package p;
    p.name = identity;
    p.version = plan.packageVersion;
    p.compatVersion = cps::compat_version_of(plan.packageVersion);
    p.cpsPath = std::format("@prefix@/lib/{}/cps/{}", leg.dir, identity);
    if (auto t = mcpp::toolchain::triple::parse(leg.triple)) {
        const auto* system = mcpp::toolchain::target::find_system(t->os);
        p.platform = cps::platform_of({t->arch, t->os, t->env,
                                       system ? std::string(system->uname) : std::string{}, leg.cxxStdlib});
    }
    if (!leg.abiTag.empty()) p.extensions["x_mcpp_abi"] = leg.abiTag;
    p.defaultComponents = {plan.packageName};

    cps::Component c;
    c.type = leg.shared ? "dylib" : "archive";
    auto& a = c.attributes;
    a.location = std::format("@prefix@/{}/{}", leg.files(), leg.artifact.filename().string());
    if (!leg.importLibrary.empty())
        a.linkLocation = std::format("@prefix@/{}/{}", leg.files(), leg.importLibrary.filename().string());
    for (auto const* name : {"include", "include-after"})
        for (auto const& dir : staged_header_dirs(plan, name)) a.includes["*"].push_back("@prefix@/" + dir);
    for (auto const& [macro, value] : definitions(plan)) a.definitions["*"][macro] = value;
    if (!leg.shared && leg.cxx) a.linkLanguages = {"cpp"};
    for (auto const& l : leg.systemLibs)
        if (l.starts_with("-l")) a.linkLibraries.push_back(l.substr(2));
        else a.linkFlags.push_back(l);
    // One word each: a reader that lists every flag once would keep one `-framework` of two.
    for (auto const& f : leg.frameworks) a.linkFlags.push_back("-Wl,-framework," + f);
    for (auto const& d : leg.dependencies) {
        p.requires_[d.key] = cps::Requirement{lower_bound_of(d.version), {d.name}};
        const auto ref = std::format("{}:{}", d.key, d.name);
        // A private dependency is the archive's to link and nobody's to compile against; a
        // shared library already holds what it links.
        if (!d.isPrivate) a.requires_.push_back(ref);
        else if (!leg.shared) a.linkRequires.push_back(ref);
    }
    p.components[plan.packageName] = std::move(c);
    return p;
}

std::expected<void, LibraryPackError> write_text(const std::filesystem::path& file, std::string_view text) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream os(file, std::ios::binary);
    os << text;
    if (!os) return std::unexpected(LibraryPackError{ std::format("cannot write '{}'", file.string()) });
    return {};
}

} // namespace

LinkNeeds link_needs(std::span<const std::string> words) {
    LinkNeeds out;
    const auto once = [](std::vector<std::string>& into, std::string word) {
        if (!std::ranges::contains(into, word)) into.push_back(std::move(word));
    };
    constexpr std::string_view linked = "-Wl,-framework,";
    for (std::size_t i = 0; i < words.size(); ++i) {
        auto const& word = words[i];
        // An option that takes the next word.
        const bool takes = i + 1 < words.size()
            && (word == "-framework" || word == "-weak_framework" || word == "-L" || word == "-Xlinker" || word == "-u");
        if (word == "-framework" && takes) once(out.frameworks, words[++i]);
        else if (word.starts_with(linked)) once(out.frameworks, word.substr(linked.size()));
        else if (word.size() > 2 && word.starts_with("-l") || word == "-pthread") once(out.libraries, word);
        else if (takes) once(out.others, std::format("{} {}", word, words[i + 1])), ++i;
        else once(out.others, word);
    }
    return out;
}

std::expected<void, LibraryPackError> write_descriptions(const LibraryPackPlan& plan) {
    const auto identity = package_identity(plan.namespace_, plan.packageName);
    const bool pc = std::ranges::contains(plan.descriptions, std::string("pkg-config"));
    const bool cps = std::ranges::contains(plan.descriptions, std::string("cps"));
    if (!pc && !cps) return {};
    std::error_code ec;
    if (staged_header_dirs(plan, "include").empty() && staged_header_dirs(plan, "include-after").empty()) {
        // A plugin is opened through the interface it states, and has none to compile against.
        const bool modules = !plan.interfaceSources.empty();
        if (modules || std::ranges::any_of(plan.legs, [](auto const& leg) { return leg.provides.empty(); }))
            mcpp::diag::note("pack/no-header-interface", std::format("{} publishes {}", identity, modules
                ? "a module interface and no header interface: no .pc or .cps is written, so a build system other than "
                  "mcpp has no description to read"
                : "neither headers nor a module: no .pc or .cps is written, and a program opens its library by name"));
    } else {
        // One description per leg, of the form a consumer links by default.
        for (auto const& leg : plan.legs) {
            if (leg.beside) continue;
            const auto dir = plan.stagingRoot / "lib" / leg.dir;
            auto r = pc ? write_text(dir / "pkgconfig" / (identity + ".pc"), pc_text(plan, leg))
                        : std::expected<void, LibraryPackError>{};
            if (r && cps)
                r = write_text(dir / "cps" / identity / (identity + ".cps"), mcpp::cps::write(cps_package(plan, leg)));
            if (!r) return r;
        }
    }
    std::vector<std::string> named;
    for (auto const& leg : plan.legs)
        for (auto const& d : leg.dependencies)
            if (!std::ranges::contains(named, d.key)) named.push_back(d.key);
    if (!plan.targetShared && !named.empty()) {
        std::string deps;
        for (auto const& dep : named) deps += (deps.empty() ? "" : ", ") + dep;
        mcpp::diag::note("pack/closure-not-in-package", std::format(
            "{} is a static library with dependencies ({}), which the package does not carry: a "
            "consumer outside mcpp needs their binaries and descriptions in its environment. A shared "
            "library, or these dependencies published as library packages, carry the closure",
            identity, deps));
    }
    return {};
}

} // namespace mcpp::pack
