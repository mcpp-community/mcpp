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

// One dependency as a leg states it: the key as its source writes it and the value
// of its `[dependencies]` line, in TOML.
struct PackageDependency {
    std::string key;
    std::string value;
    bool operator==(const PackageDependency&) const = default;
};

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
    // What this leg was built with: the dependencies a consumer of it resolves, and
    // their versions (`name@version`). What every leg has is written once. Path and
    // git dependencies are the caller's to drop: nobody downstream can resolve them.
    std::vector<PackageDependency> dependencies;
    std::vector<std::string>       builtWith;
};

struct PackageDoc {
    std::string namespace_;
    std::string name;
    std::string version;
    mcpp::manifest::PackageAbout about;        // as its source states it
    mcpp::manifest::PackageStatements stated;  // of its place in a graph
    // What it places beside a program: `from` below the package, `to` beside the program.
    std::vector<mcpp::manifest::DeployEntry> placed;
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

    std::string cxxRuntime;                    // empty = do not write the key
    std::vector<std::string> exportsModules;

    std::string targetName;
    bool        targetShared = false;

    std::vector<PackageLeg> legs;
    // The interface by which programs of a system use the images (SPEC-014 §6.1),
    // and the images it adds (package-relative), with their digests.
    std::optional<mcpp::manifest::Distribution::Interface> interface;
    std::vector<std::pair<std::string, std::string>>       interfaceImages;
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

// The manifests of library packages of one source, each with the name its input is called by, as the one
// manifest of the package that holds all their legs (SPEC-014 §4.6): a table of a leg is taken from the input
// that holds the leg, a table of the package is the same in every input, and what differs is refused by name.
// The order of the inputs changes nothing in the result.
std::expected<std::string, std::string>
merge_package_manifests(std::vector<std::pair<std::string, std::string>> inputs);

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

// What every one of the groups holds, in the order of the first.
template <class T>
std::vector<T> in_every(const std::vector<std::vector<T>>& groups) {
    std::vector<T> out;
    if (groups.empty()) return out;
    for (auto const& one : groups.front())
        if (std::ranges::all_of(groups, [&](auto const& g) { return std::ranges::contains(g, one); })
            && !std::ranges::contains(out, one))
            out.push_back(one);
    return out;
}

// A leg is its directory, and the dependencies are selected by its triple: two C++
// libraries of one triple have the same, since no condition on a layer selects a
// dependency. Each with what its legs have, in the order of the legs.
template <class T, class Key, class Of>
std::vector<std::pair<std::string, std::vector<T>>> by_leg(const PackageDoc& doc, Key&& key, Of&& of) {
    std::vector<std::pair<std::string, std::vector<T>>> out;
    for (auto const& leg : doc.legs) {
        const auto name = key(leg);
        auto at = std::ranges::find(out, name, [](auto const& g) { return g.first; });
        if (at == out.end()) at = out.insert(out.end(), {name, {}});
        for (auto const& one : of(leg))
            if (!std::ranges::contains(at->second, one)) at->second.push_back(one);
    }
    return out;
}

std::vector<std::pair<std::string, std::vector<std::string>>> built_with_by_leg(const PackageDoc& doc) {
    return by_leg<std::string>(doc, [](auto const& l) { return l.dir; }, [](auto const& l) { return l.builtWith; });
}

// The members of each group, for `in_every`.
template <class T>
std::vector<std::vector<T>> members(const std::vector<std::pair<std::string, std::vector<T>>>& groups) {
    std::vector<std::vector<T>> out;
    for (auto const& [_, one] : groups) out.push_back(one);
    return out;
}

// The directories the shared libraries of the legs `wanted` lie in.
template <class Wanted>
std::vector<std::string> search_dirs(const PackageDoc& doc, Wanted&& wanted) {
    std::vector<std::string> out;
    for (auto const& leg : doc.legs)
        if (leg.shared && wanted(leg)) out.push_back(std::format("lib/{}{}", leg.dir, leg.beside ? "/shared" : ""));
    return out;
}

// The files a package places beside a program, on one line, as every value of a generated manifest is.
std::string deploy_value(const std::vector<mcpp::manifest::DeployEntry>& placed) {
    std::string out;
    for (auto const& one : placed)
        out += std::format("{}{{ from = {}, to = {} }}", out.empty() ? "" : ", ",
                           mcpp::libs::toml::escape_string(one.from.generic_string()), mcpp::libs::toml::escape_string(one.to));
    return out.empty() ? out : "[" + out + "]";
}

// `[runtime]` of a package: where its shared libraries are found, and what it places beside a program.
std::string runtime_table(const std::vector<std::string>& searched, const std::string& deploy) {
    std::string out;
    if (!searched.empty()) out += std::format("runtime_search_dirs = [{}]\n", join_quoted(searched));
    if (!deploy.empty()) out += std::format("deploy = {}\n", deploy);
    return out.empty() ? out : "[runtime]\n" + out;
}

// The dependencies of every target in `[dependencies]`, and those of some in the
// table of each one's: tables a manifest has had since before library packages. The
// keys are as a manifest writes them.
using TargetDependencies = std::vector<std::pair<std::string, std::vector<PackageDependency>>>;
std::vector<std::string> dependency_tables(const TargetDependencies& targets) {
    const auto common = in_every(members(targets));
    std::vector<std::string> out;
    const auto table = [&](std::string_view header, const std::vector<PackageDependency>& deps, bool ofAll) {
        std::string lines;
        for (auto const& d : deps)
            if (ofAll || !std::ranges::contains(common, d)) lines += std::format("{} = {}\n", d.key, d.value);
        if (!lines.empty()) out.push_back(std::format("{}\n{}", header, lines));
    };
    table("[dependencies]", common, true);
    for (auto const& [selector, deps] : targets)
        table(std::format("[target.'{}'.dependencies]", selector), deps, false);
    return out;
}

void emit_dependencies(std::string& o, const PackageDoc& doc) {
    const auto targets = by_leg<PackageDependency>(doc,
        [](auto const& l) { return cfg_predicate_for(l.triple); },
        [](auto const& l) {
            auto deps = l.dependencies;
            for (auto& d : deps) d.key = dependency_key(d.key);
            return deps;
        });
    for (auto const& table : dependency_tables(targets)) o += table + "\n";
}

// `[distribution]` (SPEC-014 §4.9). An mcpp that does not know it ignores it.
void emit_distribution(std::string& o, const PackageDoc& doc) {
    o += "[distribution]\nformat        = 1\n";
    o += std::format("source        = {}\n", mcpp::libs::toml::escape_string(doc.source));
    if (!doc.sourceSha256.empty())
        o += std::format("source_sha256 = {}\n", mcpp::libs::toml::escape_string(doc.sourceSha256));
    o += std::format("features      = [{}]\n", join_quoted(doc.features));
    const auto builtWith = built_with_by_leg(doc);
    const auto common = in_every(members(builtWith));
    o += std::format("dependencies  = [{}]\n", join_quoted(common));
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
        std::vector<std::string> own;
        for (auto const& one : std::ranges::find(builtWith, dir, [](auto const& g) { return g.first; })->second)
            if (!std::ranges::contains(common, one)) own.push_back(one);
        if (!own.empty()) o += std::format("dependencies = [{}]\n", join_quoted(own));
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
    o += std::format("version   = {}\n", mcpp::libs::toml::escape_string(doc.version));
    for (auto const& [key, value] : {std::pair{"description", &doc.about.description}, {"license", &doc.about.license}, {"repo", &doc.about.repo}})
        if (!value->empty()) o += std::format("{:<9} = {}\n", key, mcpp::libs::toml::escape_string(*value));
    for (auto const& [key, value] : {std::pair{"provides", &doc.stated.provides}, {"exclusive", &doc.stated.exclusive},
                                     {"requires", &doc.stated.requires_}})
        if (!value->empty()) o += std::format("{:<9} = [{}]\n", key, join_quoted(*value));
    o += "\n";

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
        // Where a triple has two C++ libraries, their shared builds have one name in two
        // directories, and each leg states its own, which is searched first.
        std::vector<std::string> searched;
        if (!leg.cxxAbi.empty()) searched = search_dirs(doc, [&](auto const& l) { return l.dir == leg.dir; });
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
            if (!searched.empty()) o += std::format("runtime_search_dirs = [{}]\n", join_quoted(searched));
            o += "\n";
        } else if (!searched.empty()) {
            o += std::format("[target.'{}'.runtime]\nruntime_search_dirs = [{}]\n\n", selected, join_quoted(searched));
        }
    }
    // A shared library has to be FOUND at run time as well as linked, and the
    // two are different search paths — `link_library_dirs` is not rpath.
    if (const auto table = runtime_table(search_dirs(doc, [](auto const&) { return true; }), deploy_value(doc.placed));
        !table.empty())
        o += table + "\n";

    // ── dependencies ───────────────────────────────────────────────────
    //
    // A static archive does NOT carry its dependencies' code, so a consumer
    // that does not resolve them cannot link. Carrying the producer's
    // `[dependencies]` is what makes the package usable at all.
    emit_dependencies(o, doc);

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

// ─── the manifests of one package's legs, as one (SPEC-014 §4.6) ───────────

namespace {

// A table header and the lines under it. The emitter writes a blank line between tables only, and no value
// that spans lines, so a generated manifest splits on the lines that begin a table.
struct Block {
    std::string header, body;
    std::string text() const { return header + "\n" + body; }
};

struct Split {
    std::string        preamble;
    std::vector<Block> blocks;
};

Split split_manifest(std::string_view text) {
    Split out;
    std::istringstream in{std::string(text)};
    for (std::string line; std::getline(in, line);) {
        if (line.starts_with('[')) { out.blocks.push_back({line, {}}); continue; }
        if (line.empty()) continue;
        auto& into = out.blocks.empty() ? out.preamble : out.blocks.back().body;
        into += line + "\n";
    }
    return out;
}

// The string values of `key` among the lines of a block; a single string is one of them.
std::vector<std::string> values_of(const std::string& body, std::string_view key) {
    std::vector<std::string> out;
    auto doc = mcpp::libs::toml::parse(body);
    if (!doc) return out;
    if (auto one = doc->get_string(key)) out.push_back(*one);
    if (auto many = doc->get_string_array(key)) out = *many;
    return out;
}

// The leg directory `[distribution.legs."<dir>"]` names, and nothing for another header.
std::string leg_of_distribution(std::string_view header) {
    constexpr std::string_view kLegs = "[distribution.legs.\"";
    if (!header.starts_with(kLegs)) return {};
    header.remove_prefix(kLegs.size());
    return std::string(header.substr(0, header.find('"')));
}

// The predicate of `[target.'<predicate>'.<table>]`, and nothing for another header.
std::string predicate_of(std::string_view header, std::string_view table) {
    const auto end = std::format("'.{}]", table);
    if (!header.starts_with("[target.'") || !header.ends_with(end)) return {};
    return std::string(header.substr(9, header.size() - 9 - end.size()));
}

// The tables that describe the package itself: every input states each, with the same words.
bool of_the_package(std::string_view header) {
    return header == "[package]" || header == "[build]" || header == "[modules]"
        || header == "[distribution]" || header.starts_with("[targets.") || header.starts_with("[defines.");
}

std::string what_differs(std::string_view header) {
    if (header == "[package]") return "package";
    if (header == "[build]" || header == "[modules]") return "interface ([build] or [modules])";
    if (header == "[distribution]") return "source or features ([distribution])";
    if (header == "[distribution.interface]") return "interfaces for a program of a system ([distribution.interface])";
    return std::string(header);
}

// The value of the line `key = <value>` of a block, as it is written; empty where the block has none.
std::string line_of(const std::string& body, std::string_view key) {
    std::istringstream in{body};
    for (std::string line; std::getline(in, line);)
        if (const auto at = line.find('='); at != std::string::npos && line.substr(0, line.find_last_not_of(' ', at - 1) + 1) == key)
            return line.substr(line.find_first_not_of(' ', at + 1));
    return {};
}

struct Merged {
    // Blocks by key, each with the input it was taken from.
    std::map<std::string, std::pair<Block, std::string>> united;
    // The order the keys were first met in, for the tables whose order is the input's own.
    std::vector<std::string> order;
    std::set<std::string> runtimeDirs;
    // What the package places beside a program, and the input that said so first.
    std::optional<std::pair<std::string, std::string>> placed;

    std::expected<void, std::string> take(const std::string& key, const Block& block, const std::string& input,
                                          const std::string& what) {
        auto [at, added] = united.try_emplace(key, block, input);
        if (added) { order.push_back(key); return {}; }
        if (at->second.first.body == block.body) return {};
        return std::unexpected(std::format("--merge: {} and {} state different {}:\n{}{}", at->second.second,
                                           input, what, at->second.first.body, block.body));
    }
};

std::string key_of_artifact(const Block& block) {
    const auto role = values_of(block.body, "role"), path = values_of(block.body, "path");
    return std::format("artifact:{}:{}", role.empty() ? "" : role.front(), path.empty() ? "" : path.front());
}

std::expected<void, std::string> unite(Merged& merged, const Split& split, const std::string& input) {
    // Every leg places the same files: the package states them once.
    const auto runtime = std::ranges::find(split.blocks, "[runtime]", &Block::header);
    const auto placed = runtime == split.blocks.end() ? std::string() : line_of(runtime->body, "deploy");
    if (!merged.placed) merged.placed.emplace(placed, input);
    if (merged.placed->first != placed)
        return std::unexpected(std::format("--merge: {} and {} place different files beside a program ([runtime] deploy):\n"
                                           "{}\n{}", merged.placed->second, input, merged.placed->first, placed));
    for (auto const& block : split.blocks) {
        auto const& header = block.header;
        std::expected<void, std::string> taken;
        if (header == "[runtime]") {
            for (auto const& dir : values_of(block.body, "runtime_search_dirs")) merged.runtimeDirs.insert(dir);
            continue;
        }
        if (header.starts_with("[targets.")) {
            // A library is shared where every leg of it is (the rule of one pack): one that is not decides.
            auto found = merged.united.find(header);
            if (found == merged.united.end()) merged.take(header, block, input, {});
            else if (values_of(block.body, "kind") == std::vector<std::string>{"lib"}) found->second.first = block;
            continue;
        }
        if (header == "[[runtime.artifacts]]") {
            const auto path = values_of(block.body, "path");
            const bool library = !block.body.contains("\"interface");
            taken = merged.take(key_of_artifact(block), block, input,
                library ? std::format("facts of {}", path.empty() ? "a library" : path.front())
                        : std::format("interfaces ({})", path.empty() ? "" : path.front()));
        } else if (const auto leg = leg_of_distribution(header); !leg.empty()) {
            taken = merged.take(header, block, input, std::format("facts of the leg {}", leg));
        } else {
            taken = merged.take(header, block, input, what_differs(header));
        }
        if (!taken) return taken;
    }
    return {};
}

// The dependencies are each leg's own: taken out of an input's tables as what each of
// its targets and legs states in all, and written again for the legs of all inputs.
struct Dependencies {
    std::map<std::string, std::vector<PackageDependency>> targets;     // selector -> its lines
    std::map<std::string, std::vector<std::string>>       builtWith;   // leg dir  -> `name@version`
};

// The legs a manifest's link lines name: dir -> predicate.
void legs_of(const Block& block, std::map<std::string, std::string>& into) {
    const auto predicate = predicate_of(block.header, "build");
    if (predicate.empty()) return;
    for (auto const& word : values_of(block.body, "ldflags"))
        if (word.starts_with("-Llib/")) into[word.substr(6)] = predicate;
}

// A leg's predicate without the C++ library, which selects no dependency.
std::string target_selector(std::string predicate) {
    constexpr std::string_view kLibrary = ", c++-abi = \"";
    if (const auto at = predicate.find(kLibrary); at != std::string::npos)
        if (const auto end = predicate.find('"', at + kLibrary.size()); end != std::string::npos)
            predicate.erase(at, end + 1 - at);
    return predicate;
}

// BODY without its `dependencies` line, whose values go to OUT.
std::string without_versions(const std::string& body, std::vector<std::string>& out) {
    std::istringstream in{body};
    std::string kept;
    for (std::string line; std::getline(in, line);)
        if (line.starts_with("dependencies ")) out = values_of(line, "dependencies");
        else kept += line + "\n";
    return kept;
}

void dependency_lines(const std::string& body, std::vector<PackageDependency>& into) {
    std::istringstream in{body};
    for (std::string line; std::getline(in, line);)
        if (const auto at = line.find(" = "); at != std::string::npos)
            into.push_back({line.substr(0, at), line.substr(at + 3)});
}

std::expected<void, std::string> take_dependencies(Split& split, const std::string& input, Dependencies& into) {
    std::map<std::string, std::string> legs;
    std::map<std::string, std::vector<PackageDependency>> stated;   // "" for every target
    std::map<std::string, std::vector<std::string>> versions;       // "" for every leg
    for (auto& block : split.blocks) {
        legs_of(block, legs);
        if (block.header == "[dependencies]") dependency_lines(block.body, stated[""]);
        else if (const auto p = predicate_of(block.header, "dependencies"); !p.empty()) dependency_lines(block.body, stated[p]);
        else if (block.header == "[distribution]") block.body = without_versions(block.body, versions[""]);
        else if (const auto dir = leg_of_distribution(block.header); !dir.empty())
            block.body = without_versions(block.body, versions[dir]);
    }
    std::erase_if(split.blocks, [](Block const& b) {
        return b.header == "[dependencies]" || !predicate_of(b.header, "dependencies").empty();
    });
    // What two inputs state of one target or leg is the same set, or they are not of one package.
    const auto unite_set = [&](auto& all, const std::string& key, auto own, std::string_view what)
        -> std::expected<void, std::string> {
        auto [at, added] = all.try_emplace(key, own);
        if (added) return {};
        if (at->second.size() == own.size()
            && std::ranges::all_of(own, [&](auto const& x) { return std::ranges::contains(at->second, x); }))
            return {};
        return std::unexpected(std::format("--merge: {} states other {} of {} than an input before it", input,
                                           what, key));
    };
    for (auto const& [dir, predicate] : legs) {
        const auto selector = target_selector(predicate);
        auto deps = stated[""];
        deps.append_range(stated[selector]);
        if (auto r = unite_set(into.targets, selector, deps, "dependencies"); !r) return r;
        auto made = versions[""];
        made.append_range(versions[dir]);
        if (auto r = unite_set(into.builtWith, dir, made, "dependency versions"); !r) return r;
    }
    return {};
}

}  // namespace

std::expected<std::string, std::string>
merge_package_manifests(std::vector<std::pair<std::string, std::string>> inputs) {
    // The result depends on what the inputs hold, not on the order they are named in.
    std::ranges::sort(inputs, [](auto const& a, auto const& b) { return a.second < b.second; });
    std::vector<std::pair<Split, std::string>> splits;
    for (auto const& [input, text] : inputs) splits.emplace_back(split_manifest(text), input);

    Merged merged;
    Dependencies dependencies;
    for (auto& [split, input] : splits) {
        if (split.preamble != splits.front().first.preamble)
            return std::unexpected(std::format("--merge: {} and {} were written by different mcpp versions",
                                               splits.front().second, input));
        if (auto d = take_dependencies(split, input, dependencies); !d) return std::unexpected(d.error());
        if (auto u = unite(merged, split, input); !u) return std::unexpected(u.error());
    }
    for (auto const& key : merged.order) {
        if (!of_the_package(key)) continue;
        for (auto const& [split, input] : splits)
            if (!std::ranges::contains(split.blocks, key, &Block::header))
                return std::unexpected(std::format("--merge: {} states {} and {} does not: they describe "
                                                   "different packages", merged.united.at(key).second,
                                                   what_differs(key), input));
    }

    // The legs, by directory: the predicate of each leg's link line names the directory in `-Llib/<dir>`.
    std::map<std::string, std::string> legs;   // dir -> predicate
    for (auto const& key : merged.order)
        if (!predicate_of(key, "build").empty()) legs_of(merged.united.at(key).first, legs);
    TargetDependencies targets;
    std::vector<std::vector<std::string>> versions;
    for (auto const& [dir, predicate] : legs) {
        const auto selector = target_selector(predicate);
        if (!std::ranges::contains(targets, selector, [](auto const& t) { return t.first; }))
            targets.emplace_back(selector, dependencies.targets[selector]);
        versions.push_back(dependencies.builtWith[dir]);
    }
    const auto builtWith = in_every(versions);

    std::vector<std::string> out;
    std::set<std::string> written;
    auto put = [&](const std::string& key) {
        if (auto at = merged.united.find(key); at != merged.united.end() && written.insert(key).second)
            out.push_back(at->second.first.text());
    };
    auto put_each = [&](auto&& wanted) {
        for (auto const& key : merged.order)
            if (wanted(std::string_view(key))) put(key);
    };
    put("[package]");
    put("[build]");
    put("[modules]");
    put_each([](std::string_view k) { return k.starts_with("[targets."); });
    put_each([](std::string_view k) { return k.starts_with("[defines."); });
    for (auto const& [dir, predicate] : legs)
        put_each([&](std::string_view k) {
            return k.starts_with(std::format("[target.'{}'.defines.", predicate));
        });
    for (auto const& [dir, predicate] : legs) {
        put(std::format("[target.'{}'.build]", predicate));
        put(std::format("[target.'{}'.runtime]", predicate));
    }
    if (const auto table = runtime_table({merged.runtimeDirs.begin(), merged.runtimeDirs.end()},
                                         merged.placed ? merged.placed->first : std::string()); !table.empty())
        out.push_back(table);
    for (auto const& table : dependency_tables(targets)) out.push_back(table);
    // The libraries by path, then the interfaces by path, then the images in the order each input opens them.
    std::map<std::string, std::string> libraries, interfaces;
    std::vector<std::string> images;
    for (auto const& key : merged.order) {
        if (key.starts_with("artifact:interface-image:")) images.push_back(key);
        else if (key.starts_with("artifact:interface:")) interfaces[key] = key;
        else if (key.starts_with("artifact:")) libraries[key.substr(key.find(':', 9) + 1)] = key;
    }
    std::ranges::stable_sort(images, {}, [](const std::string& key) {
        return key.substr(0, key.rfind('/'));
    });
    for (auto const& [_, key] : libraries) put(key);
    for (auto const& [_, key] : interfaces) put(key);
    for (auto const& key : images) put(key);
    // The versions of every leg after the features, a leg's own after what built it.
    const auto with_versions = [&](const std::string& key, std::string_view after, std::string_view name,
                                   const std::vector<std::string>& list) {
        auto at = merged.united.find(key);
        if (at == merged.united.end()) return;
        auto& body = at->second.first.body;
        const auto line = body.starts_with(after) ? 0 : body.find(std::format("\n{}", after));
        const auto end = line == std::string::npos ? body.size() : body.find('\n', line + 1) + 1;
        body.insert(end, std::format("{} = [{}]\n", name, join_quoted(list)));
    };
    with_versions("[distribution]", "features", "dependencies ", builtWith);
    put("[distribution]");
    std::map<std::string, std::string> stated;   // dir -> header
    for (auto const& key : merged.order)
        if (const auto dir = leg_of_distribution(key); !dir.empty()) stated[dir] = key;
    for (auto const& [dir, key] : stated) {
        std::vector<std::string> own;
        for (auto const& one : dependencies.builtWith[dir])
            if (!std::ranges::contains(builtWith, one)) own.push_back(one);
        if (!own.empty()) with_versions(key, "built", "dependencies", own);
        put(key);
    }
    put("[distribution.interface]");
    // Every table is placed, or the merged manifest would say less than its inputs.
    for (auto const& key : merged.order)
        if (!written.contains(key))
            return std::unexpected(std::format("--merge: this mcpp does not know how to unite the table {} of "
                                               "{}", merged.united.at(key).first.header,
                                               merged.united.at(key).second));

    std::string text = splits.front().first.preamble + "\n";
    for (std::size_t i = 0; i < out.size(); ++i) text += (i ? "\n" : "") + out[i];
    return text;
}

} // namespace mcpp::pack
