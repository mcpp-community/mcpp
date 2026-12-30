// mcpp.pack.library_pipeline — everything `mcpp pack <target>` does when the
// named target is a library.
//
// The sibling of mcpp.pack.pipeline (which packs an application). They are
// separate files rather than one branch because they share almost nothing:
// an application bundle asks "what does this executable need at RUN time",
// a library package asks "what must a consumer compile, and what may it link".
//
// WHICH ONE RUNS IS NOT A FLAG. `[targets.<n>].kind` already says whether a
// target is a program or a library, so the command reads that answer instead
// of asking for it again — there is no `--lib`, and no `--artifact static`.
// A project that publishes both forms declares both targets, which is also
// what it must do for `mcpp build` to produce both.
//
// Design: .agents/docs/2026-08-17-library-distribution-design.md §2.

module;
// `stderr` / `fputs`: the packer prints the compiler's own diagnostics, and a
// build failure that arrives as three words is a build failure nobody can act
// on. This global module fragment was removed once as an unused `<cstdio>`;
// it has a use now.

export module mcpp.pack.library_pipeline;

import std;
import mcpp.diag;   // SPEC-008 W2 (#734 E6)
import mcpp.pack;

namespace mcpp::pack {

// `mcpp pack <target>` for a `kind = "lib"` / `"shared"` target.
//
// `triples` is the `--target` list; empty means "this host". Each entry gets
// its own prepare+build, so the artifacts really are the ones this run made —
// the packer never searches `target/` for something that looks right.
//
// `report`, when given, receives what `mcpp pack --message-format json` states
// (#649 E9): the package produced and the canonical triple of each leg.
export struct LibraryPackReport {
    // The first artifact, kept for callers written before a provider could
    // submit several. Every artifact is in `artifacts`.
    std::filesystem::path    artifact;
    std::vector<std::filesystem::path> artifacts;
    // The resolved container name: the built-in (`tar`, `zip`, `dir`) or the
    // provided format `--pkg-format` / `[pack] format` selected. Carried from
    // the pass that resolved it rather than re-read from the command line.
    std::string              format;
    std::vector<std::string> targets;
};

export int build_and_pack_library(const std::string& targetName,
                                  const std::vector<std::string>& triples,
                                  const mcpp::pack::Options& opts,
                                  LibraryPackReport* report = nullptr);

} // namespace mcpp::pack

module :private;

import mcpp.build.backend;
import mcpp.build.ninja;
import mcpp.build.plan;
import mcpp.build.prepare;
import mcpp.build.progress;
import mcpp.build.flags;      // profile_descriptor
import mcpp.manifest;
import mcpp.log;
import mcpp.modgraph.glob;     // try_narrow: a file's name as text
import mcpp.modgraph.graph;
import mcpp.modgraph.scanner;
import mcpp.invocation;    // a --toolchain stated for each leg's planning
import mcpp.pack.abi_tag;
import mcpp.pack.interface;
import mcpp.source_kind;
import mcpp.pack.library;
import mcpp.pack.library_interface;
import mcpp.pack.subject;
import mcpp.pack.compress;
import mcpp.pack.strip;
import mcpp.build.seal;
import mcpp.pack.stage_tree;
import mcpp.pack.dispatch;
import mcpp.fetcher.progress;
import mcpp.libs.toml;
import mcpp.toolchain.model;
import mcpp.toolchain.apple_sdk;   // the deployment target a leg requires
import mcpp.pack.digest;
import mcpp.pack.distribution;
import mcpp.toolchain.dialect;
import mcpp.toolchain.registry;
import mcpp.toolchain.triple;
import mcpp.ui;
import mcpp.version;

namespace mcpp::pack {

namespace {

// The lib-root's own unit.
//
// Both facts the packer needs come from here, and taking them from the SAME
// unit is the point: the module name (mcpp has not required it to match the
// package name since 0.0.10 — the author names the module, the scanner detects
// it) and the package name the scanner stamped on every unit. Recomputing the
// latter from the manifest would be a second derivation of a value the graph
// already carries, and the closure compares against it by string.
const mcpp::modgraph::SourceUnit* root_unit_of(const mcpp::modgraph::Graph& g,
                                               const std::filesystem::path& libRoot)
{
    std::error_code ec;
    for (auto const& u : g.units) {
        if (!u.provides) continue;
        if (std::filesystem::equivalent(u.path, libRoot, ec)) return &u;
    }
    return nullptr;
}

// Dependencies the package can honestly carry downstream: by version, and one
// reached by a path or a revision by the version stated beside it, as `mcpp
// publish` names it. A path or a revision itself addresses the PRODUCER's disk
// or a commit only they can resolve, so republishing it hands the consumer an
// address that means something else (or nothing) on their machine. A layer the
// platform supplied is not one of them either: the consumer's platform supplies
// it, and a package that named it made a second supplier of the layer (design
// 2026-12-25, M16).
//
// Another build system finds one by the name its own package has, and compiles
// the published interface with the modules of those in `imported`.
std::vector<mcpp::pack::LibraryDependency>
publishable_dependencies(const mcpp::build::BuildContext& ctx, const std::set<std::string>& imported)
{
    auto const& m = ctx.manifest;
    const auto quoted = [](std::string_view text) { return mcpp::libs::toml::escape_string(text); };
    std::vector<mcpp::pack::LibraryDependency> out;
    for (auto const& [k, v] : m.dependencies) {
        if (v.version.empty() || v.platformSupplied) continue;
        // The version alone, or the table that also states the features the build asked.
        std::string value = quoted(v.version);
        if (!v.features.empty() || !v.defaultFeatures) {
            std::string features;
            for (auto const& f : v.features) features += (features.empty() ? "" : ", ") + quoted(f);
            value = std::format("{{ version = {}{}{} }}", value,
                features.empty() ? std::string{} : std::format(", features = [{}]", features),
                v.defaultFeatures ? "" : ", default-features = false");
        }
        const auto at = ctx.published.packageOf.find(k);
        const auto package = at == ctx.published.packageOf.end() ? k : at->second;
        // A patched variant is `<name>+p<digest>` in the graph.
        out.push_back({ .key = k, .version = v.version, .value = std::move(value),
                        .identity = package.substr(0, package.find("+p")),
                        .name = v.shortName.empty() ? k : v.shortName, .isPrivate = v.visibility == "private",
                        .modules = imported.contains(package) });
    }
    return out;
}

// What a consumer lacks of the dependencies the package cannot name: the modules of
// one that the published interface imports, and the code of one that the library does
// not hold, which an archive never does and a shared library does not where it links
// the dependency as a library of its own. SAID holds those already named.
void report_unnamed(const mcpp::build::BuildContext& ctx, const std::set<std::string>& imported, bool archive,
                    std::set<std::string>& said) {
    for (auto const& [name, key, apart] : ctx.published.unnamed) {
        const bool modules = imported.contains(name);
        const bool code = apart || (archive && std::ranges::any_of(ctx.graph.units, [&](auto const& u) {
            return u.packageName == name; }));
        if ((!modules && !code) || !said.insert(name).second) continue;
        mcpp::diag::report(mcpp::diag::Severity::Warning, "pack/dependency-not-named",
            std::format("the package does not name {}, which this build reaches by a path or a revision", key),
            std::format("a consumer of the package lacks its {}", modules && code ? "modules and its code" : modules ? "modules" : "code"),
            "state beside it the version it is published under, { path = \"...\", version = \"...\" }");
    }
}

// What the build's package states of its place in a graph, with what its active features provide. A layer of the
// target is supplied by its platform or by a package of source: a library package supplies none.
mcpp::manifest::PackageStatements statements_of(const mcpp::build::BuildContext& ctx) {
    auto const& m = ctx.manifest;
    mcpp::manifest::PackageStatements out{ m.provides, m.exclusive, m.requires_ };
    for (auto const& feature : ctx.published.features)
        if (auto it = m.featureProvides.find(feature); it != m.featureProvides.end()) out.provides.append_range(it->second);
    std::erase_if(out.provides, [](auto const& name) { return name.starts_with("mcpp:"); });
    std::erase_if(out.exclusive, [&](auto const& name) { return !std::ranges::contains(out.provides, name); });
    for (auto* names : {&out.provides, &out.exclusive, &out.requires_}) {
        std::ranges::sort(*names);
        names->erase(std::ranges::unique(*names).begin(), names->end());
    }
    return out;
}

// What the build's package states and a library package has no place for, by its keys; and what of ALL, the
// statements of the legs before, this leg's OWN do not hold: a package states what each of its legs does.
std::set<std::string> not_carried(const mcpp::build::BuildContext& ctx, mcpp::manifest::PackageStatements& all,
                                  const mcpp::manifest::PackageStatements& own) {
    auto const& m = ctx.manifest;
    auto const& runtime = m.runtimeConfig;
    std::set<std::string> out;
    for (auto const& [stated, key] : std::initializer_list<std::pair<bool, std::string_view>>{
             { !runtime.dlopenLibs.empty(), "[runtime] dlopen_libs" },
             { !runtime.capabilities.empty(), "[runtime] capabilities" },
             { !runtime.requirements.empty(), "[runtime] requirements" },
             { !runtime.provides.empty(), "[runtime] provides" },
             { std::ranges::any_of(m.xlings.deps, [&](auto const& tool) {
                   return m.xlings.when_of(tool) == mcpp::manifest::ToolWhen::Run; }), "[xlings.dependencies] for a run" } })
        if (stated) out.emplace(key);
    for (auto const& feature : ctx.published.features)
        if (auto it = m.featureRequires.find(feature); it != m.featureRequires.end() && !it->second.empty())
            out.insert(std::format("[features.{}] requires", feature));
    const auto common = [&](std::vector<std::string>& into, const std::vector<std::string>& leg, std::string_view key) {
        for (auto const& name : into)
            if (!std::ranges::contains(leg, name)) out.insert(std::format("[package] {} \"{}\", which not every leg states", key, name));
        for (auto const& name : leg)
            if (!std::ranges::contains(into, name)) out.insert(std::format("[package] {} \"{}\", which not every leg states", key, name));
        std::erase_if(into, [&](auto const& name) { return !std::ranges::contains(leg, name); });
    };
    common(all.provides, own.provides, "provides");
    common(all.exclusive, own.exclusive, "exclusive");
    common(all.requires_, own.requires_, "requires");
    return out;
}

// The files a leg's build places beside a program, by where they lie there. The plan has read the same entries: an
// entry that selects nothing was refused by it.
std::vector<mcpp::manifest::DeployEntry> placed_by(const mcpp::build::BuildContext& ctx) {
    auto const& intent = ctx.manifest.runtimeConfig.linkIntent;
    auto entries = intent.deploy;
    for (auto const& file : intent.deployFiles) entries.push_back({file, ".", {}});
    std::vector<mcpp::manifest::DeployEntry> out;
    for (auto const& entry : entries)
        for (auto& one : mcpp::build::expand_deploy_entry(ctx.projectRoot, entry).value_or(std::vector<mcpp::manifest::DeployEntry>{})) {
            // A name without a spelling here was left out, and named, by the walk that expanded the entry.
            if (one.name.empty()) one.name = mcpp::modgraph::try_narrow(one.from.filename()).value_or(std::string());
            if (one.name.empty()) continue;
            one.from = one.from.is_absolute() ? one.from : ctx.projectRoot / one.from;
            if (!std::ranges::contains(out, std::pair{one.to, one.name}, [](auto const& e) { return std::pair{e.to, e.name}; }))
                out.push_back(std::move(one));
        }
    std::ranges::sort(out, {}, [](auto const& e) { return std::pair{e.to, e.name}; });
    return out;
}

// A package places what each of its legs does: ALL keeps the files OWN has too, with the same bytes. Whether one was
// left out.
bool keep_common(std::vector<mcpp::manifest::DeployEntry>& all, const std::vector<mcpp::manifest::DeployEntry>& own) {
    const auto held = [](std::vector<mcpp::manifest::DeployEntry> const& in, mcpp::manifest::DeployEntry const& one) {
        return std::ranges::any_of(in, [&](auto const& e) {
            return e.to == one.to && e.name == one.name
                && (e.from == one.from || mcpp::pack::file_digest(e.from) == mcpp::pack::file_digest(one.from));
        });
    };
    const bool more = std::ranges::any_of(own, [&](auto const& e) { return !held(all, e); });
    return std::erase_if(all, [&](auto const& e) { return !held(own, e); }) > 0 || more;
}

// One `deps` item of an index entry for each package: the one stated first.
void add_entry_dep(std::vector<std::string>& deps, std::string dep) {
    const auto name = [](std::string_view text) { return text.substr(0, text.find('@')); };
    if (std::ranges::none_of(deps, [&](auto const& have) { return name(have) == name(dep); }))
        deps.push_back(std::move(dep));
}

// What a leg needs installed beside it where no mcpp resolves it (SPEC-014
// §8.1): the C library's lower bounds, and the prebuilt package, at its own version
// where it compiles C++, of each dependency whose code the library does not hold or
// which the package's interface, where it publishes one, shows.
void entry_deps(const mcpp::build::BuildContext& ctx, const std::vector<std::string>& ranges, bool shared,
                bool interface, std::vector<std::string>& deps, std::set<std::string>& without) {
    for (std::string_view range : ranges) add_entry_dep(deps, mcpp::pack::distribution::package_for_range(range));
    for (auto const& dep : ctx.published.dependencies) {
        const bool held = shared && !dep.apart;
        if (held && (dep.isPrivate || !interface)) continue;
        if (dep.prebuilt.empty()) { without.insert(dep.name + "@" + dep.version); continue; }
        const auto at = dep.prebuilt.find('@');
        add_entry_dep(deps, dep.cxx || at == std::string::npos
            ? dep.prebuilt : std::format("{}@>={}", dep.prebuilt.substr(0, at), dep.prebuilt.substr(at + 1)));
    }
}

// What each published unit is, by the graph that found it.
std::vector<PublishedModule> modules_of(const InterfaceClosure& closure, const mcpp::modgraph::Graph& graph) {
    std::vector<PublishedModule> out;
    for (auto const& file : closure.published)
        for (auto const& u : graph.units)
            if (u.provides && u.written() == file) {
                out.push_back({"interface/" + file.filename().string(), u.provides->logicalName,
                               u.providesInterface.value_or(true)});
                break;
            }
    return out;
}

std::vector<std::filesystem::path> extras_of(const mcpp::manifest::Manifest& m,
                                             const std::filesystem::path& root)
{
    std::vector<std::filesystem::path> out;
    std::set<std::filesystem::path> seen;
    std::error_code ec;
    auto add = [&](const std::filesystem::path& file) {
        const auto normal = file.lexically_normal();
        if (std::filesystem::is_regular_file(normal, ec) && seen.insert(normal).second) out.push_back(normal);
    };
    for (auto const* name : { "README.md", "README" }) add(root / name);
    // `[pack].include` keeps the meaning it has for an application bundle:
    // EXTRA files to ship. It has never reached the interface or the headers,
    // and it must not start to — those two sets are computed, and letting a
    // glob trim them would give the same library a different public surface
    // depending on how it was delivered.
    for (auto const& glob : m.packConfig.include)
        for (auto const& hit : mcpp::modgraph::expand_glob(root, glob)) add(hit);
    std::ranges::sort(out);
    return out;
}

// One build's place in the package.
struct LegPlace {
    std::string triple;
    std::string cxxLibrary;   // `libstdc++`, `libc++`, ...: the layer's name
    std::string dir;          // under lib/
    std::string condition;    // the c++-abi it is selected by; empty when the triple has one
    bool        beside = false;
};

std::string cxx_library(const mcpp::build::BuildContext& c) {
    auto const& named = c.plan.targetSide.cxx.interfaceName;
    return named.empty() ? c.tc.stdlibId : named;
}

// The one whose C++ library is the older (else the compiler): what it builds
// links into more consumers.
const mcpp::build::BuildContext& lower_of(const mcpp::build::BuildContext& a, const mcpp::build::BuildContext& b) {
    auto parts = [](std::string_view v) {
        std::vector<int> out;
        for (std::size_t at = 0; at < v.size();) {
            const auto dot = std::min(v.find('.', at), v.size());
            int n = 0;
            std::from_chars(v.data() + at, v.data() + dot, n);
            out.push_back(n);
            at = dot + 1;
        }
        return out;
    };
    const auto x = parts(a.tc.stdlibVersion.empty() ? a.tc.version : a.tc.stdlibVersion);
    const auto y = parts(b.tc.stdlibVersion.empty() ? b.tc.version : b.tc.stdlibVersion);
    return y < x ? b : a;
}

// What of C++ a leg's consumer has to have as the leg was made with it (SPEC-014 §4.9).
struct CxxNeed {
    bool library   = false;   // the standard library: a type of it crosses the interface, or the link takes C++ objects
    bool interface = false;   // the language level: the interface is C++
};

CxxNeed cxx_need(const LibraryLeg& leg, bool publishesUnits, std::span<const std::filesystem::path> headers) {
    const bool interface = publishesUnits || (leg.cxx && names_cxx_library(headers));
    return { .library = interface || (leg.cxx && !leg.shared), .interface = interface };
}

// The ranges a leg requires of the toolchain and the system's version (SPEC-014
// §4.9); those of its C library are read from its image.
std::vector<std::string> toolchain_ranges(const mcpp::build::BuildContext& c, std::string_view triple,
                                          CxxNeed cxx) {
    std::vector<std::string> out;
    auto const& tc = c.tc;
    if (tc.compiler == mcpp::toolchain::CompilerId::MSVC)
        out.push_back("msvc >=" + mcpp::build::range_version(tc.version, 2));
    else if (cxx.library && !tc.stdlibId.empty())
        out.push_back(std::format("{} >={}", tc.stdlibId, mcpp::build::stdlib_range_version(tc)));
    // Which C run-time the objects name (`/MD', `/MT') is one fact of an image, whichever compiler made them.
    if (const auto crt = mcpp::build::program_msvc_crt_linkage(c.manifest, tc); !crt.empty())
        out.push_back(crt == "static" ? "msvc-crt ==mt" : "msvc-crt ==md");
    if (cxx.interface) out.push_back(std::format("c++ >={}", c.manifest.cppStandard.level));
    if (const auto least = mcpp::toolchain::apple::deployment_target_of(triple, c.manifest.buildConfig.macosDeploymentTarget);
        !least.empty())
        out.push_back(std::format("macos >={}", least));
    return out;
}

// Whether a build of this triple names versions in what it takes from its C
// library: an ELF system whose C library versions its symbols.
bool versions_symbols(std::string_view triple) {
    auto t = mcpp::toolchain::triple::parse(triple);
    return t && t->object_format() == mcpp::toolchain::triple::ObjectFormat::Elf && t->env != "musl";
}

// An archive may hold code that is not position independent, assembly most often:
// a program takes it and a shared library's link refuses it (measured: FFmpeg's
// x86 assembly in OpenCV, `R_X86_64_PC32 against symbol 'ff_pw_9'`). The link that
// is only read for its symbol versions binds its own names and accepts relocations
// in the text, so the archive's range is read whatever it holds.
void accept_any_relocation(mcpp::build::BuildPlan& plan) {
    const auto add = [](std::vector<std::string>& words) {
        words.push_back("-Wl,-Bsymbolic");
        words.push_back("-Wl,-z,notext");
    };
    add(plan.manifest.buildConfig.ldflags);
    for (auto& group : plan.linkGroups) add(group.ldflags);
}

// The image the build's link of `targetName` wrote: the output a sealing
// platform's link wrote before the seal, where there is one.
std::filesystem::path library_image(mcpp::build::BuildContext& c, std::string_view targetName) {
    for (auto const& lu : c.plan.linkUnits) {
        if (lu.targetName != targetName || lu.kind != mcpp::build::LinkUnit::SharedLibrary) continue;
        const auto unsealed = c.outputDir / mcpp::build::link_edge_output(c.plan, lu);
        std::error_code ec;
        return std::filesystem::exists(unsealed, ec) ? unsealed : c.outputDir / lu.output;
    }
    return {};
}

// The headers a leg publishes.
std::vector<std::filesystem::path> published_headers(const mcpp::build::BuildContext& c,
                                                     const std::vector<std::filesystem::path>& units) {
    auto dirs = c.published.includeDirs;
    dirs.insert(dirs.end(), c.published.includeDirsAfter.begin(), c.published.includeDirsAfter.end());
    std::vector<std::filesystem::path> files;
    for (auto const& dir : dirs)
        for (auto const& file : header_files(dir, c.projectRoot, units)) files.push_back(dir / file);
    return files;
}

// The package's translation units: those its interface publishes, and the others.
std::vector<std::filesystem::path> units_of(const InterfaceClosure& closure) {
    auto out = closure.published;
    out.insert(out.end(), closure.withheld.begin(), closure.withheld.end());
    return out;
}

// Whether the plan makes `targetName` an archive.
bool links_archive(const mcpp::build::BuildContext& c, std::string_view targetName) {
    return std::ranges::any_of(c.plan.linkUnits, [&](auto const& lu) {
        return lu.targetName == targetName && lu.kind == mcpp::build::LinkUnit::StaticLibrary; });
}

// The modules of the published units, each with its place in the package.
std::vector<std::pair<std::string, std::string>> published_modules(const mcpp::build::BuildContext& c,
                                                                   const InterfaceClosure& closure) {
    std::vector<std::pair<std::string, std::string>> out;
    for (auto const& unit : c.graph.units)
        if (unit.provides && std::ranges::contains(closure.published, unit.path))
            out.emplace_back(unit.provides->logicalName, "interface/" + unit.path.filename().string());
    return out;
}

// What a consumer's link takes of the system for the package: the words of its link, and the names `[runtime]
// libraries` and `frameworks` state, which the toolchain finds.
mcpp::pack::LinkNeeds needs_of(const mcpp::build::BuildContext& c) {
    auto out = mcpp::pack::link_needs(mcpp::manifest::flag_words(c.published.linkWords));
    auto const& intent = c.manifest.runtimeConfig.linkIntent;
    for (auto const& name : intent.libraries)
        if (name.find_first_of("/\\") == std::string::npos && !std::ranges::contains(out.libraries, "-l" + name))
            out.libraries.push_back("-l" + name);
    for (auto const& name : intent.frameworks)
        if (!std::ranges::contains(out.frameworks, name)) out.frameworks.push_back(name);
    return out;
}

} // namespace

int build_and_pack_library(const std::string& targetName,
                                  const std::vector<std::string>& triples,
                                  const mcpp::pack::Options& opts,
                                  LibraryPackReport* report)
{
    std::vector<std::string> legs = triples;
    if (legs.empty()) legs.push_back({});   // one leg, this host

    // EACH LEG'S BUILD IS STATED AS `mcpp build` STATES ONE (#753): its
    // packages' lines and the status row as it runs, and one `Finished` for
    // the legs together, after the last of them.
    const bool reporting = mcpp::build::progress::is_open();

    // A library's package is a tree, a tar, a zip, or a format a package
    // provides; a single file or a polyglot runs a program, and a library has
    // none.
    if (opts.format == mcpp::pack::Format::SingleFile) {
        const std::string_view flag = opts.polyglot ? "polyglot" : "single-file";
        mcpp::ui::error(std::format(
            "--pkg-format {} packs a program, and '{}' is a library.\n"
            "  use: --pkg-format tar | zip | dir, or a format a package provides", flag, targetName));
        return 2;
    }
    const bool dispatched = opts.format == mcpp::pack::Format::Dispatched;
    // `-o <directory>/`: the archive, or each product of a dispatched format,
    // lands below this directory under its own name, as a program's does. The
    // directory is created when the file is placed; a failed pass creates
    // nothing. A tree is the path itself.
    std::filesystem::path outputDir;
    if (opts.format != mcpp::pack::Format::Dir && !opts.output.empty()
        && mcpp::pack::output_names_directory(opts.output))
        outputDir = std::filesystem::path(opts.output);
    std::filesystem::path tree;
    if (opts.format == mcpp::pack::Format::Dir && !opts.output.empty()) {
        auto named = mcpp::pack::tree_output(opts.output);
        if (!named) {
            mcpp::ui::error(named.error());
            return 2;
        }
        tree = *named;
    }
    LibraryPackPlan plan;
    plan.builtBy      = std::string(mcpp::MCPP_VERSION);
    plan.writeArchive = opts.format == mcpp::pack::Format::Tar
                     || opts.format == mcpp::pack::Format::Zip;
    plan.compression  = opts.compression;

    InterfaceClosure closure;
    bool             haveClosure = false;
    std::set<std::string> unnamedSaid, notCarried, notLinked;
    bool             warnedUnshipped = false;   // #734 E6 W2, once per pack
    std::string      firstTriple;
    // `[package] platforms` — the support CLAIM, read once. Checked against the
    // legs after the loop; see there for why only two of the four comparisons
    // are printable.
    std::vector<std::string> declaredPlatforms;

    // EVERY LEG IS PLANNED, ONE AFTER ANOTHER, AND THEN BUILT AT ONCE
    // (mcpp.build.legs); each leg's artifact is then taken from its plan. A leg
    // is a target, a toolchain and a form (SPEC-014 §1.4).
    auto toolchains = opts.toolchains;
    for (auto it = toolchains.begin(); it != toolchains.end();)
        it = std::find(toolchains.begin(), it, *it) == it ? it + 1 : toolchains.erase(it);
    if (toolchains.empty()) toolchains.push_back({});
    auto forms = opts.libraryForms;
    std::ranges::sort(forms);   // static before shared
    const bool formsStated = !forms.empty();
    if (!formsStated) forms.push_back(mcpp::pack::Linkage::Unstated);

    // An index describes a package for each system: each leg is built as it is described for its target.
    std::map<std::string, PackSubject> subjects;
    if (opts.subject) subjects.emplace(opts.subject->target, *opts.subject);
    for (auto const& want : legs) {
        if (!opts.subject || subjects.contains(want)) continue;
        auto described = mcpp::pack::resolve_pack_subject(opts.subject->source, want);
        if (!described) { mcpp::ui::error(described.error()); return 1; }
        subjects.emplace(want, std::move(*described));
    }

    struct Wanted { std::string toolchain; mcpp::pack::Linkage form; mcpp::build::BuildOverrides overrides; };
    std::vector<Wanted> wanted;
    // The overrides of the single leg a dispatch pass runs for: a library of
    // several builds with a provided format is refused below, so that pass
    // prepares the same graph again with only the pack fields added, and no
    // value it needs is derived a second time.
    mcpp::build::BuildOverrides dispatchBase;
    mcpp::build::legs::Plan plannedLegs;
    for (auto const& toolchain : toolchains) {
        std::vector<mcpp::build::legs::Spec> specs;
        for (auto const& want : legs)
            for (auto form : forms) {
                mcpp::build::legs::Spec spec;
                auto& ov = spec.overrides;
                ov.target_triple = want;
                // A packaged artifact leaves this machine, so the fallback is
                // release rather than the interactive "dev". `[build]
                // default-profile` still decides when the project states one —
                // see resolve_profile_name.
                ov.profile          = opts.profile;
                ov.no_lto_in_archives = true;
                ov.profile_fallback = "release";
                ov.features         = opts.features;
                ov.library_package = true;
                if (form == mcpp::pack::Linkage::Shared) ov.shared_target = targetName;
                // `[pack] toolchains` is the package's choice for its legs; a
                // `--toolchain` is the command's, stated as for any build.
                if (!toolchain.empty() && !opts.toolchainsFromFlag) {
                    ov.toolchain  = toolchain;
                    ov.tool_chain = "[pack] toolchains";
                }
                if (opts.subject) mcpp::pack::apply_subject(subjects.at(want), ov);
                if (wanted.empty()) dispatchBase = ov;
                wanted.push_back({ toolchain, form, ov });
                specs.push_back(std::move(spec));
            }
        std::optional<mcpp::invocation::ScopedEnv> stated;
        if (!toolchain.empty() && opts.toolchainsFromFlag) stated.emplace("MCPP_TOOLCHAIN", toolchain);
        const auto before = plannedLegs.legs.size();
        auto group = mcpp::build::legs::plan(std::move(specs));
        if (!group) { mcpp::ui::error(group.error()); return 2; }
        for (auto& leg : group->legs) plannedLegs.legs.push_back(std::move(leg));
        // BOTH FORMS WHERE THE IMAGES SERVE PROGRAMS OF THE SYSTEMS TOO and the
        // package states none (SPEC-014 §1.1): a program of the target links
        // either, and one of a system uses the shared form through its
        // interface. A provided format takes the tree of one build.
        if (formsStated || dispatched) continue;
        specs.clear();
        for (std::size_t i = before; i < plannedLegs.legs.size(); ++i) {
            auto const& c = plannedLegs.legs[i].ctx;
            if (!serves_systems(c) || !links_archive(c, targetName)) continue;
            wanted[i].form = mcpp::pack::Linkage::Static;
            auto also = wanted[i];
            also.form = mcpp::pack::Linkage::Shared;
            also.overrides.shared_target = targetName;
            specs.push_back({ .overrides = also.overrides });
            wanted.push_back(std::move(also));
        }
        if (specs.empty()) continue;
        auto shared = mcpp::build::legs::plan(std::move(specs));
        if (!shared) { mcpp::ui::error(shared.error()); return 2; }
        for (auto& leg : shared->legs) plannedLegs.legs.push_back(std::move(leg));
    }
    auto* planned = &plannedLegs;
    // A dispatched format is checked against what the resolved graph declares
    // before anything is compiled, the same refusal `mcpp pack` gives a program.
    // The format set is the union over every leg's graph: a provider activated
    // only on the second leg still declares the format for the multi-leg plan.
    if (dispatched) {
        std::set<std::string> provided;
        for (auto const& leg : planned->legs)
            for (auto const& f : leg.ctx.plan.providedPackFormats)
                provided.insert(f);
        if (!provided.contains(opts.formatName)) {
            std::string avail;
            for (auto b : mcpp::pack::kBuiltinPackFormats)
                avail += (avail.empty() ? "" : ", ") + std::string(b);
            for (auto const& f : provided) {
                if (mcpp::pack::is_builtin_pack_format(f)) continue;
                avail += ", " + f;
            }
            mcpp::ui::error(std::format(
                "unknown --pkg-format '{}'.\n"
                "  available in this build: {}\n"
                "  A format past the built-in ones comes from a package in the "
                "resolved graph, which declares\n"
                "  it with `mcpp::provides_pack_format(\"<name>\")` in its build "
                "program. Add the package\n"
                "  that provides '{}' to [build-dependencies] and activate its "
                "feature.",
                opts.formatName, avail, opts.formatName));
            return 2;
        }
        // A provider receives ONE staged tree of one build. A library package of
        // several legs or forms stays available through the built-in containers,
        // and a provider format through one build selected by `--target`,
        // `--toolchain` and `--linkage`.
        if (planned->legs.size() > 1) {
            std::set<std::string> targets;
            for (auto const& leg : planned->legs) targets.insert(leg.ctx.tc.targetTriple);
            mcpp::ui::error(std::format(
                "--pkg-format {} cannot package library '{}' {}.\n"
                "  A package format provider consumes one staged tree of one build.\n"
                "  use: mcpp pack {} --target <triple>{} --pkg-format {}\n"
                "   or: mcpp pack {} --pkg-format tar | zip | dir",
                opts.formatName, targetName,
                targets.size() > 1 ? std::format("for {} targets", targets.size())
                                   : std::format("from {} builds", planned->legs.size()),
                targetName, targets.size() > 1 ? "" : " --linkage static", opts.formatName, targetName));
            return 2;
        }
    }
    // P5 (mcpp#797): a build plugin is distributed as source; its BMIs
    // are the build program's toolchain's and travel nowhere.
    if (auto const& first = planned->legs.front().ctx; first.buildPluginRoot) {
        mcpp::ui::error(std::format(
            "'{}' is a build plugin (its library imports mcpp.core) and is distributed as "
            "source: build programs compile it with their own toolchain. Publish it "
            "(`mcpp publish`) instead of packing it.", first.manifest.package.name));
        return 2;
    }
    // The target is named before anything is built: a name the package does
    // not have is refused as the package's, not after a build of every leg.
    {
        auto const& first = planned->legs.front().ctx;
        const auto& subject = first.workspaceMembers.size() == 1
            ? first.workspaceMembers.front().manifest : first.manifest;
        if (std::ranges::none_of(subject.targets, [&](auto const& t) { return t.name == targetName; })) {
            std::string names;
            for (auto const& t : subject.targets) names += std::format("{}{}", names.empty() ? "" : ", ", t.name);
            mcpp::ui::error(std::format("no target named '{}' in this package{}{}",
                                        targetName, names.empty() ? "" : "; available: ", names));
            return 2;
        }
    }
    // ── the legs, and their directories ────────────────────────────────
    // A leg's directory under lib/ is its triple, and its triple and C++
    // library where the package has several for one triple (SPEC-014 §4.8);
    // the shared form written beside the static one lies in its `shared/`.
    std::vector<LegPlace> places;
    {
        std::map<std::string, std::set<std::string>> libraries;   // per triple
        std::map<std::string, std::size_t> seen;                 // triple, C++ library, form
        for (std::size_t i = 0; i < planned->legs.size(); ++i) {
            auto const& c = planned->legs[i].ctx;
            LegPlace place{ .triple = mcpp::build::target_name(c), .cxxLibrary = cxx_library(c) };
            const auto key = std::format("{} {} {}", place.triple, place.cxxLibrary, int(wanted[i].form));
            if (auto [it, anew] = seen.try_emplace(key, i); !anew) {
                auto const& first = planned->legs[it->second].ctx;
                auto const& lower = lower_of(first, c);
                mcpp::ui::error(std::format(
                    "{} and {} build '{}' for {} against {}, and a consumer's build cannot choose between "
                    "the two libraries.\n"
                    "  use: one of them; {} makes the library that more builds accept",
                    first.tc.label(), c.tc.label(), targetName, place.triple, place.cxxLibrary, lower.tc.label()));
                return 2;
            }
            libraries[place.triple].insert(place.cxxLibrary);
            if (wanted[i].form == mcpp::pack::Linkage::Static) {
                const auto& subject = c.workspaceMembers.size() == 1
                    ? c.workspaceMembers.front().manifest : c.manifest;
                if (std::ranges::any_of(subject.targets, [&](auto const& t) {
                        return t.name == targetName && t.kind == mcpp::manifest::Target::SharedLibrary; })) {
                    mcpp::ui::error(std::format("'{}' is a shared library (`kind = \"shared\"`), which has no "
                                                "static form.\n  use: --linkage shared", targetName));
                    return 2;
                }
            }
            places.push_back(std::move(place));
        }
        for (std::size_t i = 0; i < places.size(); ++i) {
            auto& place = places[i];
            place.dir = place.triple;
            if (libraries[place.triple].size() > 1) {
                place.dir += "/" + stdlib_token(place.cxxLibrary);
                place.condition = place.cxxLibrary;
            }
            // The archive of the same target and C++ library, where there is one.
            for (std::size_t j = 0; j < places.size() && wanted[i].form == mcpp::pack::Linkage::Shared; ++j)
                place.beside = place.beside || (wanted[j].form == mcpp::pack::Linkage::Static
                    && places[j].triple == place.triple && places[j].cxxLibrary == place.cxxLibrary);
        }
    }
    const auto buildLeg = [&](mcpp::build::BuildContext& c) {
        auto be = mcpp::build::make_ninja_backend();
        mcpp::build::BuildOptions bo;
        if (auto br = be->build(c.plan, bo); !br) {
            // The compiler's own output, not just "build failed". `mcpp
            // build` has always printed this; `mcpp pack` dropped it, so a
            // failure inside the packer's build arrived as three words and
            // CI logs had nothing to go on.
            mcpp::build::report_failed_drive(br.error());
            return 1;
        }
        mcpp::build::populate_dependency_cache(c);
        if (!mcpp::build::place_products(c)) return 1;
        if (reporting)
            mcpp::build::progress::finished(
                c.profile, mcpp::build::profile_descriptor(c.plan.manifest.buildConfig));
        return 0;
    };
    {
        std::vector<mcpp::build::BuildContext*> contexts;
        for (auto& l : planned->legs) contexts.push_back(&l.ctx);
        mcpp::build::progress::programs_done();
        auto built = mcpp::build::legs::build(contexts, buildLeg);
        if (int r = mcpp::build::legs::first_failure(built)) return r;
    }

    // ── the C library ranges ───────────────────────────────────────────
    // Read from the shared form of each target and C++ library (SPEC-014 §4.9):
    // the one written, or one linked for this and not published, which stands
    // for the archive and is read by the names it takes. The two forms are one
    // leg, with one range.
    std::map<std::pair<std::string, std::string>, std::vector<std::string>> cRanges;
    for (std::size_t i = 0; i < places.size(); ++i) {
        const auto key = std::pair{places[i].triple, places[i].cxxLibrary};
        if (cRanges.contains(key) || !versions_symbols(places[i].triple)) continue;
        auto shared = i;
        for (std::size_t j = 0; j < places.size(); ++j)
            if (places[j].triple == key.first && places[j].cxxLibrary == key.second
                && wanted[j].form == mcpp::pack::Linkage::Shared) shared = j;
        std::expected<std::filesystem::path, std::string> image = library_image(planned->legs[shared].ctx, targetName);
        std::optional<mcpp::build::legs::Plan> probe;
        if (wanted[shared].form != mcpp::pack::Linkage::Shared && image->empty()) {
            mcpp::build::legs::Spec spec;
            spec.overrides = wanted[shared].overrides;
            spec.overrides.shared_target = targetName;
            std::optional<mcpp::invocation::ScopedEnv> stated;
            if (!wanted[shared].toolchain.empty() && opts.toolchainsFromFlag)
                stated.emplace("MCPP_TOOLCHAIN", wanted[shared].toolchain);
            if (auto group = mcpp::build::legs::plan({std::move(spec)}); !group) image = std::unexpected(group.error());
            else {
                probe = std::move(*group);
                accept_any_relocation(probe->legs.front().ctx.plan);
                if (buildLeg(probe->legs.front().ctx) != 0)
                    image = std::unexpected(std::string("its shared form does not link"));
                else
                    image = library_image(probe->legs.front().ctx, targetName);
            }
        }
        std::expected<std::vector<std::string>, std::string> ranges = std::unexpected(std::string("it has no image"));
        auto const& linked = probe ? probe->legs.front().ctx : planned->legs[shared].ctx;
        std::vector<std::filesystem::path> platform;
        if (links_archive(planned->legs[shared].ctx, targetName)) platform = mcpp::pack::platform_library_dirs(linked.tc);
        if (image && !image->empty()) ranges = mcpp::pack::version_ranges(*image, linked.suppliedLibraries, platform);
        else if (!image) ranges = std::unexpected(image.error());
        if (!ranges) {
            mcpp::diag::degraded("pack/requires", std::format(
                "no C library range is read for {} against {}: {}", key.first, key.second, ranges.error()),
                "the package states no lower bound of the C library, and a machine with an older one is not refused",
                "pack both forms with --linkage static,shared to see the link's error");
            cRanges[key] = {};
        } else {
            cRanges[key] = std::move(*ranges);
        }
    }
    std::string firstHeaders;
    bool        publishesHeaders = false;
    LibraryInterfaceInputs images{ .projectRoot = opts.subject ? opts.subject->base
                                                               : planned->legs.front().ctx.projectRoot };

    for (std::size_t legIndex = 0; legIndex < planned->legs.size(); ++legIndex) {
        auto* ctx = &planned->legs[legIndex].ctx;
        auto const& place = places[legIndex];
        // ── the target, and what its kind means here ──────────────────
        // In a workspace plan the package is its one selected member
        // (workspace design 2026-09-29 §15).
        const auto& subject = ctx->workspaceMembers.size() == 1
            ? ctx->workspaceMembers.front().manifest : ctx->manifest;
        const mcpp::manifest::Target* target = nullptr;
        for (auto const& t : subject.targets)
            if (t.name == targetName) { target = &t; break; }
        if (!target) {
            std::string names;
            for (auto const& t : subject.targets) {
                if (!names.empty()) names += ", ";
                names += t.name;
            }
            mcpp::ui::error(std::format(
                "no target named '{}' in this package{}{}",
                targetName, names.empty() ? "" : "; available: ", names));
            return 2;
        }
        const bool shared = target->kind == mcpp::manifest::Target::SharedLibrary;

        const auto triple = place.triple;

        // ── the artifact, FROM THE PLAN ───────────────────────────────
        //
        // Never a glob over `target/`: that directory holds one subtree per
        // fingerprint, and picking one by name or by mtime silently selects a
        // stale binary. The link unit knows its own output.
        // Everything below reads the package being packed.
        const auto kept = *target;
        mcpp::build::focus_on_member(*ctx);
        target = &kept;
        auto leg = linked_leg(*ctx, targetName, triple);
        if (!leg) {
            mcpp::ui::error(std::format(
                "target '{}' produced no library artifact for {}", targetName, triple));
            return 1;
        }

        // ── the interface closure ─────────────────────────────────────
        // PROBING form: the convention is `src/<tail>.<module-interface-ext>`, and
        // which extension that is belongs to the project. A package whose
        // interfaces are `.ixx` used to resolve to a `src/<tail>.cppm` that does
        // not exist, and the packer then published nothing and tagged the
        // result as a C surface — both silently.
        auto libRoot = ctx->projectRoot
                     / mcpp::manifest::resolve_lib_root_path(ctx->manifest, ctx->projectRoot);
        std::error_code ec;
        InterfaceClosure here;
        std::string qualifiedPackage;
        if (std::filesystem::is_regular_file(libRoot, ec)) {
            auto const* rootUnit = root_unit_of(ctx->graph, libRoot);
            if (!rootUnit) {
                mcpp::ui::error(std::format(
                    "'{}' is the lib root but provides no module interface",
                    libRoot.string()));
                return 1;
            }
            qualifiedPackage = rootUnit->packageName;
            auto c = interface_closure(ctx->graph, qualifiedPackage,
                                       rootUnit->provides->logicalName);
            if (!c) { mcpp::ui::error(c.error()); return 1; }
            here = std::move(*c);
        }
        // else: a header-only package. `sources = []` in the emitted manifest
        // says so explicitly, which is a thing a manifest can say now.

        // #734 E6 (SPEC-008): every unit of this package that is not shipped is
        // withheld, and the report says so -- including when there is no
        // interface root, where the closure is empty and the report used to
        // read "(nothing)" over a package that exported modules. An exported
        // primary module that is not shipped is named (W2): a consumer of the
        // packed form cannot import it. A warning, not an error: a library may
        // implement itself in modules and publish only headers on purpose, and
        // only the author can say which it is.
        {
            std::set<std::filesystem::path> shipped(here.published.begin(), here.published.end());
            std::set<std::filesystem::path> held(here.withheld.begin(), here.withheld.end());
            std::vector<std::string> unshipped;
            const auto proj = ctx->projectRoot.lexically_normal();
            for (auto const& u : ctx->graph.units) {
                const auto rel = u.path.lexically_normal().lexically_relative(proj);
                if (rel.empty()) continue;
                const auto head = rel.begin()->string();
                if (head == ".." || head == "target") continue;   // another package, or generated
                if (shipped.contains(u.path)) continue;
                if (held.insert(u.path).second) here.withheld.push_back(u.path);
                if (u.provides && u.providesInterface.value_or(false)
                    && u.provides->logicalName.find(':') == std::string::npos)
                    unshipped.push_back(u.provides->logicalName);
            }
            if (!unshipped.empty() && !warnedUnshipped) {
                warnedUnshipped = true;
                std::string names;
                for (auto const& n : unshipped) {
                    if (!names.empty()) names += ", ";
                    names += n;
                }
                mcpp::diag::report(
                    mcpp::diag::Severity::Warning, "pack/interface",
                    std::format("the package exports module{} {} that the packed form "
                                "does not ship", unshipped.size() == 1 ? "" : "s", names),
                    "a consumer of the packed form cannot import "
                        + std::string(unshipped.size() == 1 ? "it" : "them"),
                    here.published.empty()
                        ? "add an interface root that re-exports the public modules "
                          "(`export import`), or set [lib].path; a library that "
                          "publishes headers only can ignore this"
                        : "re-export it from the interface root with `export import`, "
                          "or keep it internal on purpose");
            }
        }

        if (!here.unresolvedImports.empty()) {
            std::string list;
            for (auto const& m : here.unresolvedImports) {
                if (!list.empty()) list += ", ";
                list += m;
            }
            mcpp::ui::error(std::format(
                "the published interface imports {}, which no unit of the package provides.\n"
                "  A consumer compiling the published interface would fail with\n"
                "  \"failed to read compiled module\". Publish the unit (an `export module`\n"
                "  partition), depend on the package that provides it, or keep the import out\n"
                "  of the interface's purview.",
                list));
            return 1;
        }

        // Publishing an implementation partition is legal — the consumer cannot
        // build the interface's BMI without it — but for a closed-source
        // library it is the one thing nobody wants by accident, and nothing in
        // the source looks unusual: `import :detail;` reads like any other
        // import. So say it, with the file named.
        for (auto const& p : here.publishedImplementationPartitions) {
            mcpp::diag::warning("pack", std::format(
                "{} is an implementation partition, and the published interface "
                "reaches it — so its SOURCE is being published.\n"
                "  A consumer compiling the interface cannot produce a BMI "
                "without it. If that source should stay private, move what the "
                "interface needs into an `export module` partition and keep the "
                "rest out of the interface's purview.",
                p.filename().string()));
        }

        // The same disclosure, one step worse: mcpp does not know which kind of
        // partition it just published. A `[scan_overrides."<glob>"]` entry names
        // the modules a file provides and has nowhere to say whether the
        // declaration carries `export`, and a P1689 scanner may omit
        // `is-interface`. The author is the only one who can answer, so ask them
        // rather than guessing — the guess used to be "interface", which is the
        // one that says nothing.
        for (auto const& p : here.publishedUndeterminedPartitions) {
            mcpp::diag::warning("pack", std::format(
                "{} provides a module PARTITION and mcpp cannot tell which kind: "
                "the unit is declared in `[scan_overrides]`, which has nowhere to "
                "say whether the declaration carries `export`, or a P1689 scanner "
                "omitted `is-interface`.\n"
                "  Its SOURCE is being published either way. If the declaration "
                "has no `export` and that source should stay private, keep it out "
                "of the published interface's purview.",
                p.filename().string()));
        }

        const auto units = units_of(here);
        const auto imported = here.importedPackages;
        if (!haveClosure) {
            closure           = std::move(here);
            haveClosure       = true;
            firstTriple       = triple;
            plan.projectRoot  = ctx->projectRoot;
            plan.namespace_   = ctx->manifest.package.namespace_;
            plan.packageName  = ctx->manifest.package.name;
            plan.packageVersion = ctx->manifest.package.version;
            plan.about          = ctx->manifest.package.about();
            plan.stated         = statements_of(*ctx);
            plan.placed         = placed_by(*ctx);
            plan.targetName   = targetName;
            plan.cxxRuntime   = ctx->manifest.buildConfig.cxxRuntime;
            declaredPlatforms = ctx->manifest.package.platforms;
            if (ctx->manifest.packConfig.descriptions)
                plan.descriptions = *ctx->manifest.packConfig.descriptions;
            // A tree named by path: what the description says, and what an
            // index entry cannot supply.
            if (!ctx->tc.localRoot.empty())
                plan.builtWithTree = std::format("{} ({})", ctx->tc.localRoot.generic_string(), ctx->tc.label());
            plan.extras       = extras_of(ctx->manifest, ctx->projectRoot);
            // The package's license files follow SPEC-014 §4.5.1: its own
            // `[package] license_files` (or the default set) under
            // `share/licenses/<package>/`, with the same missing report.
            plan.licensePatterns = ctx->manifest.package.licenseFiles.value_or(
                mcpp::manifest::default_license_files());
            plan.licenseFilesDeclared = ctx->manifest.package.licenseFiles.has_value();
            // Read from the FIRST leg's manifest, like every other package-wide
            // fact here: one package, one answer. A `[pack] strip` that differed
            // per target would describe two packages.
            plan.strip        = mcpp::pack::resolve_strip(opts, ctx->manifest.packConfig);
            plan.debugDir     = mcpp::pack::resolve_debug_dir(
                                    opts, ctx->manifest.packConfig,
                                    opts.subject ? opts.subject->base : ctx->projectRoot);
            plan.interfaceSources = closure.published;
            plan.interfaceModules = modules_of(closure, ctx->graph);
            plan.cxxLevel     = ctx->manifest.cppStandard.level;
            plan.profile      = ctx->profile;
            plan.includeDirs      = ctx->published.includeDirs;
            plan.includeDirsAfter = ctx->published.includeDirsAfter;
            plan.units            = units;
            // `--from` states the index's identity and digest; a project's own pack
            // states what its manifest names.
            plan.source = opts.subject
                ? opts.subject->source
                : std::format("{}@{}", mcpp::pack::package_identity(plan.namespace_, plan.packageName),
                              plan.packageVersion);
            if (opts.subject) plan.sourceSha256 = opts.subject->sha256;
            plan.features = ctx->published.features;
            for (auto const& u : ctx->graph.units)
                if (u.provides && u.provides->logicalName.find(':') == std::string::npos
                    && u.packageName == qualifiedPackage && u.kind != mcpp::SourceKind::PrebuiltInterface)
                    plan.exportsModules.push_back(u.provides->logicalName);
            std::ranges::sort(plan.exportsModules);
            plan.exportsModules.erase(
                std::ranges::unique(plan.exportsModules).begin(), plan.exportsModules.end());
        } else if (closure.published != here.published) {
            // One package, one `sources` list. If a conditional source glob
            // makes the INTERFACE differ per target, the package cannot
            // describe itself, and quietly publishing the first leg's answer
            // would ship an interface that does not match some of the binaries.
            mcpp::ui::error(std::format(
                "the published interface differs between {} and {}.\n"
                "  A package has one `sources` list, so its interface must be the same\n"
                "  for every target it ships. Move the per-target difference behind\n"
                "  the implementation, or publish one package per target.",
                firstTriple, triple));
            return 1;
        }

        // ── the tag ───────────────────────────────────────────────────
        //
        // A package whose interface is only headers publishes the shorter tag, which names the
        // libc ABI alone: an mcpp before 2026.12.26.1 reads the tag and nothing else, and takes
        // such a package under any compiler. What the leg needs of C++ is in its ranges below.
        const auto headerFiles = published_headers(*ctx, units);
        const bool cxxSurface = !closure.published.empty();
        auto tag = cxxSurface
            ? cxx_surface_tag(ctx->tc, triple, ctx->manifest.cppStandard.level)
            : c_surface_tag(triple);

        leg->abiTag     = tag.str();
        leg->dir        = place.dir;
        leg->beside     = place.beside;
        leg->cxxAbi     = place.condition;
        auto needs      = needs_of(*ctx);
        leg->systemLibs = std::move(needs.libraries);
        leg->frameworks = std::move(needs.frameworks);
        notLinked.insert_range(needs.others);
        leg->built      = ctx->tc.label().substr(0, ctx->tc.label().find(" ("));
        leg->ranges     = toolchain_ranges(*ctx, triple, cxx_need(*leg, cxxSurface, headerFiles));
        if (auto t = mcpp::toolchain::triple::parse(triple); t && t->loader_supplies_os()) {
            auto const& platform = ctx->plan.platform;
            if (!platform.fields.runner.cmd.empty())
                leg->runner = std::filesystem::path(platform.fields.runner.cmd.front()).stem().string();
            leg->runnerHosts = platform.fields.runner.hosts;
            auto said = shared ? mcpp::pack::said_of_artifact(platform, leg->artifact) : std::string{};
            if (!said) {
                mcpp::ui::error(std::format("what {} offers to a program that opens it cannot be read: {}",
                                            leg->artifact.filename().string(), said.error()));
                return 1;
            }
            leg->provides = mcpp::pack::distribution::interfaces_stated(*said);
        }
        report_unnamed(*ctx, imported, !shared, unnamedSaid);
        notCarried.merge(not_carried(*ctx, plan.stated, statements_of(*ctx)));
        if (keep_common(plan.placed, placed_by(*ctx))) notCarried.insert("a file of [runtime] deploy, which not every leg places");
        leg->dependencies = publishable_dependencies(*ctx, imported);
        for (auto const& d : leg->dependencies) {
            auto at = ctx->resolvedVersions.find(d.key);
            leg->builtWith.push_back(std::format("{}@{}", d.key,
                at != ctx->resolvedVersions.end() ? at->second : d.version));
        }
        const auto artifact = leg->artifact;
        plan.legs.push_back(std::move(*leg));
        if (shared && serves_systems(*ctx))
            images.images.emplace(legIndex, ImageLeg{ ctx, wanted[legIndex].overrides,
                                                      opts.toolchainsFromFlag ? wanted[legIndex].toolchain : "" });
        for (auto const& range : cRanges[{place.triple, place.cxxLibrary}]) plan.legs.back().ranges.push_back(range);
        publishesHeaders = !headerFiles.empty();
        entry_deps(*ctx, cRanges[{place.triple, place.cxxLibrary}], shared, publishesHeaders || !closure.published.empty(),
                   plan.legDeps[triple], plan.withoutPrebuilt);
        plan.defines.push_back(ctx->published.defines);
        // One package, one set of headers, as one interface.
        if (auto headers = interface_set_digest(headerFiles); legIndex == 0) firstHeaders = std::move(headers);
        else if (headers != firstHeaders) {
            mcpp::ui::error(std::format(
                "the public headers differ between {} and {}.\n"
                "  A package has one set of header directories for every leg. Move the difference behind "
                "the implementation or into macros, or publish one package per target.", firstTriple, triple));
            return 1;
        }
        // A shared leg's run-time lower bounds, as an index entry's `deps`
        // states them; the C++ run-time a NEEDED libstdc++ is takes the
        // builder's GCC major as its floor.
        if (shared) {
            const auto cxxRuntime = ctx->tc.compiler == mcpp::toolchain::CompilerId::GCC && !ctx->tc.version.empty()
                ? std::format("xim:gcc-runtime@>={}", ctx->tc.version.substr(0, ctx->tc.version.find('.')))
                : std::string{};
            for (auto& dep : mcpp::pack::shared_library_floors(artifact, cxxRuntime))
                add_entry_dep(plan.legDeps[triple], std::move(dep));
        }
        mcpp::ui::status("Packed leg", std::format("{}{}  [{}]", place.dir, place.beside ? "/shared" : "",
                                                   tag.str()));
    }
    const auto listed = [](const std::set<std::string>& names) {
        std::string out;
        for (auto const& name : names) out += (out.empty() ? "" : "; ") + name;
        return out;
    };
    if (!notLinked.empty())
        mcpp::diag::report(mcpp::diag::Severity::Warning, "pack/statement-not-carried",
            std::format("the package does not carry these words of {}'s link: {}", plan.packageName, listed(notLinked)),
            "a program that links the package is linked without them",
            "a system library is carried as `-l<name>`, a framework as `-framework <name>`");
    if (!notCarried.empty()) {
        const auto named = listed(notCarried);
        mcpp::diag::report(mcpp::diag::Severity::Warning, "pack/statement-not-carried",
            std::format("the package does not carry what {} states in {}", plan.packageName, named),
            "a project that names the package itself is not given it; one that takes the package by "
            "`try-prebuilt` has it from the source's index entry",
            "a consumer of the package states it for itself");
    }
    // The package's library is shared when every one of its legs is; the
    // archive beside a shared form is what a consumer links by default.
    plan.targetShared = std::ranges::all_of(plan.legs, [](auto const& l) { return l.shared; });

    // ── does the package cover what it claims? ─────────────────────────
    //
    // `[package] platforms` is a support claim, and `mcpp pack` is where it
    // first becomes checkable: the legs in this package are the platforms it can
    // actually serve. Two of the four comparisons are worth printing, and
    // printing the other two would make the check worse than absent —
    //
    //   packed, not declared   always actionable: either the claim is stale, or
    //                          this package now ships a binary for a platform
    //                          nobody said it supports.
    //   declared, not packed   actionable ONLY IF THIS HOST COULD HAVE BUILT IT.
    //                          The normal flow is one `mcpp pack` per platform in
    //                          CI, so a Linux runner producing no macos leg is
    //                          not an omission — it is every single run, and a
    //                          warning that fires on every run is one nobody
    //                          reads. `host_can_serve` is the same function that
    //                          decides which `--target` values are accepted at
    //                          all, so the warning can only ever name something
    //                          the author is able to do on this machine.
    if (!declaredPlatforms.empty()) {
        auto joined = [&] {
            std::string s;
            for (auto const& p : declaredPlatforms) { if (!s.empty()) s += ", "; s += p; }
            return s;
        }();

        // A leg's platform is `platform_name`, not the triple's `os`: an
        // Android leg is `linux` by `os` and would otherwise satisfy a
        // `linux` claim it does not serve.
        std::set<std::string> packedOs;
        for (auto const& leg : plan.legs) {
            if (auto t = mcpp::toolchain::triple::parse(leg.triple))
                packedOs.insert(mcpp::toolchain::triple::platform_name(*t));
        }

        for (auto const& os : packedOs) {
            if (std::ranges::find(declaredPlatforms, os) != declaredPlatforms.end()) continue;
            mcpp::diag::warning("pack", std::format(
                "this package ships a {} binary, and `[package] platforms` does "
                "not list {} (it lists: {}).\n"
                "  Add it if the support is real; drop the leg if it is not. As "
                "it stands the manifest disclaims a platform the package serves.",
                os, os, joined));
        }

        // Could this host have built a leg for `platform` at all? Ask every
        // row the engine has whose platform name is `platform`, through the
        // same `host_can_serve` that decides which `--target` values are
        // accepted. The rows are enumerated rather than spelled here, so a
        // row added to `kKnownTargets` is covered by this check on the day it
        // lands; the earlier hand-written list of three platforms is why
        // `ios`, `android` and `emscripten` could never be claimed.
        auto servable_here = [](std::string_view platform) {
            for (auto const& row : mcpp::toolchain::triple::known_targets()) {
                auto t = mcpp::toolchain::triple::parse(std::string(row.canonical));
                if (!t) continue;
                if (mcpp::toolchain::triple::platform_name(*t) != platform) continue;
                if (mcpp::toolchain::host_can_serve(*t)) return true;
            }
            return false;
        };

        for (auto const& want : declaredPlatforms) {
            if (packedOs.contains(want)) continue;
            if (!servable_here(want)) continue;   // not this host's job to fix
            mcpp::diag::warning("pack", std::format(
                "`[package] platforms` claims {}, and this host can build for it, "
                "but no {} leg was packed.\n"
                "  Consumers on {} will resolve this package and find no artifact "
                "for their target. Add `--target <{}-triple>`, or publish a "
                "separate package from a {} runner.",
                want, want, want, want, want));
        }
    }

    // ── where it lands ────────────────────────────────────────────────
    // The container: as stated, else a zip for a Windows leg and a tar
    // elsewhere, as a program's is.
    const bool oneLeg = std::ranges::all_of(plan.legs, [&](auto const& l) { return l.dir == plan.legs[0].dir; });
    const bool zip = opts.format == mcpp::pack::Format::Zip
                  || (!opts.formatStated && oneLeg
                      && plan.legs[0].triple.find("windows") != std::string::npos);
    auto dirName = oneLeg
        ? std::format("{}-{}-{}", plan.packageName, plan.packageVersion, plan.legs[0].abiTag)
        : std::format("{}-{}", plan.packageName, plan.packageVersion);
    plan.zip         = zip;
    const std::string packedFormat =
        opts.format == mcpp::pack::Format::Dispatched ? opts.formatName
        : opts.format == mcpp::pack::Format::Dir ? std::string("dir")
        : opts.format == mcpp::pack::Format::Zip ? std::string("zip")
        : zip ? std::string("zip") : std::string("tar");
    // A zip deflates or stores, as a program's does (SPEC-014 §5.1): a zstd or
    // xz the command stated is refused, the project's default left aside.
    if (zip && (plan.compression.algorithm == mcpp::pack::compress::Algorithm::Zstd
                || plan.compression.algorithm == mcpp::pack::compress::Algorithm::Xz)) {
        if (opts.compressionFromFlag) {
            mcpp::ui::error(std::format(
                "'{}' is packed as a zip, whose members are deflated or stored; --compress {} is a "
                "tar's.\n  use: --pkg-format tar --compress {}, or --compress gzip | none", targetName,
                mcpp::pack::compress::name(plan.compression.algorithm),
                mcpp::pack::compress::name(plan.compression.algorithm)));
            return 2;
        }
        plan.compression = {};
    }
    // `dist / <absolute>` is the absolute path; a bare name is one in `target/dist`.
    // Of `--from`, the project's: nothing is written into the package's directory.
    const auto outputRoot = opts.subject ? opts.subject->base : plan.projectRoot;
    plan.stagingRoot = outputRoot / "target" / "dist" / (tree.empty() ? std::filesystem::path(dirName) : tree);
    plan.archivePath = (outputDir.empty() || dispatched ? outputRoot / "target" / "dist" : outputDir)
                     / (dirName + (zip ? std::string(".zip")
                                       : std::string(mcpp::pack::compress::tar_extension(
                                             plan.compression.algorithm))));
    if (!opts.output.empty() && outputDir.empty()) {
        auto o = std::filesystem::path(opts.output);
        plan.archivePath = o.has_parent_path() ? o
                         : outputRoot / "target" / "dist" / o;
        // The archive's one directory is named after it, as a program's is: an index entry
        // installs the directory named after the archive.
        const auto top = mcpp::pack::distribution::archive_directory(o);
        if (plan.writeArchive && !dispatched && top != o.filename().string()
            && !top.empty() && top != "." && top != "..")
            plan.stagingRoot = outputRoot / "target" / "dist" / top;
    }

    // ── say what travels, and what does not ───────────────────────────
    //
    // Both lists, always. "What you are publishing" is only half of what the
    // author of a closed-source library needs to see before uploading.
    {
        std::string pub, held;
        for (auto const& p : closure.published) {
            if (!pub.empty()) pub += ", ";
            pub += p.filename().string();
        }
        for (auto const& p : closure.withheld) {
            if (!held.empty()) held += ", ";
            held += p.filename().string();
        }
        mcpp::ui::status("Interface", !pub.empty() ? pub : publishesHeaders ? "(headers only)" : "(none)");
        mcpp::ui::status("Withheld",  held.empty() ? "(nothing)" : held);
    }

    if (!images.images.empty()) {
        images.modules = published_modules(*images.images.begin()->second.ctx, closure);
        images.scratch = outputRoot / "target" / "pack-interface" / dirName;
        images.build   = buildLeg;
        plan.interface = [&] { return make_library_interface(plan, images); };
    }
    auto out = run_library_pack(plan);
    if (!out) { mcpp::ui::error(out.error().message); return 1; }
    std::error_code ec;
    const auto pathCtx = mcpp::fetcher::make_path_ctx(nullptr, outputRoot);
    if (!dispatched) {
        mcpp::ui::status("Packed", mcpp::ui::shorten_path(*out, pathCtx));
        // What the binary holds for: a tree named by path is the consumer's too.
        if (!plan.builtWithTree.empty())
            mcpp::diag::note("pack/built-with-a-tree", std::format(
                "{} was built with the toolchain at {}: it holds for consumers that build with the same "
                "toolchain, and `mcpp emit xpkg` describes no such package", plan.packageName, plan.builtWithTree));
        if (report) {
            report->artifact = std::filesystem::absolute(*out, ec).lexically_normal();
            report->artifacts.push_back(report->artifact);
            report->format = packedFormat;
            for (auto const& leg : plan.legs) report->targets.push_back(leg.triple);
        }
        return 0;
    }

    // ── the dispatch pass ────────────────────────────────────────────
    //
    // The tree is staged and described above. The provider's action is
    // planned only now, because it consumes `${mcpp.stage_dir}`, and the
    // graph is prepared a second time with the packed stage stated -- the
    // same two-pass shape a program's pack uses.
    const auto preexistingArtifacts = artifact_identities(planned->legs.front().ctx.plan.actions);

    auto dispatchOv = std::move(dispatchBase);
    dispatchOv.pack_format = opts.formatName;
    dispatchOv.pack_stages.clear();
    mcpp::build::BuildOverrides::PackStage stage;
    stage.dir = plan.stagingRoot;
    stage.strip = plan.strip ? "1" : "0";
    stage.debugSymbolsDir = plan.debugDir;
    if (opts.compression.stated) {
        stage.compress = std::string(mcpp::pack::compress::name(opts.compression.algorithm));
        if (opts.compression.level >= 0) stage.compress += std::format(":{}", opts.compression.level);
    }
    dispatchOv.pack_stages[mcpp::build::qualified_package_name(
        planned->legs.front().ctx.manifest)] = std::move(stage);

    if (reporting) mcpp::build::progress::open(mcpp::log::is_verbose());
    struct CloseReport {
        bool on;
        ~CloseReport() { if (on) mcpp::build::progress::close(); }
    } closeReport{reporting};

    auto distCtx = mcpp::build::prepare_build(false, false, {}, std::move(dispatchOv));
    if (!distCtx) { mcpp::ui::error(distCtx.error()); return 2; }

    SubmittedProducts submitted;
    for (auto const& a : distCtx->plan.actions)
        if (introduced_artifact(a, preexistingArtifacts)) add_submitted(submitted, a);
    if (submitted.outputs.empty()) {
        std::string said;
        if (auto it = distCtx->packFormatProviders.find(opts.formatName);
            it != distCtx->packFormatProviders.end())
            for (auto const& p : it->second)
                if (auto r = distCtx->packReasons.find(p); r != distCtx->packReasons.end())
                    for (auto const& reason : r->second) said += std::format("\n  {} said: {}", p, reason);
        mcpp::ui::error(no_action_claimed(opts.formatName, said));
        return 1;
    }
    mcpp::ui::info("Distributing", std::format("{} v{} (--pkg-format {})",
        plan.packageName, plan.packageVersion, opts.formatName));
    auto absolute_of = [&](std::string const& p) {
        return absolute_output(distCtx->plan.outputDir, p);
    };
    // Remove the declared outputs before the drive, so a failed or silent step
    // cannot leave a previous pass's file to read as this pass's product.
    clear_declared_outputs(submitted.outputs, absolute_of);
    mcpp::build::progress::programs_done();
    auto be = mcpp::build::make_ninja_backend();
    mcpp::build::BuildOptions dbo;
    auto dr = be->build(distCtx->plan, dbo);
    if (reporting) mcpp::build::progress::close();
    if (!dr) { mcpp::build::report_failed_drive(dr.error()); return 1; }

    // A failed drive returned above; reaching here means the pass succeeded, so
    // a missing output is a provider that wrote nothing.
    auto prepared = collect_products(opts.formatName, submitted, absolute_of,
                                     /*driveFailed=*/false, outputDir);
    if (!prepared) { mcpp::ui::error(prepared.error()); return 1; }
    report_packed(prepared->reported, pathCtx);
    if (!plan.builtWithTree.empty())
        mcpp::diag::note("pack/built-with-a-tree", std::format(
            "{} was built with the toolchain at {}: it holds for consumers that build with the same "
            "toolchain, and `mcpp emit xpkg` describes no such package", plan.packageName, plan.builtWithTree));
    if (report) {
        report->format = packedFormat;
        for (auto const& r : prepared->reported)
            report->artifacts.push_back(std::filesystem::absolute(r, ec).lexically_normal());
        if (!report->artifacts.empty()) report->artifact = report->artifacts.front();
        for (auto const& leg : plan.legs) report->targets.push_back(leg.triple);
    }
    return 0;
}

} // namespace mcpp::pack

