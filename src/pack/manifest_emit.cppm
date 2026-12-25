// mcpp.pack.manifest_emit — the `mcpp.toml` that travels inside a library
// package.
//
// IT IS AN ORDINARY MANIFEST, AND THAT IS THE DESIGN
//
// Two earlier drafts of this format invented somewhere to put the packaging
// facts: first a sibling `MCPP-PACKAGE.toml`, then a `[distribution]` section.
// Both were deleted, because every fact already had a home:
//
//   what it is        where it goes                       already parsed by
//   ----------------- ----------------------------------- -----------------
//   the interface     [build] sources / include_dirs      yes
//   how to link it    [target.'cfg(...)'.build] ldflags   yes
//   its dependencies  [dependencies]                      yes
//   which modules     [modules] exports                   yes
//   the C++ runtime   [build] cxx_runtime                 yes
//   the artifacts     [[runtime.artifacts]]               yes
//
// So a consumer needs no new code path to USE one of these packages: mcpp's
// existing "the payload carries its own mcpp.toml" route (Form A) reads it,
// whether it arrives as a path dependency, a git dependency, a file, or an
// index tarball. And an mcpp too old to run the gate still BUILDS against the
// package, because none of the keys are new — it just does not check them.
// A new section would have been silently skipped instead, leaving no record
// at all; `[[runtime.artifacts]]` is a section old clients already write into
// `resolution.json`.
//
// WHAT IS EVIDENCE, AND WHY IT LOOKS LIKE THE REST
//
// `[[runtime.artifacts]]` carries `role`, `abi`, `digest`, `provenance` and
// `host_fingerprint` — the exact fields the gate needs, and documented as
// "optional evidence" since they were introduced. `provenance` starting with
// `mcpp-pack` is what MARKS a directory as a distribution package; nothing
// else needs to say so.
//
// Design: .agents/docs/2026-08-17-library-distribution-design.md §2.4.

export module mcpp.pack.manifest_emit;

import std;
import mcpp.manifest;

export namespace mcpp::pack {

// One target triple's worth of the package: the artifact built for it and the
// conditional block that selects it.
struct PackageLeg {
    std::string triple;        // canonical, e.g. "x86_64-linux-gnu"
    std::string dir;           // under lib/: the triple, or triple/<C++ library>
    bool        beside = false;   // the shared form beside the static one
    std::string cxxAbi;        // selected by `c++-abi`; empty: the triple has one
    std::string libFile;       // "libmathkit.a" — as it sits in lib/<dir>/ (`shared/x` beside)
    // The file a CONSUMER links. Same as libFile except for a PE shared library,
    // where the loader opens the `.dll` and the linker consumes the import
    // library beside it.
    std::string linkFile;
    std::string linkName;      // "mathkit" — the -l argument
    std::string abiTag;        // "x86_64-linux-gnu-gcc16-libstdcxx16-c++23"
    std::string digest;        // "sha256:…"
    std::string buildKey;      // cache_key::key_hex, or empty
    bool        shared = false;
    // What a consumer also links, and `[distribution.legs]` (SPEC-014 §4.9).
    std::vector<std::string> systemLibs;
    std::vector<std::string> frameworks;
    std::string              built;
    std::vector<std::string> ranges;
};

struct PackageDoc {
    std::string namespace_;
    std::string name;
    std::string version;
    std::string builtBy;                       // the version, "2026.8.17.1"

    // Package-relative, e.g. "interface/mathkit.cppm". Empty is legal and
    // meaningful: a header-only package compiles nothing, and the emitted
    // `sources = []` says exactly that (an omitted key would be filled with
    // the default glob and would sweep up whatever sits under src/).
    std::vector<std::string> interfaceFiles;
    // Module-interface extensions the PUBLISHED SET uses beyond the built-in
    // `.cppm` — emitted as `[build] module_extensions`.
    //
    // A function of what is in the package, not a copy of what the producer
    // declared: the packer publishes a computed subset, so the extensions it
    // needs are computed from that subset too. Without this the consumer is
    // handed `sources = ["interface/mathkit.ixx"]` and no way to know what an
    // `.ixx` is, which is the producer remembering to configure something the
    // package could state for itself.
    std::vector<std::string> moduleExtensions;
    std::vector<std::string> includeDirs;      // package-relative
    std::vector<std::string> includeDirsAfter;
    // The interface digest, per path an `interface` artifact names.
    std::vector<std::pair<std::string, std::string>> interfaceDigests;
    // The interface macros with the values each leg was built with, in the
    // legs' order.
    std::vector<std::vector<std::pair<std::string, mcpp::manifest::Manifest::AssignableDefine>>> defines;
    // What the package was made from (SPEC-014 §4.9).
    std::string              source;
    std::string              sourceSha256;
    std::vector<std::string> features;
    std::vector<std::string> builtWith;

    std::string cxxRuntime;                    // empty = do not write the key
    std::vector<std::string> exportsModules;

    std::string targetName;
    bool        targetShared = false;

    std::vector<PackageLeg> legs;
    // The interface by which programs of a system use the images (SPEC-014 §6.1),
    // and the images it adds (package-relative), with their digests.
    std::optional<mcpp::manifest::Distribution::Interface> interface;
    std::vector<std::pair<std::string, std::string>>       interfaceImages;
    // Raw `[dependencies]` keys as the producer wrote them, paired with the
    // version. Path/git deps are the caller's to drop — they are local-only
    // and cannot be resolved by anyone downstream.
    std::vector<std::pair<std::string, std::string>> dependencies;
};

// The cfg() predicate that selects exactly `triple`, and the C++ library
// `cxxAbi` where the package has several for it.
//
// NOT a bare `[target.'<triple>'.build]` key. A bare triple is only matched
// when the user passes `--target`; a plain `mcpp build` resolves the host and
// used to compare it against an empty string, so the section was silently
// inert. That is fixed (mcpp.build.prepare_inputs), but generating cfg() is
// still the right output: it is what the same statement means on every mcpp,
// including the ones already installed.
std::string cfg_predicate_for(std::string_view triple, std::string_view cxxAbi = {});

std::string emit_package_manifest(const PackageDoc& doc);

// The mcpp that wrote the library package whose manifest this is, by its first line, which
// `emit_package_manifest` writes: "# Generated by `mcpp pack` (mcpp <version>). Do not edit.", and
// "# Generated by `<version>`. Do not edit." before 2026.12.26.1. Nothing for every other manifest.
std::optional<std::string> packed_by(const std::filesystem::path& manifest);

// A dependency's key, its dots kept as the separators they are: `compat.cfg`
// is the namespace and the name, and `"compat.cfg"` the deprecated spelling.
std::string dependency_key(std::string_view key);

} // namespace mcpp::pack

module :private;

import mcpp.build.linked_files;
import mcpp.libs.toml;   // a generated manifest quotes its keys (mcpp#911 B1)

namespace mcpp::pack {

namespace {

std::string join_quoted(const std::vector<std::string>& v) {
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) out += ", ";
        out += mcpp::libs::toml::escape_string(v[i]);
    }
    return out;
}

// A macro's value as the manifest writes it; `false` is undefined.
std::string define_value(const mcpp::manifest::Manifest::AssignableDefine& def) {
    auto const& value = def.defaultValue;
    if (value.undefined) return "false";
    if (value.integer) return std::format("{}", value.integerValue);
    return mcpp::libs::toml::escape_string(value.text);
}

// The value fixed: another request is refused (SPEC-014 §4.8).
std::string define_bounds(const mcpp::manifest::Manifest::AssignableDefine& def) {
    auto const& value = def.defaultValue;
    std::string out = std::format("default = {}\n", define_value(def));
    if (value.integer && !value.undefined)
        out += std::format("min     = {0}\nmax     = {0}\n", value.integerValue);
    return out;
}

// The interface macros, and where a leg was built with another value, that
// leg's own.
void emit_defines(std::string& o, const PackageDoc& doc) {
    if (doc.defines.empty()) return;
    for (auto const& [name, def] : doc.defines.front()) {
        o += std::format("[defines.{}]\n", name);
        o += std::format("type    = \"{}\"\nscope   = \"interface\"\n", def.type);
        if (!def.suffix.empty()) o += std::format("suffix  = {}\n", mcpp::libs::toml::escape_string(def.suffix));
        if (def.type == "enum") {
            std::vector<std::string> values;
            for (auto const& leg : doc.defines)
                for (auto const& [other, built] : leg)
                    if (other == name && !built.defaultValue.undefined
                        && !std::ranges::contains(values, built.defaultValue.text))
                        values.push_back(built.defaultValue.text);
            o += std::format("values  = [{}]\n", join_quoted(values.empty() ? def.values : values));
        }
        o += define_bounds(def) + "\n";
    }
    for (std::size_t i = 1; i < doc.defines.size() && i < doc.legs.size(); ++i) {
        for (auto const& [name, def] : doc.defines[i]) {
            auto const& first = doc.defines.front();
            auto at = std::ranges::find(first, name, [](auto const& d) { return d.first; });
            if (at == first.end() || at->second.defaultValue == def.defaultValue) continue;
            o += std::format("[target.'{}'.defines.{}]\n{}\n",
                             cfg_predicate_for(doc.legs[i].triple, doc.legs[i].cxxAbi),
                             name, define_bounds(def));
        }
    }
}

// `[distribution]` (SPEC-014 §4.9). An mcpp that does not know it ignores it.
void emit_distribution(std::string& o, const PackageDoc& doc) {
    o += "[distribution]\nformat        = 1\n";
    o += std::format("source        = {}\n", mcpp::libs::toml::escape_string(doc.source));
    if (!doc.sourceSha256.empty())
        o += std::format("source_sha256 = {}\n", mcpp::libs::toml::escape_string(doc.sourceSha256));
    o += std::format("features      = [{}]\n", join_quoted(doc.features));
    o += std::format("dependencies  = [{}]\n", join_quoted(doc.builtWith));
    // A leg is its directory; its two forms are one leg.
    std::vector<std::string> dirs;
    for (auto const& leg : doc.legs)
        if (!std::ranges::contains(dirs, leg.dir)) dirs.push_back(leg.dir);
    for (auto const& dir : dirs) {
        std::string built;
        std::vector<std::string> ranges;
        for (auto const& leg : doc.legs) {
            if (leg.dir != dir) continue;
            built = leg.built;
            for (auto const& range : leg.ranges)
                if (!std::ranges::contains(ranges, range)) ranges.push_back(range);
        }
        o += std::format("\n[distribution.legs.{}]\n", mcpp::libs::toml::escape_string(dir));
        o += std::format("built    = {}\n", mcpp::libs::toml::escape_string(built));
        o += std::format("requires = [{}]\n", join_quoted(ranges));
    }
    if (!doc.interface) return;
    auto const& in = *doc.interface;
    auto list = [&](std::string_view key, const std::vector<std::string>& values) {
        if (!values.empty()) o += std::format("{:<12} = [{}]\n", key, join_quoted(values));
    };
    o += std::format("\n[distribution.interface]\nleg          = {}\n", mcpp::libs::toml::escape_string(in.leg));
    list("include_dirs", in.includeDirs);
    list("sources", in.sources);
    list("modules", in.modules);
    list("images", in.images);
    o += std::format("carrier      = {{ name = {}, version = {}, features = [{}] }}\n",
                     mcpp::libs::toml::escape_string(in.carrierName),
                     mcpp::libs::toml::escape_string(in.carrierVersion), join_quoted(in.carrierFeatures));
    o += std::format("complete_on  = [{}]\n", join_quoted(in.completeOn));
    list("compilers", in.compilers);
}

} // namespace

// A dependency's key, its dots kept as the separators they are: `compat.cfg`
// is the namespace and the name, and `"compat.cfg"` the deprecated spelling.
std::string dependency_key(std::string_view key) {
    std::string out;
    for (auto const part : std::views::split(key, '.')) {
        const std::string_view segment(part.begin(), part.end());
        const bool bare = !segment.empty() && std::ranges::all_of(segment, [](unsigned char c) {
            return std::isalnum(c) || c == '_' || c == '-';
        });
        if (!out.empty()) out += '.';
        out += bare ? std::string(segment) : mcpp::libs::toml::escape_string(segment);
    }
    return out;
}

std::string cfg_predicate_for(std::string_view triple, std::string_view cxxAbi) {
    // arch-os[-env]; the canonical spelling from mcpp.toolchain.triple.
    std::vector<std::string_view> seg;
    for (std::size_t i = 0; i <= triple.size(); ) {
        auto j = triple.find('-', i);
        if (j == std::string_view::npos) { seg.push_back(triple.substr(i)); break; }
        seg.push_back(triple.substr(i, j - i));
        i = j + 1;
    }
    if (seg.size() < 2) return std::format("cfg(arch = \"{}\")", triple);

    std::string p = std::format("cfg(all(arch = \"{}\", os = \"{}\"", seg[0], seg[1]);
    // env is named only when the triple names it. Writing `env = ""` would be
    // a constraint the triple did not make, and the evaluator has no spelling
    // for "unset" anyway.
    if (seg.size() >= 3 && !seg[2].empty())
        p += std::format(", env = \"{}\"", seg[2]);
    if (!cxxAbi.empty()) p += std::format(", c++-abi = \"{}\"", cxxAbi);
    p += "))";
    return p;
}

std::optional<std::string> packed_by(const std::filesystem::path& manifest) {
    std::ifstream in(manifest, std::ios::binary);
    std::string first;
    if (!in || !std::getline(in, first)) return std::nullopt;
    for (const auto [before, after] : {std::pair<std::string_view, std::string_view>{"# Generated by `mcpp pack` (mcpp ", "). Do not edit."},
                                       std::pair<std::string_view, std::string_view>{"# Generated by `", "`. Do not edit."}}) {
        const auto end = first.starts_with(before) ? first.find(after, before.size()) : std::string::npos;
        if (end != std::string::npos) return first.substr(before.size(), end - before.size());
    }
    return std::nullopt;
}

std::string emit_package_manifest(const PackageDoc& doc) {
    std::string o;
    o += std::format(
        "# Generated by `mcpp pack`{}. Do not edit.\n"
        "#\n"
        "# Editing anything under interface/ invalidates the digest recorded in\n"
        "# the `role = \"interface\"` artifact below, and mcpp refuses to build\n"
        "# against a package whose interface no longer matches its binaries.\n\n",
        doc.builtBy.empty() ? std::string{} : std::format(" (mcpp {})", doc.builtBy));

    o += "[package]\n";
    if (!doc.namespace_.empty()) o += std::format("namespace = {}\n", mcpp::libs::toml::escape_string(doc.namespace_));
    o += std::format("name      = {}\n", mcpp::libs::toml::escape_string(doc.name));
    o += std::format("version   = {}\n\n", mcpp::libs::toml::escape_string(doc.version));

    // ── the interface ──────────────────────────────────────────────────
    o += "[build]\n";
    o += std::format("sources      = [{}]\n", join_quoted(doc.interfaceFiles));
    // Emitted only when the published set actually uses one, so a `.cppm`
    // package's manifest is byte-identical to before. A package whose interface
    // is `.ixx` states that itself rather than requiring the consumer to have
    // guessed the producer's convention.
    if (!doc.moduleExtensions.empty())
        o += std::format("module_extensions = [{}]\n", join_quoted(doc.moduleExtensions));
    if (!doc.includeDirs.empty()) o += std::format("include_dirs = [{}]\n", join_quoted(doc.includeDirs));
    if (!doc.includeDirsAfter.empty())
        o += std::format("include_dirs_after = [{}]\n", join_quoted(doc.includeDirsAfter));
    if (!doc.cxxRuntime.empty())
        o += std::format("cxx_runtime  = {}\n", mcpp::libs::toml::escape_string(doc.cxxRuntime));
    o += "\n";

    if (!doc.exportsModules.empty()) {
        o += "[modules]\n";
        o += std::format("exports = [{}]\n\n", join_quoted(doc.exportsModules));
    }

    o += std::format("[targets.{}]\n", mcpp::libs::toml::escape_string(doc.targetName));
    o += std::format("kind = \"{}\"\n\n", doc.targetShared ? "shared" : "lib");

    emit_defines(o, doc);

    // ── how to link each leg ───────────────────────────────────────────
    // One block per leg: the form a consumer links by default. A shared form
    // beside it lies in the leg's `shared/`, which a consumer that asks for it
    // is pointed at.
    for (auto const& leg : doc.legs) {
        if (leg.beside) continue;
        const auto selected = cfg_predicate_for(leg.triple, leg.cxxAbi);
        o += std::format("[target.'{}'.build]\n", selected);
        // `-L<dir>` + `-l<name>`, on every target including PE.
        //
        // NAMING THE FILE BY PATH INSTEAD DOES NOT WORK, and it is worth
        // writing down because it looks strictly better. A bare path is the one
        // spelling every driver accepts (cl, clang, gcc, link.exe) and it names
        // the exact file rather than asking the linker to search. Measured: it
        // fails with `ld: cannot find lib/x86_64-windows-gnu/libmathkit.a`,
        // because ninja runs link commands with cwd = the OUTPUT dir and only
        // the include-family prefixes (`-I`, `-L`, …) get absolutized against
        // the package root by normalize_include_flags. A prefix-less token has
        // nothing to hook that on, and the manifest cannot carry an absolute
        // path without ceasing to be relocatable.
        //
        // `-l` resolves the right file on PE too: ld tries `libX.dll.a` before
        // `libX.a`, and lld-link/clang tries `X.lib` — which is exactly how
        // `import_library_for` names them. What was actually missing was the
        // import library being IN the package at all.
        //
        // Consequence to know: a consumer driven by NATIVE cl.exe cannot use
        // these flags (cl rejects `-L`). Recorded in docs/12 rather than papered
        // over — mcpp's own Windows default is clang, which takes them.
        //
        // `-Wl,-Bdynamic` is REQUIRED for a PE shared leg, and only there.
        // mcpp gives PE executables `-static` (the self-contained C++ runtime
        // contract: no libstdc++-6.dll beside the exe), and `-static` puts ld in
        // static-only mode, where it refuses an import library and reports
        // `cannot find -lmathkit / have you installed the static version of the
        // mathkit library?` — a message that names neither the DLL nor `-static`.
        // Switching to dynamic mode just before this `-l` fixes it; `-static`
        // arrives later on the line and still governs the runtime libraries
        // after it. Measured: without it the link fails, with it the program
        // links, deploys and runs.
        //
        // Only for env=gnu: an msvc-ABI shared leg cannot exist (make_plan
        // refuses it — MSVC exports nothing without dllexport), and lld-link
        // would not understand the flag if one did.
        const bool peGnuShared = leg.shared
            && leg.triple.find("windows-gnu") != std::string::npos;
        // A shared library that `-l<name>` does not find (`lib<name>.okso`) is
        // named by its file, in both forms.
        const bool byFile = leg.shared && leg.linkFile == leg.libFile
                         && !mcpp::build::found_by_name(leg.libFile, leg.linkName);
        o += std::format("ldflags = [\"-Llib/{}\", {}\"-l{}\"{}{}]\n\n",
                         leg.dir,
                         peGnuShared ? "\"-Wl,-Bdynamic\", " : "",
                         byFile ? ":" + leg.libFile : leg.linkName,
                         leg.systemLibs.empty() ? "" : ", ", join_quoted(leg.systemLibs));

        // …and, where it says the SAME thing, the dialect-neutral form. mcpp
        // renders these as `/LIBPATH:` + `<n>.lib` or `-L` + `-l<n>` from the
        // target, which is what lets a consumer driven by native `cl.exe` link
        // this package at all — cl rejects `-L`.
        //
        // BOTH are emitted, deliberately. An older mcpp reads only the ldflags
        // above and silently ignores this block (measured), so dropping the
        // ldflags would leave every older client with no link line at all. A
        // newer mcpp seeing this block drops that leg's library references and
        // uses these instead — see merge_conditional_config.
        //
        // NOT FOR A PE/MinGW SHARED LEG, and this was measured rather than
        // reasoned. That leg's line is `-L… -Wl,-Bdynamic -lmathkit`, and
        // `-Wl,-Bdynamic` only works IMMEDIATELY BEFORE the `-l` it enables:
        // mcpp gives PE executables `-static`, which leaves ld in static-only
        // mode where it refuses an import library. The neutral form has no way
        // to say "and switch link mode first", and rendering the two halves
        // through different slots separates the flag from its argument — e2e
        // 257 fails with `have you installed the static version of the mathkit
        // library?`. So that one leg keeps the spelling that works, and cl.exe
        // never sees it: a PE/GNU leg is not an MSVC-ABI leg.
        if (!peGnuShared) {
            o += std::format("[target.'{}'.runtime]\n", selected);
            o += std::format("link_library_dirs = [\"lib/{}\"]\n", leg.dir);
            // A newer mcpp takes every `-l` of this leg from here, the system's
            // libraries included.
            std::vector<std::string> libraries{ byFile ? std::format("lib/{}/{}", leg.dir, leg.libFile)
                                                       : leg.linkName };
            for (auto const& word : leg.systemLibs)
                if (word.starts_with("-l")) libraries.push_back(word.substr(2));
            o += std::format("libraries         = [{}]\n", join_quoted(libraries));
            if (!leg.frameworks.empty())
                o += std::format("frameworks        = [{}]\n", join_quoted(leg.frameworks));
            o += "\n";
        }
    }
    // A shared library has to be FOUND at run time as well as linked, and the
    // two are different search paths — `link_library_dirs` is not rpath.
    if (std::ranges::any_of(doc.legs, &PackageLeg::shared)) {
        o += "[runtime]\n";
        std::vector<std::string> dirs;
        for (auto const& leg : doc.legs)
            if (leg.shared) dirs.push_back(std::format("lib/{}{}", leg.dir, leg.beside ? "/shared" : ""));
        o += std::format("runtime_search_dirs = [{}]\n\n", join_quoted(dirs));
    }

    // ── dependencies ───────────────────────────────────────────────────
    //
    // A static archive does NOT carry its dependencies' code, so a consumer
    // that does not resolve them cannot link. Carrying the producer's
    // `[dependencies]` verbatim is what makes the package usable at all.
    if (!doc.dependencies.empty()) {
        o += "[dependencies]\n";
        for (auto const& [k, v] : doc.dependencies)
            o += std::format("{} = {}\n", dependency_key(k), mcpp::libs::toml::escape_string(v));
        o += "\n";
    }

    // ── evidence ───────────────────────────────────────────────────────
    for (auto const& leg : doc.legs) {
        o += "[[runtime.artifacts]]\n";
        o += std::format("role             = \"{}\"\n",
                         leg.shared ? "shared-library" : "static-library");
        o += std::format("path             = {}\n",
                         mcpp::libs::toml::escape_string(std::format("lib/{}/{}", leg.dir, leg.libFile)));
        o += std::format("provenance       = {}\n",
                         mcpp::libs::toml::escape_string(std::format("mcpp-pack {}", doc.builtBy)));
        if (!leg.abiTag.empty())   o += std::format("abi              = {}\n", mcpp::libs::toml::escape_string(leg.abiTag));
        if (!leg.digest.empty())   o += std::format("digest           = {}\n", mcpp::libs::toml::escape_string(leg.digest));
        if (!leg.buildKey.empty()) o += std::format("host_fingerprint = {}\n", mcpp::libs::toml::escape_string(leg.buildKey));
        o += "\n";
    }
    // One entry for each set, not one per file. What it defends against is
    // post-extraction editing, and "interface/ no longer matches" is already
    // actionable; per-file digests would add a line per file to a document
    // whose whole point is to stay readable.
    for (auto const& [path, digest] : doc.interfaceDigests) {
        o += "[[runtime.artifacts]]\n";
        o += "role       = \"interface\"\n";
        o += std::format("path       = {}\n", mcpp::libs::toml::escape_string(path));
        o += std::format("provenance = {}\n",
                         mcpp::libs::toml::escape_string(std::format("mcpp-pack {}", doc.builtBy)));
        o += std::format("digest     = {}\n\n", mcpp::libs::toml::escape_string(digest));
    }
    for (auto const& [path, digest] : doc.interfaceImages)
        o += std::format("[[runtime.artifacts]]\nrole       = \"interface-image\"\npath       = {}\n"
                         "provenance = {}\ndigest     = {}\n\n", mcpp::libs::toml::escape_string(path),
                         mcpp::libs::toml::escape_string(std::format("mcpp-pack {}", doc.builtBy)),
                         mcpp::libs::toml::escape_string(digest));
    emit_distribution(o, doc);
    return o;
}

} // namespace mcpp::pack
