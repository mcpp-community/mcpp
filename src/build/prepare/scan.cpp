// scan.cpp -- P11 and P12: the module scan and its validation, the
// standard-module gate, and the fingerprint.

module mcpp.build.prepare;
import :state;

import mcpp.build.prepare_inputs;

import std;
import mcpp.diag;
import mcpp.build.refusal;
import mcpp.build.version_floor;
import mcpp.toolchain.apple_sdk;
import mcpp.build.command_line;
import mcpp.log;
import mcpp.manifest;
import mcpp.source_kind;
import mcpp.modgraph.glob;
import mcpp.modgraph.graph;
import mcpp.modgraph.scanner;
import mcpp.modgraph.validate;
import mcpp.modgraph.library_interface;
import mcpp.toolchain.hostflags;   // the compile-token producer the package std module reuses
import mcpp.toolchain.cppfly;
import mcpp.toolchain.detect;
import mcpp.toolchain.dialect;
import mcpp.toolchain.model;      // is_msvc_target — the MSVC-ABI default (#718)
import mcpp.toolchain.fingerprint;
import mcpp.toolchain.registry;
import mcpp.toolchain.linkmodel;
import mcpp.toolchain.clang;
import mcpp.modgraph.p1689;
// For `resolve_version_match` / `list_installed_versions`: a bare compiler
// family named by the dependency graph resolves to a concrete version through
// exactly the path `mcpp toolchain default <family>` uses.
import mcpp.toolchain.lifecycle;
import mcpp.toolchain.stdmod;
import mcpp.freestanding.target;   // the target sysroot layout (libdir)
import mcpp.freestanding.linkline; // the ISA profile, for the std module command
import mcpp.toolchain.post_install;
import mcpp.toolchain.abi;
import mcpp.toolchain.provider;   // capabilities_for: whether C++ units can be built
import mcpp.toolchain.triple;
import mcpp.build.plan;
import mcpp.build.schedule.policy;
import mcpp.buildopt.source;
import mcpp.build.flags;          // compute_flags — the per-role contracts (#418)
import mcpp.build.graph_shape;  // #407: the graph says which mode wrote it
import mcpp.build.build_program;
import mcpp.build.backend;      // BuildOptions for the tool sub-build
import mcpp.build.ninja;        // make_ninja_backend — driving that sub-build
import mcpp.provider;
import mcpp.provider.select;
import mcpp.toolchain.post_install;
import mcpp.log;
import mcpp.libs.contents;
import mcpp.invocation;

namespace mcpp::build {

// A resource is not looked for in the include directories; the compilers that
// read `#embed` take its directories by a word of their own.
static bool searches_for_resources(const mcpp::toolchain::Toolchain& tc) {
    const int major = mcpp::toolchain::cppfly::compiler_major(tc);
    return (tc.compiler == mcpp::toolchain::CompilerId::GCC && major >= 15)
        || (tc.compiler == mcpp::toolchain::CompilerId::Clang && major >= 19);
}

// Scans this graph's sources and validates the result, returning whether the
// graph (or one of its extra targets) imports `std` -- the single value
// several of the steps below need, computed here because it depends on the
// scan this step performs.
// THE SOURCE SEAM (SPEC-019 §5): a unit an entry of mcpp.buildopt.source gives
// other units for is replaced by them. The units are files under the work
// root, written when their text differs, and scanned as any source is; they
// keep the unit's package, flags and include directories, and the directory
// of the source as written stays searched for what it includes and embeds.
//
// One entry today: a private module fragment as a unit of its own. A fragment
// the entry leaves as written is said once where the compiler does not build
// one at all, since the error that follows is the compiler's.
//
// `answers`: of a source whose imports stand inside a condition, what the
// compiler said of each of the two units (scan_as_compiled, mcpp#1151). The
// text of the units is read as any source's is, and does not have it.
struct FragmentAnswer { mcpp::modgraph::SourceUnit interfaceUnit, implementation; };
using FragmentAnswers = std::map<std::filesystem::path, FragmentAnswer>;

static mcpp::buildopt::source::Fragment fragment_policy(const PrepareState& state) {
    return mcpp::buildopt::source::private_fragment_policy(*state.m, [](std::string_view bad) {
        mcpp::diag::warning("build", std::format(
            "ignoring invalid private_fragment '{}' (expected \"unit\", \"conservative\" or \"as-written\")", bad));
    });
}

static std::string text_of(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return mcpp::libs::contents(in);
}

static void build_private_fragments_as_units(PrepareState& state,
                                             const std::vector<mcpp::modgraph::PackageRoot>& packages,
                                             const FragmentAnswers& answers) {
    namespace fs = std::filesystem;
    namespace source = mcpp::buildopt::source;
    const auto policy = fragment_policy(state);
    if (policy == source::Fragment::AsWritten) return;
    auto& units = state.scan.graph.units;
    const auto count = units.size();
    bool anySplit = false;
    for (std::size_t i = 0; i < count; ++i) {
        if (!units[i].provides || units[i].scanOverridden) continue;
        const auto written = units[i].path;
        const auto text = text_of(written);
        if (text.find("private") == std::string::npos) continue;
        auto split = source::private_fragment(text, written.generic_string(), policy == source::Fragment::Conservative);
        if (!split) continue;
        if (!*split) {
            const auto why = std::format("{}: the private module fragment is built as written ({})",
                                         written.string(), split->error());
            if (state.tc && state.tc->compiler == mcpp::toolchain::CompilerId::GCC)
                mcpp::diag::warning("build", why + "; this compiler does not build one as written");
            else
                mcpp::log::verbose("build", why);
            continue;
        }
        // A DESCRIPTION NAMES THE FILE BEING EDITED and writes nothing: the
        // source stays the unit, with the imports of its fragment, and its
        // edges are the ones of the interface unit the build compiles. A
        // project that builds is described, whatever its fragments import.
        if (state.overrides.describes()) {
            units[i].fragmentApart = true;
            anySplit = true;
            continue;
        }
        // The package whose root holds the source: its extension table reads
        // the units, as it read the source.
        const mcpp::modgraph::PackageRoot* owner = nullptr;
        for (auto const& pkg : packages) {
            const auto rel = written.lexically_relative(pkg.root);
            if (rel.empty() || *rel.begin() == "..") continue;
            if (!owner || pkg.root.native().size() > owner->root.native().size()) owner = &pkg;
        }
        if (!owner) continue;
        const auto extTable = mcpp::extension_table_for(owner->manifest.buildConfig.moduleExtensions,
                                                        owner->manifest.buildConfig.deviceExtensions);
        std::string package = units[i].packageName;
        for (char& c : package)
            if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_')) c = '_';
        const auto rel = units[i].relPath.empty() ? written.filename() : units[i].relPath;
        const auto dir = (state.workRoot / "target" / ".buildopt" / "private-fragment" / package / rel).parent_path();
        const auto interfaceFile = dir / written.filename();
        const auto implementationFile = dir / (written.stem().string() + ".private.cpp");
        auto write = [](const fs::path& file, const std::string& want) {
            if (text_of(file) == want && fs::exists(file)) return true;
            std::error_code ec;
            fs::create_directories(file.parent_path(), ec);
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out.write(want.data(), static_cast<std::streamsize>(want.size()));
            return bool(out);
        };
        if (!write(interfaceFile, (*split)->interfaceUnit) || !write(implementationFile, (*split)->implementation)) {
            mcpp::log::verbose("build", std::format("{}: the units of the private module fragment could not be written; built as written", written.string()));
            continue;
        }
        auto interfaceUnit = mcpp::modgraph::scan_file(interfaceFile, units[i].packageName, extTable);
        auto implementation = mcpp::modgraph::scan_file(implementationFile, units[i].packageName, extTable);
        if (!interfaceUnit || !implementation) {
            mcpp::log::verbose("build", std::format("{}: the units of the private module fragment do not scan; built as written", written.string()));
            continue;
        }
        if (const auto a = answers.find(written); a != answers.end()) {
            mcpp::modgraph::take_answer(*interfaceUnit, a->second.interfaceUnit);
            mcpp::modgraph::take_answer(*implementation, a->second.implementation);
        }
        auto carry = [&](mcpp::modgraph::SourceUnit& to, const fs::path& relPath) {
            auto const& from = units[i];
            to.relPath = relPath;
            to.writtenAs = written;
            to.localIncludeDirs = from.localIncludeDirs;
            to.localIncludeDirs.insert(to.localIncludeDirs.begin(), written.parent_path());
            to.localIncludeDirsAfter = from.localIncludeDirsAfter;
            to.localIncludeDirsSystem = from.localIncludeDirsSystem;
            to.packageCflags = from.packageCflags;
            to.packageCxxflags = from.packageCxxflags;
            to.packageAsmflags = from.packageAsmflags;
            if ((*split)->embeds && state.tc && searches_for_resources(*state.tc))
                to.packageCxxflags.insert(to.packageCxxflags.begin(), mcpp::manifest::flag_element(
                    "--embed-dir=" + written.parent_path().string()));
        };
        carry(*interfaceUnit, rel);
        carry(*implementation, rel.parent_path() / implementationFile.filename());
        mcpp::log::verbose("build", std::format("{}: the private module fragment is a unit of its own", written.string()));
        units[i] = std::move(*interfaceUnit);
        units.push_back(std::move(*implementation));
        anySplit = true;
    }
    // The edges were read from the files as written: the interface kept the
    // fragment's imports and the fragment's unit had none, so a fragment that
    // imports a module importing this one read as a cycle the units do not have.
    if (anySplit) mcpp::modgraph::relink(state.scan);
}

// THE COMPILER'S ANSWER FOR A UNIT WHOSE IMPORTS STAND INSIDE A PREPROCESSOR
// CONDITION (mcpp#1026). The unit's declaration and imports under its compile:
// the standard and the graph's dialect words, the target's compile side, its
// package's include directories and words (defines, features, the conditional
// sections already merged). The scan is the one the build's scan edge runs, from
// the same assembler and driver (p1689::scan_words, design 2026-12-21 D5), with
// the toolchain's environment: every row answers here, cl.exe included.
static std::expected<mcpp::modgraph::SourceUnit, std::string>
compiler_scan(PrepareState& state, const std::vector<mcpp::modgraph::PackageRoot>& packages,
              const mcpp::modgraph::SourceUnit& u) {
    const auto& tc = *state.tc;
    const auto program = mcpp::toolchain::clang::scan_program(tc);
    mcpp::modgraph::p1689::ScanTool tool;
    tool.driver = mcpp::modgraph::p1689::scan_driver(tc, program.program.has_value());
    if (program.program) tool.program = *program.program;
    for (auto const& ev : tc.envOverrides) tool.env.emplace_back(ev.key, ev.value);
    if (tool.driver == mcpp::modgraph::p1689::ScanDriver::none) {
        const auto why = !program.stated.empty()
            ? std::format("its `scan-deps` role names {}, which is not there", program.stated.generic_string())
            : std::format("{} has no dependency scan", tc.label());
        return std::unexpected(std::format(
            "an import or a module declaration stands inside a preprocessor condition, which mcpp reads "
            "with the toolchain's dependency scan, and {}.\n"
            "       help: state the unit's modules in [build] scan_overrides, or move the condition out of "
            "the import", why));
    }
    const mcpp::manifest::Manifest* owner = nullptr;
    for (auto const& p : packages)
        if (p.manifest.package.name == u.packageName) { owner = &p.manifest; break; }
    const auto extTable = owner
        ? mcpp::extension_table_for(owner->buildConfig.moduleExtensions, owner->buildConfig.deviceExtensions)
        : mcpp::extension_table_for({}, {});
    // The system and after directories in the dialect's words, as the compile's
    // (ninja_backend local_include_flags): cl.exe spells them `/external:I` and `/I`.
    const bool msvc = tool.driver == mcpp::modgraph::p1689::ScanDriver::msvc;
    std::vector<std::string> words = state.m->buildConfig.dialectCxxflags;
    if (msvc && !u.localIncludeDirsSystem.empty()) words.push_back("/external:W0");
    for (auto const& d : u.localIncludeDirsSystem) {
        if (msvc) { words.push_back("/external:I" + d.string()); continue; }
        words.push_back("-isystem");
        words.push_back(d.string());
    }
    for (auto const& d : u.localIncludeDirsAfter) {
        if (msvc) { words.push_back("/I" + d.string()); continue; }
        words.push_back("-idirafter");
        words.push_back(d.string());
    }
    words.insert(words.end(), u.packageCxxflags.begin(), u.packageCxxflags.end());
    // The scan's records are read once, here; a directory of this process's own.
    static const auto tmp = std::filesystem::temp_directory_path()
                          / std::format("mcpp-scan-{:x}", std::random_device{}());
    auto scanned = mcpp::modgraph::p1689::scan_file(u.path, u.packageName, tc, tmp, u.localIncludeDirs,
                                                    state.stdWords, extTable, words, tool);
    if (!scanned) return std::unexpected(scanned.error());
    mcpp::log::info("scan", std::format("{}: imports read by the compiler's scan ({} module(s))",
                                        u.path.generic_string(), scanned->requires_.size()));
    return scanned;
}

// A UNIT IS ASKED OF THE COMPILER AS IT IS COMPILED (mcpp#1151). A source with a
// private module fragment is compiled as two units (above), and GCC refuses it
// as written; so each of the two is asked, from a directory of this process.
// The source itself has the declaration of the interface unit and the imports
// of both, and what the fragment alone imports is said apart, as the text
// scanner says it: a description keeps the source as its unit.
static std::expected<mcpp::modgraph::SourceUnit, std::string>
scan_as_compiled(PrepareState& state, const std::vector<mcpp::modgraph::PackageRoot>& packages,
                 const mcpp::modgraph::SourceUnit& u, FragmentAnswers& answers) {
    namespace fs = std::filesystem;
    namespace source = mcpp::buildopt::source;
    const auto policy = fragment_policy(state);
    const auto text = policy == source::Fragment::AsWritten ? std::string{} : text_of(u.path);
    if (text.find("private") == std::string::npos) return compiler_scan(state, packages, u);
    const auto split = source::private_fragment(text, u.path.generic_string(), policy == source::Fragment::Conservative);
    if (!split || !*split) return compiler_scan(state, packages, u);

    static const auto work = fs::temp_directory_path() / std::format("mcpp-fragment-{:x}", std::random_device{}());
    const auto dir = work / std::to_string(answers.size());
    const auto ask = [&](const fs::path& name, const std::string& unitText)
        -> std::expected<mcpp::modgraph::SourceUnit, std::string> {
        std::error_code ec;
        fs::create_directories(dir, ec);
        auto unit = u;
        unit.path = dir / name;
        if (std::ofstream out(unit.path, std::ios::binary | std::ios::trunc); !(out << unitText).flush())
            return std::unexpected(std::format("cannot write {}", unit.path.string()));
        unit.localIncludeDirs.insert(unit.localIncludeDirs.begin(), u.path.parent_path());
        return compiler_scan(state, packages, unit);
    };
    auto interfaceUnit = ask(u.path.filename(), (*split)->interfaceUnit);
    auto implementation = interfaceUnit ? ask(u.path.stem().string() + ".private.cpp", (*split)->implementation)
                                        : interfaceUnit;
    std::error_code ec;
    fs::remove_all(dir, ec);
    if (!interfaceUnit) return interfaceUnit;
    if (!implementation) return implementation;

    auto both = *interfaceUnit;
    const auto has = [](auto const& list, const mcpp::modgraph::ModuleId& id) {
        return std::ranges::any_of(list, [&](auto const& e) { return e.logicalName == id.logicalName; });
    };
    both.fragmentImports.clear();
    for (auto const& r : implementation->requires_) {
        if (both.provides && r.logicalName == both.provides->logicalName) continue;   // its own interface
        if (has(both.requires_, r)) continue;
        both.requires_.push_back(r);
        both.fragmentImports.push_back(r);
    }
    answers[u.path] = {std::move(*interfaceUnit), std::move(*implementation)};
    return both;
}

static std::expected<bool, std::string> step11_scan_sources(PrepareState& state) {

    // mcpp#225 (E2): observability marker for the source-discovery phase —
    // `mcpp run`'s fast path (build_run_target/try_fast_run in execute.cppm)
    // skips prepare_build ENTIRELY on a cache hit, so this line's absence
    // under MCPP_VERBOSE=1 on a second `mcpp run` is the "did we re-scan"
    // signal the e2e test asserts on (tests/e2e/114_run_scan_scope.sh).
    mcpp::log::verbose("scan", "scanning module sources");

    // EMBEDDED DEPENDENCIES (design 2026-11-02 §14.1). A dependency an edge
    // embeds is compiled into its consumer: its sources, as its description
    // selects them and less the edge's `exclude', become literal sources of the
    // consumer, compiled with the consumer's flags and, for those files alone,
    // the dependency's include directories and compile flags (its macros are
    // folded into them). The dependency itself then compiles nothing: every
    // other edge to it, in any program, takes its interface only, and the
    // embedder supplies its definitions there. The consumers' closures (below)
    // say whether a program that reaches the dependency holds its supplier.
    std::map<std::size_t, std::vector<std::size_t>> embeddersOf;
    for (auto const& e : state.dependencyEdges) {
        if (!e.embed || e.buildTable
            || !e.matches_mutex_instance(MutexGroupInstance::Target)) continue;
        auto& who = embeddersOf[e.dependencyPackageIndex];
        if (std::ranges::find(who, e.consumerPackageIndex) == who.end())
            who.push_back(e.consumerPackageIndex);
    }
    for (auto const& [d, consumers] : embeddersOf) {
        auto& dep = state.packages[d];
        const auto files = mcpp::modgraph::package_source_files(dep.root, dep.manifest);
        if (files.empty())
            return std::unexpected(std::format(
                "'{}' is embedded and its description selects no source under '{}'",
                dep.manifest.package.name, dep.root.generic_string()));
        for (auto c : consumers) {
            std::set<std::filesystem::path> excluded;
            for (auto const& e : state.dependencyEdges) {
                if (!e.embed || e.consumerPackageIndex != c || e.dependencyPackageIndex != d) continue;
                for (auto const& x : e.exclude) {
                    auto hit = mcpp::modgraph::expand_glob(dep.root, x);
                    if (hit.empty())
                        mcpp::diag::warning("embed", std::format(
                            "'{}' embeds '{}' excluding '{}', which names no file of it",
                            state.packages[c].manifest.package.name, dep.manifest.package.name, x));
                    for (auto const& h : hit) excluded.insert(h);
                }
            }
            auto& consumer = state.packages[c].manifest;
            for (auto const& f : files)
                if (!excluded.contains(f)) consumer.modules.sources.push_back(f.generic_string());
            mcpp::manifest::GlobFlags gf;
            gf.embedded = true;
            gf.glob = (dep.root.lexically_normal().generic_string()) + "/**";
            // The embedded package's units are compiled among its consumer's
            // and search its directories before the consumer's own, so every
            // one of them is `-I` here, the system ones included (D17 concerns
            // a package's consumers, and these are its own units).
            const auto attributed = mcpp::modgraph::unit_include_dirs(dep);
            for (auto const* dirs : {&attributed.local, &attributed.system})
                for (auto const& inc : *dirs) {
                    gf.cflags.push_back("-I" + inc.generic_string());
                    gf.cxxflags.push_back("-I" + inc.generic_string());
                }
            for (auto const& f : dep.manifest.buildConfig.cflags)   gf.cflags.push_back(f);
            for (auto const& f : dep.manifest.buildConfig.cxxflags) gf.cxxflags.push_back(f);
            consumer.buildConfig.globFlags.push_back(std::move(gf));
        }
        dep.manifest.modules.sources.clear();
        dep.manifest.modules.declaredUnits.clear();
        dep.manifest.buildConfig.sourcesDeclared = true;
        // ITS LINK REQUIREMENTS ARE THE EMBEDDER'S. The dependency's link
        // flags and libraries describe the library it builds on its own;
        // embedded, its definitions are the embedder's, over the
        // operating-system layer the embedder chose (a C library excludes the
        // dependency's and supplies its own), and what they link against is
        // what the embedder states.
        withdraw_link_flags(state, d);
        dep.manifest.buildConfig.ldflags.clear();
        dep.linkUsage.ldflags.clear();
        auto& intent = dep.manifest.runtimeConfig.linkIntent;
        intent.libraries.clear();
        intent.frameworks.clear();
        intent.linkLibraryDirs.clear();
    }

    // Modgraph: regex scanner by default; opt-in to compiler-driven P1689
    // scanner via env var MCPP_SCANNER=p1689 (see docs/27).
    //
    // A dependency whose declared targets are all programs compiles nothing in
    // this build (#649 E6): its programs come from the tool sub-build, which
    // scans it as its own root. The root itself is always scanned.
    std::vector<mcpp::modgraph::PackageRoot> scannedPackages;
    scannedPackages.reserve(state.packages.size());
    for (std::size_t i = 0; i < state.packages.size(); ++i)
        if (state.compilesHere(i))
            scannedPackages.push_back(state.packages[i]);

    // THE CLOSURE OF EACH PACKAGE THIS PLAN COMPILES (mcpp#732): the package
    // and every package it reaches through code and workspace-member edges. A
    // module name is unique within one program, and a program links its root
    // package's closure. An `artifacts` edge ships a separate program and a
    // `[build-dependencies]` edge serves the build, so neither is followed. A
    // workspace plan's virtual root compiles nothing and has no closure, so
    // two members that share no program may each provide a module of one name.
    mcpp::modgraph::Closures closures;
    {
        auto qualified = [](const mcpp::manifest::Manifest& m) {
            return m.package.namespace_.empty() ? m.package.name
                                                : m.package.namespace_ + "." + m.package.name;
        };
        std::map<std::size_t, std::vector<std::size_t>> codeEdges;
        for (auto const& e : state.dependencyEdges) {
            if (!e.requestedArtifacts.empty() || e.buildTable
                || !e.matches_mutex_instance(MutexGroupInstance::Target)) continue;
            codeEdges[e.consumerPackageIndex].push_back(e.dependencyPackageIndex);
        }
        for (std::size_t i = 0; i < state.packages.size(); ++i) {
            if (!state.compilesHere(i)) continue;
            if (i == 0 && state.m->package.virtualRoot) continue;
            std::set<std::string> names;
            std::set<std::size_t> seen{i};
            std::vector<std::size_t> work{i};
            while (!work.empty()) {
                const auto k = work.back();
                work.pop_back();
                names.insert(qualified(state.packages[k].manifest));
                if (auto it = codeEdges.find(k); it != codeEdges.end())
                    for (auto j : it->second)
                        if (seen.insert(j).second) work.push_back(j);
            }
            closures[qualified(state.packages[i].manifest)] = std::move(names);
        }
        // ONE PROGRAM, ONE VARIANT OF A PACKAGE (design 2026-11-02 §14.1). A
        // variant is named `<package>+p<digest>` from resolution on, so two
        // variants of one package --- or a variant and the package itself ---
        // are two packages that export the same module names and define the
        // same symbols. Two programs of one configuration may each hold one;
        // one closure may not hold two.
        auto base_of = [](const std::string& q) {
            const auto at = q.rfind("+p");
            return at == std::string::npos ? q : q.substr(0, at);
        };
        // A PROGRAM THAT REACHES AN EMBEDDED PACKAGE HOLDS ITS SUPPLIER. The
        // embedded package compiles nothing of its own, so a program whose
        // closure has it and none of its embedders has its declarations and
        // no definitions; refused here, naming both, rather than at the link.
        for (auto const& [d, consumers] : embeddersOf) {
            const auto embedded = qualified(state.packages[d].manifest);
            for (std::size_t i = 0; i < state.packages.size(); ++i) {
                if (!state.compilesHere(i) || (i == 0 && state.m->package.virtualRoot)) continue;
                const bool program = i == 0 || std::ranges::any_of(state.packages[i].manifest.targets,
                    [](auto const& t) { return t.kind == mcpp::manifest::Target::Binary
                                            || t.kind == mcpp::manifest::Target::Application; });
                if (!program) continue;
                auto it = closures.find(qualified(state.packages[i].manifest));
                if (it == closures.end() || !it->second.contains(embedded)) continue;
                const bool supplied = std::ranges::any_of(consumers, [&](std::size_t c) {
                    return it->second.contains(qualified(state.packages[c].manifest)); });
                if (supplied) continue;
                return std::unexpected(std::format(
                    "'{}' reaches '{}', which '{}' embeds, and not '{}': the embedded package "
                    "compiles nothing of its own, so this program would have its declarations "
                    "and no definitions. Depend on the embedder, or on '{}' without `embed`.",
                    qualified(state.packages[i].manifest), embedded,
                    qualified(state.packages[consumers.front()].manifest),
                    qualified(state.packages[consumers.front()].manifest), embedded));
            }
        }
        for (auto const& [owner, names] : closures) {
            std::map<std::string, std::vector<std::string>> byBase;
            for (auto const& n : names) byBase[base_of(n)].push_back(n);
            for (auto const& [base, variants] : byBase) {
                if (variants.size() < 2) continue;
                std::string listed;
                for (auto const& v : variants)
                    listed += std::format("\n         {}{}", v,
                        v == base ? " (the package without patches)" : "");
                return std::unexpected(std::format(
                    "'{}' reaches two variants of '{}':{}\n"
                    "       A patched library is another library that provides the same modules and "
                    "symbols, so one program holds one of them. Give every edge to '{}' in this "
                    "program the same `patches`, or none.",
                    owner, base, listed, base));
            }
        }
    }

    FragmentAnswers fragmentAnswers;
    state.scan = [&] {
        if (mcpp::invocation::get("MCPP_SCANNER") == "p1689") {
            auto tmp = std::filesystem::temp_directory_path()
                     / std::format("mcpp_p1689_{}", std::random_device{}());
            std::filesystem::create_directories(tmp);
            return mcpp::modgraph::scan_packages_p1689(scannedPackages, *state.tc, tmp,
                                                       state.stdWords, closures);
        }
        return mcpp::modgraph::scan_packages(scannedPackages, closures,
                                             [&](const mcpp::modgraph::SourceUnit& u) {
            return scan_as_compiled(state, scannedPackages, u, fragmentAnswers);
        });
    }();
    // A `sources` entry that names a file which is not there (#938) stops a
    // build of the tree it is written in, and is a warning in a package
    // fetched into a store: its consumer cannot change it, and an engine that
    // refused it would refuse a release that built before.
    for (std::size_t i = 0; i < state.packages.size(); ++i) {
        if (!state.compilesHere(i)) continue;
        auto& into = state.editablePackage(i) ? state.scan.errors : state.scan.warnings;
        for (auto& e : mcpp::modgraph::unnamed_sources(state.packages[i].root, state.packages[i].manifest))
            into.push_back(std::move(e));
    }
    if (!state.scan.errors.empty()) {
        std::string msg = "scanner errors:\n";
        for (auto& e : state.scan.errors) msg += "  " + e.format() + "\n";
        return std::unexpected(msg);
    }
    for (auto& w : state.scan.warnings) {
        mcpp::diag::warning("modgraph/scan", w.format());
    }
    build_private_fragments_as_units(state, scannedPackages, fragmentAnswers);

    state.report = mcpp::modgraph::validate(state.scan.graph, *state.m, *state.root);
    for (auto& w : state.report.warnings) {
        if (w.path.empty()) mcpp::diag::warning("modgraph/validate", w.message);
        else mcpp::diag::warning("modgraph/validate",
                                 std::format("{}: {}", w.path.string(), w.message));
    }
    if (!state.report.ok()) {
        std::string msg = "validation errors:\n";
        for (auto& e : state.report.errors) {
            if (e.path.empty()) msg += "  " + e.message + "\n";
            else msg += "  " + e.path.string() + ": " + e.message + "\n";
        }
        return std::unexpected(msg);
    }

    state.needsStdCompat = graph_or_targets_import_std_compat(
        state.scan.graph, *state.m, *state.root, state.packages);
    return graph_or_targets_import_std(state.scan.graph, *state.m, *state.root, state.packages);
}

static std::expected<void, std::string>
step11_dependency_standard_scope_check(PrepareState& state) {
    // A PACKAGE WHOSE MODULE UNITS ARE BUILT BELOW THE STANDARD IT STATES.
    //
    // A module graph has one standard, the root's: BMIs of two levels are hard incompatible. A
    // package's other units are compiled at the level it states (`apply_own_standards`), so what a
    // higher statement does not reach is its units that provide or import a module. Unsaid, such a
    // package fails, if it fails at all, with a compiler error inside a unit the user does not own
    // that names neither the package nor the mechanism.
    //
    // SCOPED TO MANIFESTS THE PROJECT AUTHOR CONTROLS. A package from an index is not theirs to
    // change, and a descriptor's `language`, which 782 of 782 carried, is a generated line.
    //
    // DEGRADED, NOT AN ERROR. A module unit written for c++26 compiles at c++23 whenever it happens
    // not to use a C++26 construct. `--strict` promotes it.
    const auto graphLevel = state.m->cppStandard.level;
    std::set<std::string, std::less<>> withModules;
    for (auto const& u : state.scan.graph.units)
        if (u.provides || !u.requires_.empty() || u.declaration != mcpp::modgraph::ModuleDeclaration::None)
            withModules.insert(u.packageName);
    for (std::size_t i = 0; i < state.packages.size(); ++i) {
        auto const& pkg = state.packages[i];
        const auto own = mcpp::manifest::implementation_standard(pkg.manifest);
        // cl.exe has no C++11 mode; the nearest it has is used, and said.
        if (own && own->level < 14 && mcpp::toolchain::dialect_for(*state.tc).id == "msvc")
            mcpp::diag::degraded("build/standard", std::format(
                "package `{}` states standard = \"{}\", and cl.exe has no mode for it",
                pkg.manifest.package.name, own->canonical), "its own units are compiled at c++14",
                "state \"c++14\" or later, or build with the llvm toolchain");
        if (i == 0 || !pkg.manifest.package.standardDeclared) continue;
        if (mcpp::build::path_is_under_any(pkg.root, state.storeRoots)) continue;
        // The spelling before the key is not applied to any unit; the key, to those without a module.
        if (own && !withModules.contains(qualified_package_name(pkg.manifest))) continue;
        auto declared = own ? std::expected<mcpp::manifest::CppStandardConfig, std::string>(*own)
                            : mcpp::manifest::normalize_cpp_standard(pkg.manifest.package.standard);
        if (!declared || declared->level <= graphLevel) continue;
        mcpp::diag::degraded(
            "build/standard",
            std::format("dependency `{}` declares standard = \"{}\", and "
                        "this graph is built at {}",
                        pkg.manifest.package.name,
                        declared->canonical, state.m->cppStandard.canonical),
            own ? "a C++ module graph has one standard, so its units that provide or import a module are "
                  "compiled at the graph's level; its other units are compiled at the one it declares"
                : "a C++ module graph has one standard, so the dependency's "
                  "declaration is not applied and its sources are compiled at the "
                  "graph's level",
            std::format(
                "raise the consumer's standard to \"{}\", or declare it "
                "once for every member:\n\n  [workspace.package]\n  "
                "standard = \"{}\"", declared->canonical, declared->canonical));
    }
    return {};
}

static std::expected<void, std::string>
step11_dialect_flag_reaches_std_prebuild(PrepareState& state, bool needsStdModule) {
    // A DIALECT FLAG THAT REACHES EVERY TU AND NOT THE `import std` PREBUILD
    // IS A BUILD THAT CANNOT SUCCEED, AND MCPP KNOWS IT BEFORE COMPILING.
    //
    // `[build] cxxflags = ["-fno-exceptions"]` is applied to each translation
    // unit; the std BMI in `stdFlagAndDialect` is precompiled without it,
    // because only `dialect_flags()` rides that channel. Every importer then
    // fails inside a file mcpp generated:
    //
    //   std: error: language dialect differs 'C++23', expected
    //               'C++23/no-exceptions'
    //   std: error: failed to read compiled module: Bad file data
    //
    // The message names the mechanism and not the key, so the way out
    // (`dialect_cxxflags`, which IS applied to the prebuild, the scan and every
    // TU) is not discoverable from it. Both facts are known here: whether the
    // graph imports `std`, and which flags reached the prebuild.
    //
    // REFUSED RATHER THAN WARNED, and that is the same rule the host-dependence
    // diagnostics follow from the other side: this build provably cannot
    // succeed, so there is no user decision to respect. Contrast
    // `[toolchain] system`, which builds and runs and is therefore warned about.
    //
    // GATED ON `needsStdModule` — without `import std` in the graph there is no
    // prebuilt BMI to disagree with, and `-fno-exceptions` is then an ordinary
    // per-unit flag that works. A check that refused in both cases would have
    // stopped testing the condition it claims to test.
    if (needsStdModule) {
        const auto prebuilt = mcpp::toolchain::cppfly::effective_dialect_flags(
            *state.tc, state.m->cppStandard.experimental,
            mcpp::manifest::dialect_flags(state.m->buildConfig));
        // THE ROOT PACKAGE ONLY, and the narrowing is a correctness bound
        // rather than a shortcut.
        //
        // A dependency carrying the same flag fails identically — but only if
        // ITS OWN translation units import `std`. `needsStdModule` is a
        // property of the whole graph: a C++ wrapper package that uses no std
        // module can carry `-fno-exceptions` in its `[build] cxxflags` and
        // compile perfectly well inside a graph whose ROOT imports std.
        // Refusing there would stop a build that works, which is the one thing
        // a refusal must never do — the rule is "provably cannot build", and
        // for a dependency this evidence does not prove it.
        //
        // Extending it needs a per-package answer to "does this package import
        // std", which the scan graph holds and does not expose in that shape.
        // Recorded here so the next person meets the reason and not the gap.
        for (auto const& pkg : std::span{state.packages}.first(1)) {
            const auto words = mcpp::manifest::flag_words(pkg.manifest.buildConfig.cxxflags);
            auto missing = mcpp::manifest::dialect_flags_missing_from_prebuild(words, prebuilt);
            if (missing.empty()) continue;
            std::string list;
            for (auto const& f : missing) {
                if (!list.empty()) list += ", ";
                list += '`'; list += f; list += '`';
            }
            // NAMES THE FLAG, NOT THE TABLE IT CAME FROM. The same flag
            // reaches the compile line from `[build] cxxflags`, from
            // `[profile.<name>] cxxflags` and from a `[target.…]` / `cfg(...)`
            // block; by the time it is read here they have been merged, and
            // asserting one of them would be wrong two times in three.
            return std::unexpected(std::format(
                "{} changes the language dialect{}, but the `import std` BMI is "
                "precompiled without it, so every importing translation unit "
                "will fail with \"language dialect differs\".\n"
                "       Declare it as a dialect flag instead — that channel is "
                "applied to the std BMI prebuild, the module scan and every TU "
                "in the graph:\n"
                "\n"
                "         [build]\n"
                "         dialect_cxxflags = [{}]\n"
                "\n"
                "       It belongs in `[build]` and not in a profile or a "
                "per-target block: a dialect the standard library was not built "
                "with cannot be held by one package or one profile alone.",
                list, std::string{},
                [&] {
                    std::string q;
                    for (auto const& f : missing) {
                        if (!q.empty()) q += ", ";
                        q += '"'; q += f; q += '"';
                    }
                    return q;
                }()));
        }
    }
    return {};
}

static std::expected<void, std::string>
step11_msvc_crt_word_check(PrepareState& state) {
    // A FREE-FORM CRT WORD IS ALWAYS A SECOND STATEMENT ON THE MSVC ABI (D3,
    // #718). Every MSVC-ABI build now states its own CRT model, so a literal
    // `/MT`/`/MD`(`d`) or `-fms-runtime-lib=*` in `[build] cxxflags` or
    // `dialect_cxxflags` can never be the only voice: agreeing repeats a
    // fact already resolved (warned, naming the key to write instead);
    // disagreeing is refused before compiling, naming the word, the key and
    // the value it corresponds to.
    //
    // NOT gated on `needsStdModule`: the CRT model is a link-time fact for
    // every MSVC-ABI build, with or without `import std`.
    //
    // On cl.exe the same pass refuses a shared-PDB word (`/Zi`, `/ZI`, `/FS`):
    // its server outlives the compile that started it, and retiring that
    // compile's unit ends it under the others (`check_shared_pdb_word`).
    //
    // EVERY PACKAGE'S `cxxflags`, because each reaches its own package's
    // units after the graph's flags and would compile them against another
    // CRT: one image, two CRTs. `dialect_cxxflags` is the root's alone (a
    // dependency's reaches no command). `cxx_runtime` and `linkage` are
    // root-level keys, so a dependency's agreeing word is not warned: the key
    // the warning would name cannot be written there, and the word changes
    // nothing. Its contradicting word is refused like the root's.
    if (mcpp::toolchain::is_msvc_target(*state.tc)) {
        const bool wantsStatic = mcpp::toolchain::msvc_wants_static_crt(
            state.m->buildConfig.linkage, state.m->buildConfig.cxxRuntime);
        // cl.exe alone writes a shared PDB through mspdbsrv.exe; clang on the
        // MSVC ABI writes its debug information into each object.
        const bool clExe = mcpp::toolchain::dialect_for(*state.tc).id == "msvc";
        for (std::size_t i = 0; i < state.packages.size(); ++i) {
            auto const& pkg = state.packages[i];
            // A selected workspace member is the project being developed and
            // is spoken to as a root (§15).
            const bool isRoot = i == 0 || pkg.selectedMember;
            // A word `[workspace.build]` contributed is named at the table
            // that states it (WS3): the member's `[build]` does not contain
            // it, and a reader sent there finds nothing to remove.
            auto inherited_words = [&](std::string_view tomlKey) {
                auto it = pkg.manifest.buildConfig.inheritedFromWorkspace.find(
                    std::string(tomlKey));
                return it == pkg.manifest.buildConfig.inheritedFromWorkspace.end()
                    ? std::vector<std::string>{}
                    : mcpp::manifest::flag_words(it->second);
            };
            auto check_words = [&](std::span<const std::string> list,
                                   std::string_view key, std::string_view tomlKey)
                    -> std::expected<void, std::string> {
                const auto fromWorkspace = inherited_words(tomlKey);
                const auto workspaceKey = std::format("[workspace.build] {}", tomlKey);
                for (auto const& w : list) {
                    const bool inherited =
                        std::ranges::find(fromWorkspace, w) != fromWorkspace.end();
                    const std::string_view at =
                        inherited ? std::string_view(workspaceKey) : key;
                    if (clExe)
                        if (auto refusal = mcpp::toolchain::check_shared_pdb_word(w, at))
                            return std::unexpected(*refusal);
                    auto verdict = mcpp::toolchain::check_crt_word(w, wantsStatic, at);
                    if (!verdict) continue;
                    if (verdict->contradicts)
                        return std::unexpected(verdict->message);
                    // Redundant, not degraded: the engine does exactly what
                    // it would have done without the flag.
                    if (isRoot)
                        mcpp::diag::warning("build/msvc-crt-word",
                            verdict->message);
                }
                return {};
            };
            const auto cxxflagsWords =
                mcpp::manifest::flag_words(pkg.manifest.buildConfig.cxxflags);
            const auto cxxflagsKey = isRoot
                ? std::string("[build] cxxflags")
                : std::format("the [build] cxxflags of dependency '{}'",
                              pkg.manifest.package.name);
            if (auto r = check_words(cxxflagsWords, cxxflagsKey, "cxxflags"); !r)
                return std::unexpected(r.error());
            if (isRoot)
                if (auto r = check_words(pkg.manifest.buildConfig.dialectCxxflags,
                                         "[build] dialect_cxxflags", "dialect_cxxflags"); !r)
                    return std::unexpected(r.error());
            // `-nostdlib` IN THE LINK FLAGS DOES NOT TAKE THE CRT AWAY HERE
            // (design 2026-12-07 §4.7, D4): it drops the driver's `-defaultlib:`
            // words, and each object still names the CRT model's default
            // libraries. The build is unchanged; the reader is told once.
            if (isRoot && std::ranges::contains(mcpp::manifest::flag_words(pkg.manifest.buildConfig.ldflags),
                                                std::string("-nostdlib")))
                mcpp::diag::notice(mcpp::diag::Severity::Note, "build/msvc-nostdlib", pkg.manifest.package.name,
                    "[build] ldflags states -nostdlib on the MSVC ABI, and each object still names the "
                    "default libraries of the CRT model",
                    "a program without the CRT states `-fms-omit-default-lib` (clang) or `/Zl` (cl) in "
                    "its compile flags as well; docs/20, \"On the MSVC runtime\"");
        }
    }
    return {};
}

// The words of a package's flags that cl.exe or link.exe does not know and another spelling
// states, each once.
static std::vector<mcpp::toolchain::ForeignWord> words_foreign_to_msvc(const mcpp::manifest::BuildConfig& build) {
    std::vector<std::string> words = mcpp::manifest::flag_words(build.cflags);
    words.append_range(mcpp::manifest::flag_words(build.cxxflags));
    words.append_range(mcpp::manifest::flag_words(build.ldflags));
    for (auto const& own : build.globFlags) {
        words.append_range(mcpp::manifest::flag_words(own.cflags));
        words.append_range(mcpp::manifest::flag_words(own.cxxflags));
    }
    std::vector<mcpp::toolchain::ForeignWord> out;
    for (std::size_t i = 0; i < words.size(); ++i) {
        auto word = mcpp::toolchain::foreign_to_msvc(words[i], i + 1 < words.size() ? words[i + 1] : std::string());
        if (word && std::ranges::none_of(out, [&](auto const& said) { return said.word == word->word; }))
            out.push_back(std::move(*word));
    }
    return out;
}

// cl.exe and link.exe say only that they ignore such a word (D9002, LNK4044) and go on without the
// header or the library it named (mcpp#1131): the package and what states the same are said here.
static void step11_words_foreign_to_msvc(const PrepareState& state) {
    if (mcpp::toolchain::dialect_for(*state.tc).id != "msvc") return;
    for (auto const& pkg : state.packages) {
        std::string words, instead;
        for (auto const& w : words_foreign_to_msvc(pkg.manifest.buildConfig)) {
            words += std::format("{}`{}`", words.empty() ? "" : ", ", w.word);
            instead += std::format("{}`{}`: {}", instead.empty() ? "" : "; ", w.word, w.instead);
        }
        if (!words.empty())
            mcpp::diag::notice(mcpp::diag::Severity::Warning, "build/msvc-foreign-word", pkg.manifest.package.name,
                               std::format("cl.exe and link.exe ignore {} in the flags of {}", words, pkg.manifest.package.name),
                               instead);
    }
}

static std::expected<void, std::string>
step11_package_std_module_source(PrepareState& state) {
    // A standard library that came from a PACKAGE brings its own module
    // source, because the compiler cannot be asked for one it does not have.
    //
    // `-print-library-module-manifest-path' is the right question when the
    // standard library is the compiler's own. It is the wrong question when
    // the library was configured by a package for a target the compiler
    // knows nothing about: the source exists, and the compiler has never
    // heard of it. So the package says where it is, and what it needs ---
    // its include path and its own __config_site, neither of which the
    // compiler would find.
    //
    // Both are read only from a package that ALSO provides the capability
    // below. A package that named a std module without supplying the
    // library would be describing something it does not have.
    // THE STANDARD LIBRARY OF A TARGET WHOSE LOADER SUPPLIES THE SYSTEM (an
    // ok image) IS THE GRAPH'S OR NONE. The payload's libc++ was configured
    // for the payload's own operating system; inside such a program it would
    // be a second answer to a question its C++ run-time package answers.
    if (auto ft = mcpp::toolchain::triple::parse(state.tc->targetTriple); ft && ft->loader_supplies_os())
        state.tc->clear_std_modules();
    for (auto& pkg : state.packages) {
        if (pkg.manifest.stdModule.empty()) continue;
        // Either spelling of the C++ layer (see `provides_cxx_layer`). The
        // same predicate decides which package's implementation units keep
        // their own standard in `make_plan`, so the two cannot name different
        // packages as the standard library.
        if (!mcpp::manifest::provides_cxx_layer(pkg.manifest)) continue;
        auto src = pkg.root / pkg.manifest.stdModule;
        if (!std::filesystem::exists(src)) {
            return std::unexpected(std::format(
                "package '{}' declares [package].std-module = '{}', and there "
                "is no such file under '{}'",
                pkg.manifest.package.name, pkg.manifest.stdModule,
                pkg.root.string()));
        }
        // AND THE COMPAT MODULE, FROM THE SAME PACKAGE OR NOT AT ALL.
        //
        // `std.compat` is a second module over the SAME library. Leaving it
        // pointing at the toolchain's copy does not fail where it is set — it
        // fails later, in that copy's own headers, against a configuration that
        // was never generated for this target. Measured on a macOS cross:
        //
        //   error: std module precompile failed (rc=1):
        //     …/xim-x-llvm/22.1.8/share/libc++/v1/std.compat.cppm
        //     …/include/c++/v1/__config:13: '__config_site' file not found
        //
        // — which reads as a broken toolchain payload and says nothing about
        // the two libraries having been mixed. A package that supplies one
        // module supplies both, or the pair is not offered.
        if (!pkg.manifest.stdCompatModule.empty()) {
            auto csrc = pkg.root / pkg.manifest.stdCompatModule;
            if (!std::filesystem::exists(csrc)) {
                return std::unexpected(std::format(
                    "package '{}' declares [package].std-compat-module = '{}', "
                    "and there is no such file under '{}'",
                    pkg.manifest.package.name, pkg.manifest.stdCompatModule,
                    pkg.root.string()));
            }
            state.tc->set_std_modules(src, csrc);
        } else {
            state.tc->set_std_modules(src);
        }
        state.tc->targetCxxRuntime  = true;
        state.tc->importStdMinLevel = 20;   // libc++'s own floor; see clang.cppm
        // The target, first. On a freestanding target that means the whole ISA
        // profile --- `--target', `-march', `-mabi', `-mcmodel' --- because a
        // module built without them disagrees with every unit that imports it,
        // and clang reports that as an ABI mismatch naming a .pcm file rather
        // than the flag that split them. On a hosted one it is the triple alone.
        std::string flags;
        if (auto fs = mcpp::toolchain::triple::parse(state.tc->targetTriple);
            fs && fs->is_freestanding()) {
            if (auto spec = mcpp::freestanding::resolve(*fs))
                flags += mcpp::freestanding::compile_prefix(*spec, true, state.tc->hostedC);
        } else if (!state.tc->crossTargetFlag.empty()) {
            // `crossTargetFlag` and not `targetTriple`. The triple is mcpp's
            // vocabulary (`aarch64-macos`); the flag carries the spelling a
            // compiler takes (`arm64-apple-macos14.0`). Measured: emitting the
            // first produced `--target=aarch64-macos`, which clang accepts as a
            // triple it has never heard of and then treats as a bare-metal
            // aarch64 — the module and its importers would agree with each
            // other and with nothing else.
            flags += " " + state.tc->crossTargetFlag;
            // AND THE SECOND CHANNEL. `hostflags.cppm` reaches every ordinary
            // translation unit; this command is assembled here instead, so a
            // `std.pcm` built with SEH would be imported by units built with
            // DWARF. Same function, not a second copy of the decision.
            for (auto& f : mcpp::toolchain::graph_runtime_compile_flags(*state.tc))
                flags += " " + f;
        }
        // `__OPENKAL__` AND THE REALISED [c-abi] ENVIRONMENT REACH THE STD
        // MODULE TOO (design §3.4: "环境作用于目标侧的全部编译单元... 以及图中
        // 所有普通包"). The std module's own command is assembled here rather
        // than through `mcpp.toolchain.hostflags`'s shared string (see the
        // comment above), so it needs the same broadcast the ordinary
        // per-package loop gives every other unit — this is that same rule,
        // stated once more at the one site it cannot reach on its own.
        if (state.tc->kernelAbiIsOpenkal) flags += " -D__OPENKAL__";
        if (pkg.manifest.cEnvironment != "platform") {
            for (auto& t : state.tc->cEnvTokens)         flags += " " + t;
            for (auto& t : state.tc->cEnvBuiltinsTokens)  flags += " " + t;
        }
        // Everything up to here says which machine the module is for; what
        // follows says where its headers are. The codegen step needs only the
        // first — see Toolchain::stdModuleTargetFlags.
        state.tc->stdModuleTargetFlags = flags;
        for (auto& f : pkg.manifest.buildConfig.stdModuleFlags) {
            // A flag naming a path is relative to the package that named it,
            // for the same reason the module source is.
            auto candidate = pkg.root / f;
            flags += " " + mcpp::build::command_line::quote(std::filesystem::exists(candidate) ? candidate.string() : f);
        }
        // AND THE HEADERS THIS PACKAGE ITSELF IS BUILT AGAINST.
        //
        // The std module source is one of this package's translation units in
        // every way that matters, and it reaches the C library's headers the
        // same way the rest of them do --- through the requirements the packages
        // BENEATH this one publish. A package cannot name those in its own
        // manifest: they belong to its dependencies, and their paths are known
        // only after resolution.
        //
        // Measured: without them the module compiles until libc++ includes
        // <bits/alltypes.h>, which is the C library's, and stops there.
        // publicUsage rather than privateBuild: the module is compiled once and
        // imported by consumers, so the headers it must see are the ones the
        // package PUBLISHES, not the ones it happens to build itself against.
        // The two differ, and the difference is not cosmetic --- a package's own
        // build path carries directories that exist for its .cpp files and that
        // shadow the library's headers when a module is compiled against them.
        //
        // AND IT IS `targetSideUsage`, NOT THIS PACKAGE'S `publicUsage`.
        //
        // The two are the same set whenever one package supplies every layer,
        // which is the arrangement this block was written for — so reading the
        // package directly was correct and stayed correct until a second
        // provider appeared. `openkal-llvm-runtime` supplies the C++ runtime
        // while `openkal-musl` supplies the C library, and the std module needs
        // both: libc++'s own headers reach `<bits/alltypes.h>`, which is the C
        // library's.
        //
        // Reading the assembled set also makes this site and every compile
        // edge read ONE value. Deriving it here a second time is the shape
        // #233/#240/#242/#344 each cost a release, and the same set has to
        // reach both or the `std` BMI describes a different world than the
        // units importing it — which is mcpp#514 exactly.
        for (auto& d : state.targetSideUsage.includeDirs)
            flags += " -isystem " + mcpp::build::command_line::quote(d.string());
        for (auto& d : state.targetSideUsage.includeDirsAfter)
            flags += " -idirafter " + mcpp::build::command_line::quote(d.string());
        // And the definitions, for the same reason as the directories: a C
        // library's headers show a different library depending on which feature
        // macros are set, and the ones this package is built with are the ones
        // its own translation units see. Measured: without them the module
        // reaches musl's <time.h> and stops on `clockid_t', a name that header
        // declares only under the macro the package carries.
        // THE PREBUILT C LIBRARY'S OWN TOKENS, FROM THE PRODUCER EVERY UNIT
        // USES. A package that supplies the C++ layer over a prebuilt C
        // library (`llvm.libcxx` over glibc, or over an Apple SDK) has no
        // way to name that library's headers in its manifest, and the
        // target-side broadcast below carries only graph layers. Without
        // these the precompile reads whatever the driver finds on its own:
        // on Linux the runner's `/usr/include` rather than the payload's
        // glibc, a host dependency no report showed; on macOS nothing, and
        // the precompile stops on `mbstate_t`; on the iOS rows nothing, and
        // it stopped on the same name. Measured on 2026-09-14 across the
        // three. `host_compile_tokens` is what every translation unit of the
        // build gets, asked with the C++ layer marked as the graph's so that
        // it withholds the payload's libc++ and emits the rest: the cfg
        // bypass, the C library's directories, the SDK and the deployment
        // floor. Same function, not a second copy.
        //
        // AND LAST ON THE COMMAND, after the package's own directories:
        // `-isystem` order is search order, and libc++'s headers must precede
        // the C library's, which libc++ states in as many words (`<cctype>`
        // stops the build if it reaches a `<ctype.h>` that is not its own).
        // Emitted ahead of them, glibc's `<math.h>` shadowed libc++'s wrapper
        // and `<complex>` failed on `std::__builtin_isnan` (measured).
        if (state.tc->cAbiPrebuilt) {
            mcpp::toolchain::HostFlagOptions hopt;
            hopt.cfgBypass             = mcpp::toolchain::HostFlagOptions::CfgBypass::Always;
            hopt.cAbiPrebuilt          = true;
            hopt.cxxFromGraph          = true;
            hopt.appleSdkRoot          = state.tc->base.apple.root;
            // Target-keyed, not host-keyed (#685) — see `min_platform_version`.
            hopt.macosDeploymentTarget = mcpp::toolchain::apple::deployment_target_of(
                state.tc->targetTriple, state.m->buildConfig.macosDeploymentTarget);
            auto tokens = mcpp::toolchain::host_compile_tokens(*state.tc, hopt, mcpp::toolchain::no_escape);
            // The scan reads C++ units: the paired system's C++ library too.
            if (auto w = mcpp::toolchain::paired_stdlib_flag(*state.tc); !w.empty()) tokens.push_back(w);
            for (auto& t : tokens) {
                const auto q = " " + mcpp::build::command_line::quote(t);
                if (flags.find(q) == std::string::npos) flags += q;
            }
            for (auto& t : mcpp::toolchain::apple_float_macro_words(*state.tc)) {
                const auto q = " " + mcpp::build::command_line::quote(t);
                if (flags.find(q) == std::string::npos) flags += q;
            }
        }
        // THE DEPLOYMENT FLOOR WHEN THE C LIBRARY IS THE GRAPH'S. Above, it
        // comes with the prebuilt C library's tokens; a graph C library (the
        // hosted arrangement: openkal-musl on macOS, SPEC-013 §5.4) has none,
        // and the precompile then took the driver's default -- the running
        // system's version -- while every unit was built for the floor
        // (measured by mcpplibs.os: std.pcm for 15.0, the units for 14.0, and
        // each import refused as a configuration mismatch). The value is the
        // one every unit reads (flags.cppm), and a cross target carries it in
        // its triple instead.
        if (!state.tc->cAbiPrebuilt && state.tc->crossTargetFlag.empty()) {
            const auto floor = mcpp::toolchain::apple::deployment_target_of(
                state.tc->targetTriple, state.m->buildConfig.macosDeploymentTarget);
            if (!floor.empty()) {
                const auto q = " -mmacosx-version-min=" + floor;
                if (flags.find(q) == std::string::npos) flags += q;
            }
        }
        // The same words the package's own units receive from this list
        // (mcpp.manifest.flag_words), one quoted word each.
        for (auto& w : mcpp::manifest::flag_words(state.targetSideUsage.cxxflags))
            flags += " " + mcpp::build::command_line::quote(w);
        state.tc->stdModuleFlags = flags;
        break;
    }
    return {};
}

static std::expected<void, std::string>
step11_apple_sdk_cxx_runtime(PrepareState& state, bool needsStdModule) {
    // AN APPLE CROSS TARGET WITHOUT A GRAPH C++ RUNTIME LINKS THE SDK'S
    // libc++ (the Mach-O cell in distribution.cppm), AND THE HEADERS FOLLOW
    // THE RUNTIME. The payload's `std.cppm` and headers describe libc++ 22;
    // the SDK's dylib is libc++ 19 (Xcode 16.4, measured), and Apple's SDKs
    // ship no module sources of their own (no `usr/share/libc++/v1` on the
    // macOS 15.5 and iOS 18.5 SDKs). So:
    //
    //   - a graph that does not import `std` takes the SDK's headers
    //     (hostflags.cppm, `appleSdkCxxHeaders`): one libc++ on every line,
    //     and the payload's module, unused, is withdrawn;
    //   - a graph that imports `std` keeps the payload's module and headers
    //     over the SDK's dylib. That pairing links until an inline path in
    //     the newer headers names an export the older dylib lacks
    //     (`__hash_memory`, `__atomic_notify_all_global_table`, measured),
    //     and it is what every iOS program built before this release got.
    //     It is REPORTED ONCE rather than refused: refusing would break a
    //     program that built yesterday, and the report names the two lines
    //     that make the hazard disappear.
    if (state.tc && !state.tc->base.apple.root.empty() && state.targetSideResolved
        && !state.resolvedTargetSide.cxx.fromGraph()) {
        if (!needsStdModule) {
            state.tc->base.apple.cxxHeaders = true;
            state.tc->clear_std_modules();
        } else {
            mcpp::diag::degraded("target/cxx-runtime", std::format(
                "{} links the SDK's libc++ under the toolchain payload's "
                "libc++ headers and std module, which are a different "
                "release of the library", state.tc->targetTriple),
                "the program links while no inline path in the newer headers "
                "names an export the SDK's dylib lacks; `std::unordered_map` "
                "over `std::string` and `std::atomic<T>::notify_all` are two "
                "that do, and they fail at link with `__hash_memory` or "
                "`__atomic_notify_all_global_table` undefined",
                "declare the C++ standard library as a package, which brings "
                "its headers, its module and its objects as one release: "
                "[target.'cfg(os = \"ios\")'.dependencies] "
                "llvm.libcxx = \"22.1.8.1\" (and "
                "llvm.compiler-rt-builtins = \"22.1.8.5\" beside it)");
        }
    }
    return {};
}

static std::expected<void, std::string>
step11_std_module_availability_gate(PrepareState& state, bool needsStdModule) {
    if (needsStdModule && !state.tc->hasImportStd) {
        // A freestanding target reaches here for a reason the generic message
        // gets wrong. Nothing is missing from the toolchain — libc++'s std
        // module is right there — it is that `std` is ONE module over the whole
        // library, threads and filesystem and iostreams included, so there is
        // no subset of it to build without an OS. Saying "provides no std
        // module source" sends the reader to look for a broken payload.
        //
        // The line below is copy-pasteable, and that is a PROMISE: it has
        // to resolve today. It briefly did not — an earlier version of this
        // message named `mcpplibs.std.freestanding` before any such package
        // existed, so following the advice failed at the very next command
        // with "package not found" and sent the reader off to debug their
        // index. The package is published now (103 of libc++'s 110 headers,
        // measured; the 7 that fail fail on a hosted x86_64 too), so the line
        // is back. If it is ever removed from the index, this must change with
        // it.
        //
        // And the VERSION is part of the promise, not decoration — which is
        // how the same defect recurred in a second form. The line said "0.1.0"
        // after 0.2.0 superseded it in the index, and 0.1.0 is not published,
        // so pasting it produced
        //
        //     E_NOT_FOUND: package 'compat.std-freestanding@0.1.0' not found
        //     in the synced index
        //
        // measured 2026-08-20 while documenting this message. A floor would
        // not fix it either: the request has to name a version the index
        // actually carries. Publishing a new std-freestanding means updating
        // this literal in the same change.
        // THE QUESTION IS WHETHER A HOSTED STANDARD LIBRARY IS PRESENT, NOT
        // WHETHER THE TARGET IS FREESTANDING.
        //
        // Those were the same question for as long as no one had built one for
        // such a target, and they stopped being the same when someone did:
        // `mcpplibs/openkal-llvm-runtime' configures libc++, libc++abi and
        // libunwind for a machine with no operating system, and a program above
        // it has the library this refusal says it cannot have.
        //
        // The refusal is kept, because it is right in every case where nothing
        // supplies one --- which is still the ordinary case, and the advice
        // below is still the advice. What changes is that a package can now say
        // otherwise, and it says so the way every other capability is declared:
        //
        //     provides = ["hosted-standard-library"]
        //
        // A capability rather than a triple, because the fact is a property of
        // the graph and not of the target, and because dependency resolution is
        // the earliest time at which it is known.
        const auto hostedProviders = state.capProviders.find("hosted-standard-library");
        const bool hostedStdProvided = hostedProviders != state.capProviders.end()
            && std::ranges::any_of(hostedProviders->second, [&](auto i) {
                return !state.packages[i].buildTimeOnly;
            });
        if (auto ft = mcpp::toolchain::triple::parse(state.tc->targetTriple);
            ft && ft->is_freestanding() && !hostedStdProvided)
        {
            return std::unexpected(std::format(
                "`import std;` is not available on '{}' — a freestanding target "
                "has no hosted standard library.\n"
                "       `std` is one module over the entire library (threads, "
                "filesystem, iostreams\n"
                "       included), so there is no subset of it to build without "
                "an OS underneath.\n"
                "       Use the freestanding subset instead — an ordinary "
                "dependency carrying\n"
                "       the parts of the library that need no OS "
                "(array, span, optional, atomic,\n"
                "       string_view, ranges, expected, charconv, coroutines):\n"
                "\n"
                "           [dependencies]\n"
                "           std-freestanding = \"0.2.0\"\n"
                "\n"
                "       then `import mcpplibs.std.freestanding;` in place of "
                "`import std;`.\n"
                "       The target's C library itself comes from the BOARD "
                "package (riscv-virt-rt\n"
                "       exports `mcpplibs.riscv_virt_rt`).",
                state.tc->targetTriple));
        }
        if (auto ft = mcpp::toolchain::triple::parse(state.tc->targetTriple);
            ft && ft->loader_supplies_os())
        {
            // Which package the platform names for the layer, and where that
            // was said, or that no platform names one (SPEC-013 §4.3).
            std::string why = "No platform names one for it";
            if (state.platform.active) {
                auto it = state.platform.fields.layers.find("c++-abi");
                why = it == state.platform.fields.layers.end()
                    ? std::format("The platform {} names none", state.platform.display())
                    : it->second.ref.off
                    ? std::format("The platform's c++-abi is switched off ({})",
                                  mcpp::platform::origin_text(it->second.origin))
                    : std::format("The platform {} names {} ({})", state.platform.display(),
                                  mcpp::manifest::platform::display(it->second.ref),
                                  mcpp::platform::origin_text(it->second.origin));
            }
            // The remedy in the form that applies: the platform's layer when
            // a platform is selected, a dependency of the target otherwise.
            const std::string remedy = state.platform.active
                ? std::format("           [target.'cfg(platform = \"{}\")'.layers]\n"
                              "           \"c++-abi\" = \"<package>@<version>\"",
                              mcpp::manifest::platform::platform_name(state.platformPackageShortName))
                : std::format("           [target.{}.dependencies]\n"
                              "           <package> = \"<version>\"",
                              state.tc->targetTriple);
            return std::unexpected(std::format(
                "`import std;` on '{}' needs a C++ run-time inside the program, and "
                "the graph supplies none.\n"
                "       {}. Name the package that provides `mcpp:c++-abi` for this "
                "target:\n"
                "\n"
                "{}",
                state.tc->targetTriple, why, remedy));
        }
        return std::unexpected(std::format(
            "source imports std but toolchain '{}' provides no std module source{}",
            state.tc->label(),
            state.tc->stdModuleUnanswered.empty()
                ? std::string{}
                : std::format("\n       the compiler did not answer: {}", state.tc->stdModuleUnanswered))
            + (state.tc->stdModuleRejected.empty()
                ? std::string{}
                : std::format("\n       answers not taken, outside the toolchain's tree and the target base:\n         {}"
                              "\n       help: use a toolchain that ships the std module for this target, or allow host libraries "
                              "([build] allow_host_libs = true)", state.tc->stdModuleRejected)));
    }
    // `std.compat` is a second module of the same library, and not every
    // library has it: a package that supplies `std` alone, or a toolset without
    // `std.compat.ixx`. Said here, before any compile, instead of as the
    // compiler's "module 'std.compat' not found" inside the first unit that
    // imports it, which names neither the library nor the reason.
    if (state.needsStdCompat && state.tc->hasImportStd
        && state.tc->stdCompatSource.empty()) {
        return std::unexpected(std::format(
            "source imports std.compat but the standard library of toolchain '{}' "
            "({}) provides `std` without `std.compat`; import std and the C headers "
            "the code uses instead",
            state.tc->label(), state.tc->stdlibId.empty() ? "unknown" : state.tc->stdlibId));
    }
    // `import std` availability is two-dimensional once C++20 is a legal level:
    // having a std module source is not the same as being able to build it at
    // the project's level. Every toolchain mcpp ships answers 20; only an MSVC
    // STL older than microsoft/STL#3977 answers 23, and those users would
    // otherwise get an error from inside std.ixx.
    if (needsStdModule && state.tc->importStdMinLevel > 0
        && state.m->cppStandard.level < state.tc->importStdMinLevel) {
        return std::unexpected(std::format(
            "source imports std but toolchain '{}' provides the std module only "
            "from {} up, while [package].standard resolves to '{}'; raise the "
            "standard or drop `import std;`",
            state.tc->label(),
            mcpp::manifest::cpp_standard_level_name(state.tc->importStdMinLevel),
            state.m->package.standard));
    }
    return {};
}

static void step11_compute_fingerprint(PrepareState& state) {
    // Compute fingerprint (no lockfile in M1 → empty hash)
    name_store_payloads(state);
    mcpp::toolchain::FingerprintInputs fpi;
    fpi.toolchain            = *state.tc;
    fpi.cppStandard         = state.m->package.standard;
    // Target-keyed, not host-keyed (#685): the fingerprint must fold
    // `macos_deployment_target` whenever THIS BUILD's resolved toolchain
    // targets macOS, whether mcpp itself is running on Linux, Windows or
    // macOS — see the discriminator comment on `min_platform_version` and
    // on `canonical_configuration_flags`.
    const bool fpTargetIsMacos = [&] {
        auto fpTt = mcpp::toolchain::triple::parse(state.tc->targetTriple);
        return fpTt && fpTt->os == "macos";
    }();
    // The configuration alone (workspace design 2026-09-29 §3): a package's own
    // flags are attributes of its node and reach its commands, not this name.
    fpi.compileFlags        = canonical_configuration_flags(*state.m, fpTargetIsMacos);
    // [c-abi] REALISATION AND `__OPENKAL__` PARTICIPATE IN THE FINGERPRINT
    // (design 2026-09-18 §3.4, gap #4 of the design's own self-review). Two
    // builds whose C library declares `data-model = "lp64"` and `"llp64"`
    // compile the SAME source, against the SAME manifest, into objects whose
    // `long` disagrees in width — sharing an output directory between them is
    // exactly the silent ABI mismatch §3.4 exists to rule out. Appended only
    // when non-empty (`tc->cEnvTokens` is empty whenever no `[c-abi]` block
    // resolved), so a graph that declares nothing keeps the directory it
    // already had.
    if (state.tc->kernelAbiIsOpenkal) fpi.compileFlags += " openkal-kernel-abi";
    for (auto& t : state.tc->cEnvTokens)        fpi.compileFlags += " cenv:" + t;
    for (auto& t : state.tc->cEnvBuiltinsTokens) fpi.compileFlags += " cenv:" + t;
    // A package opting OUT via `c-environment = "platform"` (§3.4) is an
    // attribute of that package's node: it changes that package's commands,
    // which ninja rebuilds, and not the configuration (workspace design
    // 2026-09-29 §3).
    // The module-edge schedule changes the SHAPE of build.ninja, and the fast
    // path replays that file without a plan to compare against. Folding the
    // switch into the fingerprint puts a differently-scheduled build in a
    // different directory, which makes replaying the wrong shape structurally
    // impossible instead of merely guarded. Only appended when non-default, so
    // existing build directories keep their identity.
    if (const auto sched = mcpp::build::schedule::requested_switch(*state.m);
        sched != "auto") {
        fpi.compileFlags += " #schedule=";
        fpi.compileFlags += sched;
    }
    // The device axis decides which sources compile and which cfg sections
    // apply, so two builds that differ only in it are two builds. Appended
    // only when set, so a project that asks for no accelerator keeps the
    // build directory it has.
    if (const auto accel = state.resolvedAccel(); !accel.empty()) {
        fpi.compileFlags += " #accel=";
        fpi.compileFlags += accel;
    }
    // THE TESTS' CONFIGURATION (mcpp#945). A test plan configures a package
    // otherwise than `mcpp build` when the tests ask it for features: the
    // package's `[test] features`, or a dev-dependency entry that asks a
    // package the manifest also depends on for features (or for none of its
    // defaults). The module interfaces and objects of a build directory are
    // named by module and package, not by configuration, so two
    // configurations in one directory compile each other's files again --
    // three compiles of one module in a workspace run, and on Windows a
    // rewrite of an interface another compile had open. Such a test plan
    // builds in a directory of its own; one that asks for nothing shares the
    // build's, which the tests' programs and `mcpp build` reuse.
    if (state.includeDevDeps) {
        std::vector<std::string> asks;
        auto add = [&](const mcpp::manifest::Manifest& m) {
            const auto who = m.package.namespace_.empty() ? m.package.name
                                                          : m.package.namespace_ + "." + m.package.name;
            for (auto const& f : m.testFeatures) asks.push_back(who + "[test]" + f);
            for (auto const& [key, dev] : m.devDependencies) {
                auto dep = m.dependencies.find(key);
                if (dep == m.dependencies.end()) continue;
                std::vector<std::string> extra;
                for (auto const& f : dev.features)
                    if (std::ranges::find(dep->second.features, f) == dep->second.features.end())
                        extra.push_back(f);
                const bool fewerDefaults = !dev.defaultFeatures && dep->second.defaultFeatures;
                if (extra.empty() && !fewerDefaults) continue;
                std::ranges::sort(extra);
                std::string w = who + ">" + key + ":";
                for (auto const& f : extra) w += f + ",";
                if (fewerDefaults) w += "-default";
                asks.push_back(std::move(w));
            }
        };
        if (state.workspacePlan())
            for (auto const& [dir, member] : state.selectedMemberManifests) add(member);
        else
            add(*state.m);
        if (!asks.empty()) {
            std::ranges::sort(asks);
            fpi.compileFlags += " #test=";
            for (auto const& a : asks) { fpi.compileFlags += a; fpi.compileFlags += ';'; }
        }
    }
    if (state.m->cppStandard.experimental) {
        // c++fly gate flags are derived (not manifest-declared): fold them in
        // so a cppfly table change across mcpp versions re-fingerprints.
        for (auto& f : mcpp::toolchain::cppfly::resolve(*state.tc).flags) {
            fpi.compileFlags += ' ';
            fpi.compileFlags += f;
        }
    }
    fpi.dependencyLockHash = "";    // M2
    fpi.stdBmiHash         = "";    // updated after stdmod build (chicken/egg ok for M1)
    state.fp = mcpp::toolchain::compute_fingerprint(fpi);
}

static std::expected<void, std::string>
step11_prebuild_std_module(PrepareState& state, bool needsStdModule) {
    // Pre-build std module only when the source graph actually imports it.
    if (needsStdModule) {
        // The std BMI must be compiled with the SAME dialect set its
        // importers use (issue #210: -freflection gates libstdc++'s <meta> —
        // a std BMI built without it structurally lacks std::meta). Both
        // pieces were already in the fingerprint; this fixes the COMMAND
        // construction the fingerprint promised (stdFlagAndDialect above).
        // #422/#718: the CRT model reaches the std module too, on EVERY
        // MSVC-ABI row now (cl and clang++ targeting `*-windows-msvc` alike).
        // `msvc_abi_crt_word` is the SAME helper flags.cppm uses for the
        // project's TUs, so the two cannot drift; it is empty off the MSVC
        // ABI, where the gcc and clang std module builders leave it unread.
        const auto stdCrt = mcpp::toolchain::msvc_abi_crt_word(
            *state.tc, mcpp::toolchain::msvc_wants_static_crt(
                           state.m->buildConfig.linkage, state.m->buildConfig.cxxRuntime));
        // Of the target, not of the host (#685), as every unit's.
        const auto stdDeploymentTarget = mcpp::toolchain::apple::deployment_target_of(
            state.tc->targetTriple, state.m->buildConfig.macosDeploymentTarget);
        if (state.overrides.describes()) {
            // Described, not compiled: the paths and commands are the ones
            // ensure_built would use, from the one derivation in stdmod.cppm.
            auto described = mcpp::toolchain::describe_std_module(
                *state.tc, state.m->package.standard, state.stdFlagAndDialect,
                stdDeploymentTarget,
                mcpp::toolchain::default_cache_root(), stdCrt,
                state.needsStdCompat);
            if (!described) {
                refusal::record(refusal::Code::StdModulePrecompile);
                return std::unexpected(described.error().message);
            }
            state.stdBmiPath          = described->bmiPath;
            state.stdObjectPath       = described->objectPath;
            state.stdCompatBmiPath    = described->compatBmiPath;
            state.stdCompatObjectPath = described->compatObjectPath;
            state.describedStdModule  = std::move(*described);
        } else {
            auto sm = mcpp::toolchain::ensure_built(
                *state.tc, state.m->package.standard, state.stdFlagAndDialect,
                stdDeploymentTarget,
                mcpp::toolchain::default_cache_root(), stdCrt,
                state.needsStdCompat);
            if (!sm) {
                // THE ONE CODE IN THE TAXONOMY THAT NOTHING WROTE.
                //
                // `Code::StdModulePrecompile` has existed, with a name and a
                // comment, since the taxonomy was written; `grep` for it found the
                // declaration and the `name()` arm and no third site. So every
                // std-module refusal reported `other`, which is the bucket
                // refusal.cppm defines as "a refusal that has not been given a code
                // yet" -- a visible admission, and one nobody had cashed.
                //
                // Measured: `tests/matrix/expected.tsv` carried exactly ONE `other`
                // row out of 176, `x86_64-windows-msvc x llvm@22.1.8` in graph mode,
                // and `scan.sh` printed it under "无名拒绝" on every Windows run.
                // The sentence was right and the classification was missing --
                // the same shape `Code::HostToolToolchain` was added for.
                refusal::record(refusal::Code::StdModulePrecompile);
                return std::unexpected(sm.error().message);
            }
            state.stdBmiPath = sm->bmiPath;
            state.stdObjectPath = sm->objectPath;
            state.stdCompatBmiPath = sm->compatBmiPath;
            state.stdCompatObjectPath = sm->compatObjectPath;
            // C5 / D5a (design 2026-09-26 §3.5): compile_commands.json and the
            // S1 document list the standard-library units too, so the plan
            // needs the commands mcpp ran to build them (§13396 below), not
            // only their output paths. `describe_std_module` is the pure
            // derivation `ensure_built` itself reads before running anything
            // (mcpp.toolchain.stdmod's header); calling it again here starts
            // no process and cannot name a different command or directory.
            // A failure here is not this build's failure -- `ensure_built`
            // above already succeeded with the same inputs -- so it only
            // means the description is unavailable for the plan, silently.
            auto described = mcpp::toolchain::describe_std_module(
                *state.tc, state.m->package.standard, state.stdFlagAndDialect,
                stdDeploymentTarget,
                mcpp::toolchain::default_cache_root(), stdCrt,
                state.needsStdCompat);
            if (described) state.describedStdModule = std::move(*described);
        }
    }
    return {};
}

// SPEC-008 W3 (#734 E6): the package being built imports a module of a
// dependency that states an interface root, and that module is not one of the
// dependency's public modules (the root and what it re-exports with
// `export import`, transitively). The build succeeds from source; against the
// dependency's packed form it would not, because a packed library ships its
// public modules' closure only. Warned once per module, and never for a
// dependency without a root, which states no interface.
static void step11_public_module_check(PrepareState& state) {
    if (state.packages.empty()) return;
    // The re-exports are read by the text scanner only; a P1689 scan reports
    // imports without saying which are `export import`, and every re-exported
    // module would then read as private. No reading, no warning.
    if (mcpp::invocation::get("MCPP_SCANNER") == "p1689")
        return;
    const auto& g = state.scan.graph;
    auto qualified = [](const mcpp::manifest::Manifest& m) {
        return m.package.namespace_.empty() ? m.package.name
                                            : m.package.namespace_ + "." + m.package.name;
    };
    auto primary = [](std::string_view name) {
        return std::string(name.substr(0, name.find(':')));
    };
    const std::string rootName = qualified(state.packages[0].manifest);

    // The package a root import means, by the resolver every other reader
    // uses (mcpp#732): a name two packages provide means the one in the
    // root's closure.
    auto providerOf = [&](const std::string& prim) -> std::optional<std::string> {
        if (auto p = mcpp::modgraph::resolve_provider(g, rootName, prim))
            return g.units[*p].packageName;
        return std::nullopt;
    };
    std::map<std::string, std::vector<const mcpp::modgraph::SourceUnit*>> unitsOf;
    for (auto const& u : g.units) {
        if (!u.provides) continue;
        unitsOf[primary(u.provides->logicalName)].push_back(&u);
    }

    // A member of the root's own workspace is built from source together with
    // the root, whichever form it is published in, so the packed-form
    // consequence W3 states does not arise for it (SPEC-008 §4).
    std::map<std::string, std::set<std::string>> publicOf;
    for (std::size_t i = 1; i < state.packages.size(); ++i) {
        auto const& pr = state.packages[i];
        // A declared interface root that names no file: the package's own build
        // refuses it (modgraph::validate); here, where the package is a
        // dependency, it is reported (mcpp#797, SPEC-008 D14).
        if (!pr.manifest.lib.path.empty()) {
            std::error_code lec;
            const auto declared = pr.root / mcpp::manifest::resolve_lib_root_path(pr.manifest, pr.root);
            if (!std::filesystem::is_regular_file(declared, lec))
                mcpp::diag::warning("build/interface", std::format(
                    "'{}' states [lib] path = '{}', which names no file; it states no "
                    "interface root to its consumers", qualified(pr.manifest),
                    pr.manifest.lib.path.generic_string()));
        }
        if (!workspace_member_of(state, pr.root).empty()) continue;
        // One definition of what a library offers (mcpp.modgraph.library_interface).
        const auto iface = mcpp::modgraph::library_interface(
            g, pr.manifest, pr.root, qualified(pr.manifest),
            i < state.activeFeaturesByPackage.size() ? state.activeFeaturesByPackage[i]
                                                     : std::vector<std::string>{});
        // A dependency without an interface root states no interface.
        if (iface.rootModule.empty()) continue;
        publicOf[qualified(pr.manifest)] = iface.publicModules;
    }

    std::set<std::string> warned;
    for (auto const& u : g.units) {
        if (u.packageName != rootName) continue;
        for (auto const& req : u.requires_) {
            const auto prim = primary(req.logicalName);
            auto prov = providerOf(prim);
            if (!prov || *prov == rootName) continue;
            auto pub = publicOf.find(*prov);
            if (pub == publicOf.end() || pub->second.contains(prim)) continue;
            if (!warned.insert(prim).second) continue;
            std::string names;
            for (auto const& n : pub->second) { if (!names.empty()) names += ", "; names += n; }
            mcpp::diag::report(
                mcpp::diag::Severity::Warning, "build/interface",
                std::format("'{}' imports '{}' of '{}', which is not one of that "
                            "package's public modules", u.relPath.generic_string(),
                            prim, *prov),
                std::format("the build succeeds from source, and fails against the "
                            "packed form of '{}'", *prov),
                std::format("import a public module of '{}': {}", *prov, names));
        }
    }
}

// A C++ unit is built as a module unit and its dependencies are read by P1689
// scanning; a compiler with neither can build the graph's C units and none of
// its C++ ones. Refused here, naming the compiler and the first C++ source,
// rather than at the first compile, where the compiler rejects `-fmodules`.
static std::expected<void, std::string>
step11_cxx_compiler_gate(PrepareState& state) {
    if (!state.tc) return {};
    const auto caps = mcpp::toolchain::capabilities_for(*state.tc);
    if (caps.has_modules) return {};
    // A compiler without C++ modules builds the units that declare and import
    // none, as translation units without module flags; the graph is mcpp's own
    // scan. The first unit that needs modules is named, with what it needs.
    for (auto const& u : state.scan.graph.units) {
        if (u.kind != mcpp::SourceKind::Cxx && u.kind != mcpp::SourceKind::ModuleInterface)
            continue;
        std::string needs;
        if (u.provides) needs = std::format("declares the module `{}`", u.provides->logicalName);
        else if (u.declaration != mcpp::modgraph::ModuleDeclaration::None)
            needs = "is a module unit";
        else if (!u.requires_.empty())
            needs = std::format("imports `{}`", u.requires_.front().logicalName);
        else if (u.kind == mcpp::SourceKind::ModuleInterface)
            needs = "is a module interface by its extension";
        if (needs.empty()) continue;
        refusal::record(refusal::Code::CompilerWithoutModules);
        if (state.tc->compiler == mcpp::toolchain::CompilerId::GCC)
            return std::unexpected(std::format(
                "[compiler-without-modules] {} has no C++ modules, which GCC provides from 14: {} {}. C++ "
                "sources that declare and import no module, and C sources, build with it.\n"
                "       help: a program of modules on {} needs a toolchain of GCC 14 or later, or Clang",
                state.tc->label(), u.relPath.generic_string(), needs, state.tc->targetTriple));
        std::string probed;
        for (auto const& f : state.tc->treeFacts)
            if (f.name == "C++ modules") probed = f.value;
        return std::unexpected(std::format(
            "[compiler-without-modules] {} ({}) did not compile a module unit{}: {} {}. C++ sources "
            "that declare and import no module, and C sources, build with it.\n"
            "       help: name a toolchain with C++ modules (`mcpp toolchain list`), point "
            "`tools.cxx` at a driver script that adds the word the driver needs, or build no "
            "module units for {}",
            state.tc->label(), state.tc->binaryPath.generic_string(),
            probed.empty() ? std::string{} : std::format(" ({})", probed),
            u.relPath.generic_string(), needs, state.tc->targetTriple));
    }
    return {};
}

// COMPAT(reopened-dotted-table): a manifest whose `[header]` reopens a table
// dotted keys defined is read as the union of the two (mcpp#964); reported where
// the manifest can be edited, until the row's floor.
static void report_reopened_tables(PrepareState& state) {
    for (std::size_t i = 0; i < state.packages.size(); ++i)
        for (auto const& path : state.packages[i].manifest.reopenedTables)
            state.reportCompatUse("reopened-dotted-table", i, std::format("[{}]", path));
}

// COMPAT(std-in-file-flags): the level of single files, which `[package] standard` states for the
// package (mcpp#1125). `[build] cxxflags` and a target's have refused the word all along; these
// entries took it unsaid.
static void report_standard_in_file_flags(PrepareState& state) {
    for (std::size_t i = 0; i < state.packages.size(); ++i)
        for (auto const& entry : state.packages[i].manifest.buildConfig.globFlags)
            if (auto it = std::ranges::find_if(entry.cxxflags, mcpp::manifest::starts_with_std_flag); it != entry.cxxflags.end())
                state.reportCompatUse("std-in-file-flags", i, std::format("flags of `{}`: `{}`", entry.glob, *it));
}

// A C LIBRARY FROM THE GRAPH AND NO C++ ABI (mcpp#898). The graph replaced the
// C library, no package supplies the C++ ABI, and a unit imports the standard
// library module: the toolchain's C++ library is built against another C
// library, and the std module's precompile failed inside its headers
// (`features.h` not found under GCC 16.1, `__config` under LLVM 23.1) with
// nothing that named the decision. Everything the refusal reads is known once
// the units are scanned. A stated `cxx_runtime` is the author's answer.
static std::expected<void, std::string> step11_cxx_abi_supplier(PrepareState& state, bool needsStdModule) {
    const auto& ts = state.resolvedTargetSide;
    if (!needsStdModule || !state.tc->hasImportStd || !ts.cAbi.fromGraph() || !ts.cxx.absent()) return {};
    if (!state.m->buildConfig.cxxRuntime.empty()) return {};
    refusal::record(refusal::Code::LayerRequirement);
    return std::unexpected(std::format(
        "the graph supplies the C library ({}, {}) and no package supplies the C++ ABI.\n"
        "       The standard library module is compiled with the toolchain's C++ library, which is\n"
        "       built against another C library.\n"
        "       help: add a dependency that provides `mcpp:c++-abi`, or state "
        "[build] cxx_runtime = \"host-coupled\"",
        ts.cAbi.interfaceName.empty() ? std::string("c-abi") : ts.cAbi.interfaceName, ts.cAbi.impl));
}

std::expected<void, std::string> phase11_scan(PrepareState& state) {
    report_reopened_tables(state);
    report_standard_in_file_flags(state);
    auto needsStdModule = step11_scan_sources(state);
    if (!needsStdModule) return std::unexpected(needsStdModule.error());
    if (auto r = refuse_plugin_units_in_target(state); !r) return std::unexpected(r.error());
    if (auto r = step11_cxx_compiler_gate(state); !r) return std::unexpected(r.error());
    step11_public_module_check(state);

    if (auto r = step11_dependency_standard_scope_check(state); !r)
        return std::unexpected(r.error());

    if (auto r = step11_dialect_flag_reaches_std_prebuild(state, *needsStdModule); !r)
        return std::unexpected(r.error());

    if (auto r = step11_msvc_crt_word_check(state); !r)
        return std::unexpected(r.error());
    step11_words_foreign_to_msvc(state);

    if (auto r = step11_package_std_module_source(state); !r)
        return std::unexpected(r.error());

    if (auto r = step11_apple_sdk_cxx_runtime(state, *needsStdModule); !r)
        return std::unexpected(r.error());

    // A refusal of the sources: the configuration is reported, and the refusal
    // travels with it, when only the configuration is asked for.
    auto refuse_sources = [&](std::string why) -> std::expected<void, std::string> {
        if (!state.overrides.configures()) return std::unexpected(std::move(why));
        PlanNote note;   // a warning: the document is complete without the sources
        note.code = "MCPP_CONFIGURATION_SOURCES_REFUSED";
        note.message = std::move(why);
        state.planNotes.push_back(std::move(note));
        *needsStdModule = false;
        return {};
    };
    if (auto r = step11_std_module_availability_gate(state, *needsStdModule); !r)
        if (auto refused = refuse_sources(r.error()); !refused) return refused;
    // After the gate, which refuses a toolchain that has no std module with
    // the reason of its target: this is the toolchain that has one, built
    // against another C library than the graph's (mcpp#898).
    if (auto r = step11_cxx_abi_supplier(state, *needsStdModule); !r)
        if (auto refused = refuse_sources(r.error()); !refused) return refused;

    step11_compute_fingerprint(state);

    if (auto r = step11_prebuild_std_module(state, *needsStdModule); !r)
        return std::unexpected(r.error());

    if (state.print_fingerprint) {
        std::println("Toolchain: {}", state.tc->label());
        std::println("Fingerprint: {}", state.fp.hex);
        std::println("Lineage: {} (the build directory's name)", state.fp.lineage);
        for (std::size_t i = 0; i < state.fp.parts.size(); ++i) {
            std::println("  [{}] {}", i + 1, state.fp.parts[i]);
        }
    }

    return {};
}

} // namespace mcpp::build
